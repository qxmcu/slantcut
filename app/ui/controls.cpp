#include "ui/controls.h"

#include <QAbstractScrollArea>
#include <QAccessibleWidget>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QScrollArea>
#include <QTimer>

using namespace Qt::StringLiterals;

namespace
{
constexpr int thumbRoom = 10;
constexpr int thumbWidth = 6;
constexpr int smallestThumb = 32;

bool fromKeyboard(Qt::FocusReason reason)
{
    return reason == Qt::TabFocusReason || reason == Qt::BacktabFocusReason ||
           reason == Qt::ShortcutFocusReason;
}

QAccessibleInterface* readLabel(const QString&, QObject* object)
{
    auto* label = qobject_cast<Label*>(object);
    return label ? new QAccessibleWidget(label, QAccessible::StaticText, label->text()) : nullptr;
}
} // namespace

QPointF placeWidget(QWidget& widget, const QRectF& place)
{
    const QRect around = place.toAlignedRect();
    widget.setGeometry(around);
    return place.topLeft() - around.topLeft();
}

Button::Button(const QString& name, const Look& look, Content content, QWidget* parent)
    : QPushButton(name, parent), m_look(look), m_content(std::move(content))
{
    setAccessibleName(name);
    setAttribute(Qt::WA_Hover);
    setCursor(Qt::PointingHandCursor);
    setAutoDefault(false);
}

Button* Button::iconButton(const QString& name, const QString& icon, QWidget* parent)
{
    auto* button = new Button(
        name, {.radius = theme::radius},
        [icon](paint::Row& row, bool isLit) {
            row.icon(icon, theme::icon, isLit ? theme::colors().text : theme::colors().muted);
        },
        parent);
    button->setToolTip(name);
    return button;
}

Button* Button::primary(const QString& name, const QString& icon, QWidget* parent)
{
    return new Button(
        name,
        {.padding = theme::bar::controlPadding,
         .gap = theme::bar::createGap,
         .fill = &theme::Colors::accent,
         .hoverFill = &theme::Colors::accent,
         .brightens = true},
        [name, icon](paint::Row& row, bool) {
            if (!icon.isEmpty())
                row.icon(icon, theme::icon, theme::colors().side);
            row.text(name, theme::text::primary, theme::colors().side);
        },
        parent);
}

Button* Button::plain(const QString& name, QWidget* parent)
{
    return new Button(
        name, {.padding = theme::bar::controlPadding},
        [name](paint::Row& row, bool) {
            row.text(name, theme::text::button, theme::colors().text);
        },
        parent);
}

void Button::setContent(Content content)
{
    m_content = std::move(content);
    updateGeometry();
    update();
}

qreal Button::naturalWidth() const
{
    paint::Row row(nullptr, QRectF(0, 0, 0, theme::iconButton), m_look.gap);
    m_content(row, false);
    return row.used() + 2 * m_look.padding;
}

QSize Button::sizeHint() const
{
    return {qCeil(naturalWidth()), qCeil(theme::bar::controlHeight)};
}

void Button::place(const QRectF& place)
{
    m_corner = placeWidget(*this, place);
    m_size = place.size();
}

void Button::setLit(bool lit)
{
    if (m_isLit == lit)
        return;
    m_isLit = lit;
    update();
}

void Button::paintEvent(QPaintEvent*)
{
    const bool isOver = (underMouse() && isEnabled()) || isDown();
    if (m_look.isQuiet && !isOver && !m_isLit && !hasFocus())
        return;
    const theme::Colors& colors = theme::colors();
    const QRectF area(m_corner, m_size.isEmpty() ? QSizeF(size()) : m_size);
    QPainter painter(this);
    if (!isEnabled())
        painter.setOpacity(0.5);
    const theme::Role fill = isOver ? m_look.hoverFill : m_look.fill;
    if (fill || m_look.line) {
        QColor color = fill ? colors.*fill : QColor();
        if (fill && isOver && m_look.brightens)
            color = color.lighter(isDown() ? 120 : 110);
        else if (fill && isDown())
            color = colors.line;
        paint::box(painter, area, m_look.radius, color,
                   m_look.line ? colors.*m_look.line : QColor());
    }
    paint::Row row(&painter, area.adjusted(m_look.padding, 0, -m_look.padding, 0), m_look.gap);
    m_content(row, isOver);
    if (m_showsFocus && hasFocus())
        paint::focusRing(painter, area, m_look.radius);
}

void Button::focusInEvent(QFocusEvent* event)
{
    m_showsFocus = fromKeyboard(event->reason());
    QPushButton::focusInEvent(event);
}

void Button::focusOutEvent(QFocusEvent* event)
{
    m_showsFocus = false;
    QPushButton::focusOutEvent(event);
}

void Button::keyPressEvent(QKeyEvent* event)
{
    m_showsFocus = true;
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        click();
        return;
    }
    QPushButton::keyPressEvent(event);
}

void Button::enterEvent(QEnterEvent* event)
{
    QPushButton::enterEvent(event);
    update();
}

void Button::leaveEvent(QEvent* event)
{
    QPushButton::leaveEvent(event);
    update();
}

Label::Label(const theme::TextStyle& style, theme::Role color, QWidget* parent)
    : QWidget(parent), m_style(style), m_color(color)
{
    setAttribute(Qt::WA_TransparentForMouseEvents);
    static const bool installed = [] {
        QAccessible::installFactory(readLabel);
        return true;
    }();
    Q_UNUSED(installed)
}

void Label::setText(const QString& words)
{
    if (m_text == words)
        return;
    m_text = words;
    update();
    QAccessibleEvent event(this, QAccessible::NameChanged);
    QAccessible::updateAccessibility(&event);
}

void Label::setColor(theme::Role color)
{
    m_color = color;
    update();
}

void Label::setWrapped(qreal lineHeight, bool balanced)
{
    m_wrapHeight = lineHeight;
    m_isBalanced = balanced;
}

void Label::setAlignment(Qt::Alignment alignment)
{
    m_alignment = alignment;
}

void Label::setBox(theme::Role fill)
{
    m_box = fill;
}

qreal Label::naturalWidth() const
{
    return paint::width(m_text, m_style) + (m_box ? 2 * theme::countPaddingX : 0);
}

qreal Label::naturalHeight(qreal width) const
{
    if (m_wrapHeight == 0)
        return paint::lineHeight(m_style);
    return paint::Lines(m_text, m_style, m_wrapHeight, width, m_isBalanced).height();
}

void Label::place(const QRectF& place)
{
    m_corner = placeWidget(*this, place);
    m_size = place.size();
}

void Label::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    const QSizeF area = m_size.isEmpty() ? QSizeF(size()) : m_size;
    const QColor color = theme::colors().*m_color;
    if (m_wrapHeight > 0) {
        paint::Lines(m_text, m_style, m_wrapHeight, area.width(), m_isBalanced)
            .draw(painter, m_corner, color, m_alignment, area.width());
        return;
    }
    if (m_box)
        paint::box(painter, QRectF(m_corner, area), theme::smallRadius, theme::colors().*m_box);
    const qreal inset = m_box ? theme::countPaddingX : 0;
    const QString shown = paint::elided(m_text, m_style, area.width() - 2 * inset);
    const qreal room = area.width() - paint::width(shown, m_style);
    const qreal x = m_alignment & Qt::AlignHCenter ? room / 2
                    : m_alignment & Qt::AlignRight ? room
                                                   : inset;
    paint::text(painter, m_corner.x() + x, m_corner.y(), area.height(), shown, m_style, color);
}

Picture::Picture(Paint paint, QWidget* parent) : QWidget(parent), m_paint(std::move(paint))
{
    setAttribute(Qt::WA_TransparentForMouseEvents);
}

void Picture::setPaint(Paint paint)
{
    m_paint = std::move(paint);
    update();
}

void Picture::place(const QRectF& place)
{
    m_corner = placeWidget(*this, place);
    m_size = place.size();
}

void Picture::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    m_paint(painter, QRectF(m_corner, m_size));
}

TextInput::TextInput(const QString& name, QWidget* parent) : QLineEdit(parent)
{
    // Qt would fill the corners of the rounded box.
    QPalette clear;
    clear.setColor(QPalette::Base, Qt::transparent);
    setPalette(clear);
    setAccessibleName(name);
    setPlaceholderText(name);
    setFrame(false);
    setFont(theme::font(theme::text::normal));
    setAttribute(Qt::WA_MacShowFocusRect, false);
    const int side = qRound(theme::popup::rowPadding) - 2;
    setTextMargins(side, 0, side, 0);
}

void TextInput::setPlain()
{
    m_isPlain = true;
    setTextMargins(0, 0, 0, 0);
}

void TextInput::paintEvent(QPaintEvent* event)
{
    if (!m_isPlain) {
        QPainter painter(this);
        const theme::Colors& colors = theme::colors();
        paint::box(painter, rect(), theme::boxRadius, colors.card,
                   hasFocus() ? colors.accent : colors.line);
    }
    QLineEdit::paintEvent(event);
}

Edge::Edge(QWidget* parent) : QWidget(parent)
{
    setCursor(Qt::SplitHCursor);
}

void Edge::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton)
        m_grab = width() / 2 - qRound(event->position().x());
}

void Edge::mouseMoveEvent(QMouseEvent* event)
{
    if (m_grab)
        emit dragged(mapToParent(event->position().toPoint()).x() + *m_grab);
}

void Edge::mouseReleaseEvent(QMouseEvent*)
{
    if (std::exchange(m_grab, {}))
        emit released();
}

void Edge::mouseDoubleClickEvent(QMouseEvent*)
{
    emit doubleClicked();
}

ScrollThumb::ScrollThumb(QAbstractScrollArea* area, Qt::Orientation orientation)
    : QWidget(area), m_area(area),
      m_bar(orientation == Qt::Vertical ? area->verticalScrollBar() : area->horizontalScrollBar()),
      m_orientation(orientation), m_hide(new QTimer(this))
{
    if (orientation == Qt::Vertical)
        area->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    else
        area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_hide->setSingleShot(true);
    m_hide->setInterval(900);
    connect(m_hide, &QTimer::timeout, this, &ScrollThumb::refresh);
    connect(m_bar, &QScrollBar::rangeChanged, this, &ScrollThumb::refresh);
    connect(m_bar, &QScrollBar::valueChanged, this, [this] {
        m_hide->start();
        refresh();
    });
    // The page also carries this along when it moves the other way.
    connect(orientation == Qt::Vertical ? area->horizontalScrollBar() : area->verticalScrollBar(),
            &QScrollBar::valueChanged, this, &ScrollThumb::refresh);
    area->installEventFilter(this);
    hide();
}

bool ScrollThumb::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::Resize) {
        arrange();
    } else if (event->type() == QEvent::Enter || event->type() == QEvent::Leave) {
        m_isOver = event->type() == QEvent::Enter;
        refresh();
    }
    return QWidget::eventFilter(watched, event);
}

void ScrollThumb::arrange()
{
    const QSize room = m_area->size();
    QRect place = m_orientation == Qt::Vertical
                      ? QRect(room.width() - thumbRoom, 0, thumbRoom, room.height())
                      : QRect(0, room.height() - thumbRoom, room.width(), thumbRoom);
    // Qt moves the picture of a page that nothing lies on, and draws all of it again otherwise.
    // As a part of the page, this only costs its own strip.
    const auto* scroll = qobject_cast<QScrollArea*>(m_area);
    QWidget* page = scroll && scroll->widget() ? scroll->widget() : m_area->viewport();
    if (parentWidget() != page)
        setParent(page);
    setGeometry(place.translated(page->mapFrom(m_area, QPoint())));
    raise();
}

void ScrollThumb::refresh()
{
    const bool wanted =
        m_bar->maximum() > m_bar->minimum() && (m_isOver || m_grab || m_hide->isActive());
    if (wanted) {
        arrange();
        show();
    } else {
        hide();
    }
    update();
}

QRectF ScrollThumb::thumb() const
{
    const bool upright = m_orientation == Qt::Vertical;
    const qreal room = (upright ? height() : width()) - 4;
    const qreal range = m_bar->maximum() - m_bar->minimum();
    const qreal length =
        std::max<qreal>(smallestThumb, room * m_bar->pageStep() / (range + m_bar->pageStep()));
    const qreal start =
        2 + (range > 0 ? (room - length) * (m_bar->value() - m_bar->minimum()) / range : 0);
    return upright ? QRectF(2, start, thumbWidth, length) : QRectF(start, 2, length, thumbWidth);
}

void ScrollThumb::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    QColor color = theme::colors().muted;
    color.setAlphaF(m_grab ? 0.7F : 0.4F);
    paint::box(painter, thumb(), thumbWidth / 2.0, color);
}

void ScrollThumb::mousePressEvent(QMouseEvent* event)
{
    const QRectF place = thumb();
    const bool upright = m_orientation == Qt::Vertical;
    const qreal at = upright ? event->position().y() : event->position().x();
    const qreal start = upright ? place.top() : place.left();
    const qreal length = upright ? place.height() : place.width();
    m_grab = at >= start && at <= start + length ? at - start : length / 2;
    mouseMoveEvent(event);
}

void ScrollThumb::mouseMoveEvent(QMouseEvent* event)
{
    if (!m_grab)
        return;
    const QRectF place = thumb();
    const bool upright = m_orientation == Qt::Vertical;
    const qreal at = upright ? event->position().y() : event->position().x();
    const qreal room = (upright ? height() - place.height() : width() - place.width()) - 4;
    if (room > 0)
        m_bar->setValue(m_bar->minimum() +
                        qRound((at - *m_grab - 2) / room * (m_bar->maximum() - m_bar->minimum())));
    update();
}

void ScrollThumb::mouseReleaseEvent(QMouseEvent*)
{
    m_grab.reset();
    refresh();
}
