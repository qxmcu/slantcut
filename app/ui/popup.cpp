#include "ui/popup.h"

#include <QAccessible>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QScrollArea>
#include <QStringListModel>
#include <QStyledItemDelegate>
#include <QTimer>

using namespace Qt::StringLiterals;

namespace
{
constexpr qreal textLine = 1.5;
constexpr std::chrono::seconds noticeTime(6);

qreal choiceHeight()
{
    return 2 * theme::popup::rowPadding + theme::list::titleHeight;
}

class ChoiceDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override
    {
        const theme::Colors& colors = theme::colors();
        const auto* list = static_cast<const ChoiceList*>(option.widget);
        painter->save();
        if (option.state & (QStyle::State_MouseOver | QStyle::State_Selected))
            paint::box(*painter, option.rect, theme::radius, colors.hover);
        const QRectF inside =
            QRectF(option.rect).adjusted(theme::popup::rowPadding, 0, -theme::popup::rowPadding, 0);
        paint::Row row(painter, inside, theme::gap);
        row.text(index.data().toString(), theme::text::button,
                 list->marked() == index.row() ? colors.accent : colors.text);
        painter->restore();
    }

    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override
    {
        return {0, qRound(choiceHeight())};
    }
};
} // namespace

ChoiceList::ChoiceList(const QString& name, QWidget* parent)
    : QListView(parent), m_model(new QStringListModel(this))
{
    setAccessibleName(name);
    setModel(m_model);
    setItemDelegate(new ChoiceDelegate(this));
    setFrameShape(QFrame::NoFrame);
    setAttribute(Qt::WA_MacShowFocusRect, false);
    setUniformItemSizes(true);
    setMouseTracking(true);
    setEditTriggers(NoEditTriggers);
    setVerticalScrollMode(ScrollPerPixel);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    viewport()->setAutoFillBackground(false);
    viewport()->setCursor(Qt::PointingHandCursor);
    new ScrollThumb(this);
    connect(this, &QListView::clicked, this,
            [this](const QModelIndex& index) { emit chosen(index.row()); });
}

void ChoiceList::setChoices(const QStringList& choices, int marked)
{
    m_marked = marked;
    m_model->setStringList(choices);
    setCurrentIndex(m_model->index(std::max(0, marked), 0));
}

qreal ChoiceList::naturalHeight() const
{
    return m_model->rowCount() * choiceHeight();
}

void ChoiceList::move(int rows)
{
    const int last = m_model->rowCount() - 1;
    if (last >= 0)
        setCurrentIndex(m_model->index(std::clamp(currentIndex().row() + rows, 0, last), 0));
}

void ChoiceList::keyPressEvent(QKeyEvent* event)
{
    if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter ||
         event->key() == Qt::Key_Space) &&
        currentIndex().isValid())
        emit chosen(currentIndex().row());
    else if (event->key() == Qt::Key_Escape)
        event->ignore();
    else
        QListView::keyPressEvent(event);
}

Popup::Popup(const QString& name, QWidget* window) : QWidget(window)
{
    setAccessibleName(name);
    setFocusPolicy(Qt::ClickFocus);
    window->installEventFilter(this);
}

void Popup::addTitle(const QString& words)
{
    auto* label = new Label(theme::text::listTitle, &theme::Colors::text, this);
    label->setText(words);
    m_parts.append({[label](qreal width) { return label->naturalHeight(width); },
                    [label](const QRectF& place) { label->place(place); }});
}

Label* Popup::addText(const QString& words)
{
    auto* label = new Label(theme::text::normal, &theme::Colors::body, this);
    label->setWrapped(textLine);
    label->setText(words);
    m_parts.append(
        {[label](qreal width) { return label->text().isEmpty() ? 0 : label->naturalHeight(width); },
         [label](const QRectF& place) { label->place(place); }, false, theme::gap});
    return label;
}

TextInput* Popup::addInput(const QString& name)
{
    auto* input = new TextInput(name, this);
    const qreal margin = theme::popup::inputMargin;
    m_parts.append({[=](qreal) { return theme::popup::inputHeight + 2 * margin; },
                    [=](const QRectF& place) {
                        input->setGeometry(place.adjusted(0, margin, 0, -margin).toRect());
                    }});
    return input;
}

ChoiceList* Popup::addChoices(const QString& name)
{
    auto* list = new ChoiceList(name, this);
    m_parts.append({[list](qreal) { return list->naturalHeight(); },
                    [list](const QRectF& place) { list->setGeometry(place.toRect()); }, true});
    return list;
}

void Popup::addButtons(const QList<Button*>& buttons)
{
    m_parts.append({[](qreal) { return theme::popup::inputHeight; },
                    [buttons](const QRectF& place) {
                        qreal left = place.left();
                        const bool isAlone = buttons.size() == 1;
                        for (Button* button : buttons) {
                            const qreal wide = isAlone ? place.width() : button->naturalWidth();
                            button->place({left, place.top(), wide, place.height()});
                            left += wide + theme::gap;
                        }
                    },
                    false, theme::gap});
}

void Popup::addScroll(QWidget* content, const std::function<qreal(qreal width)>& height)
{
    auto* area = new QScrollArea(this);
    area->setFrameShape(QFrame::NoFrame);
    area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    area->setAccessibleName(accessibleName());
    area->setWidget(content);
    area->viewport()->setAutoFillBackground(false);
    content->setAutoFillBackground(false);
    new ScrollThumb(area);
    m_parts.append({height,
                    [=](const QRectF& place) {
                        area->setGeometry(place.toRect());
                        content->resize(area->width(), qCeil(height(place.width())));
                    },
                    true, theme::gap});
}

void Popup::open(QWidget* focus)
{
    m_before = window()->focusWidget();
    arrange();
    raise();
    show();
    focus->setFocus(Qt::OtherFocusReason);
}

void Popup::close()
{
    if (isHidden())
        return;
    hide();
    if (m_before)
        m_before->setFocus(Qt::OtherFocusReason);
    emit closed();
    deleteLater();
}

void Popup::arrange()
{
    setGeometry(parentWidget()->rect());
    const qreal border = 1 + theme::popup::padding;
    const qreal wide = std::min<qreal>(theme::popup::width, width() - 2 * theme::gap);
    const qreal inside = wide - 2 * border;
    qreal all = 2 * border;
    for (const Part& part : std::as_const(m_parts))
        all += part.gapBefore + part.height(inside);
    const qreal tallest = std::floor(height() * theme::popup::tallest);
    const qreal missing = std::max<qreal>(0, all - tallest);
    const qreal high = all - missing;
    m_card =
        QRectF(std::round((width() - wide) / 2), std::round((height() - high) / 2), wide, high);
    qreal y = m_card.top() + border;
    for (const Part& part : std::as_const(m_parts)) {
        y += part.gapBefore;
        const qreal needed = part.height(inside);
        const qreal given = part.isFlexible ? std::max<qreal>(0, needed - missing) : needed;
        part.place({m_card.left() + border, y, inside, given});
        y += given;
    }
    update();
}

void Popup::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.fillRect(rect(), theme::backdrop());
    paint::box(painter, m_card, theme::largeRadius, theme::colors().card, theme::colors().line);
}

void Popup::mousePressEvent(QMouseEvent* event)
{
    if (!m_card.contains(event->position()))
        close();
}

void Popup::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Escape)
        close();
    // Other keys must not reach the window behind it.
    event->accept();
}

bool Popup::focusNextPrevChild(bool next)
{
    QList<QWidget*> stops;
    for (QWidget* widget : findChildren<QWidget*>()) {
        if (widget->isVisible() && widget->isEnabled() && widget->focusPolicy() & Qt::TabFocus)
            stops.append(widget);
    }
    if (stops.isEmpty())
        return true;
    const qsizetype now = stops.indexOf(window()->focusWidget());
    const qsizetype step = next ? 1 : stops.size() - 1;
    stops[(std::max<qsizetype>(0, now) + step) % stops.size()]->setFocus(
        next ? Qt::TabFocusReason : Qt::BacktabFocusReason);
    return true;
}

bool Popup::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::Resize)
        arrange();
    return QWidget::eventFilter(watched, event);
}

Notice::Notice(QWidget* parent) : QWidget(parent), m_hide(new QTimer(this))
{
    setAttribute(Qt::WA_TransparentForMouseEvents);
    m_hide->setSingleShot(true);
    m_hide->setInterval(noticeTime);
    connect(m_hide, &QTimer::timeout, this, &QWidget::hide);
    hide();
}

void Notice::show(const QString& words)
{
    m_words = words;
    setAccessibleName(words);
    if (words.isEmpty()) {
        hide();
        return;
    }
    const qreal room = parentWidget()->width() - 2 * theme::board::padding;
    const int wide =
        qCeil(std::min(room, paint::width(words, theme::text::button) + 2 * theme::popup::padding));
    const int high = qRound(theme::popup::inputHeight);
    setGeometry((parentWidget()->width() - wide) / 2,
                parentWidget()->height() - high - qRound(theme::page::activityTop), wide, high);
    raise();
    QWidget::show();
    m_hide->start();
    QAccessibleEvent event(this, QAccessible::Alert);
    QAccessible::updateAccessibility(&event);
}

void Notice::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    paint::box(painter, rect(), theme::boxRadius, theme::colors().card, theme::colors().line);
    paint::Row row(&painter,
                   QRectF(rect()).adjusted(theme::popup::padding, 0, -theme::popup::padding, 0),
                   theme::gap);
    row.text(m_words, theme::text::button, theme::colors().text);
}
