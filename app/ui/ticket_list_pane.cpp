#include "ui/ticket_list_pane.h"

#include "ui/controls.h"
#include "ui/state_pane.h"
#include "ui/ticket_list_delegate.h"
#include "ui/ticket_list_model.h"

#include <QFocusEvent>
#include <QLineEdit>

using namespace Qt::StringLiterals;

namespace
{
// Remembers whether the keyboard brought the focus here, which is when it needs to be visible.
class TicketList : public QListView
{
public:
    using QListView::QListView;

protected:
    void focusInEvent(QFocusEvent* event) override
    {
        show(event->reason() == Qt::TabFocusReason || event->reason() == Qt::BacktabFocusReason);
        QListView::focusInEvent(event);
    }
    void keyPressEvent(QKeyEvent* event) override
    {
        show(true);
        QListView::keyPressEvent(event);
    }
    void mousePressEvent(QMouseEvent* event) override
    {
        show(false);
        QListView::mousePressEvent(event);
    }

private:
    void show(bool focus)
    {
        setProperty("showsFocus", focus);
        viewport()->update();
    }
};
} // namespace

TicketListPane::TicketListPane(QWidget* parent)
    : QWidget(parent), m_model(new TicketListModel(this)), m_filter(new TicketListFilter(this)),
      m_title(new Label(theme::text::listTitle, &theme::Colors::text, this)),
      m_count(new Label(theme::text::count, &theme::Colors::muted, this)),
      m_filterButton(Button::iconButton(tr("Filter by status"), u"list-filter"_s, this)),
      m_orderButton(Button::iconButton(tr("Reverse order"), u"arrow-down-up"_s, this)),
      m_list(new TicketList(this)), m_state(new StatePane(this))
{
    m_count->setBox(&theme::Colors::hover);
    m_filter->setSourceModel(m_model);
    m_filter->sort(0, Qt::DescendingOrder);
    m_list->setModel(m_filter);
    m_list->setItemDelegate(new TicketListDelegate(m_list));
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setAttribute(Qt::WA_MacShowFocusRect, false);
    m_list->setUniformItemSizes(true);
    m_list->setMouseTracking(true);
    m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->setAccessibleName(tr("Tickets"));
    new ScrollThumb(m_list);
    setFocusProxy(m_list);

    connect(m_list->selectionModel(), &QItemSelectionModel::currentChanged, this,
            [this](const QModelIndex& now) {
                if (now.isValid())
                    emit ticketChosen(now.data(TicketListModel::KeyRole).toString());
            });
    connect(m_filterButton, &Button::clicked, this, &TicketListPane::filterClicked);
    connect(m_orderButton, &Button::clicked, this, [this] {
        const bool isDescending = m_filter->sortOrder() == Qt::DescendingOrder;
        m_filter->sort(0, isDescending ? Qt::AscendingOrder : Qt::DescendingOrder);
        m_list->scrollTo(m_list->currentIndex());
    });
    connect(m_state, &StatePane::buttonClicked, this, [this] {
        if (m_problem == Problem::None && !status().isEmpty())
            setStatus({});
        else
            emit retryClicked();
    });
}

void TicketListPane::showLoading(const QString& title)
{
    m_title->setText(title);
    m_model->setTickets({});
    m_filter->setStatus({});
    m_problem = Problem::Loading;
    m_hasMore = false;
    updateState();
}

void TicketListPane::showTickets(const QList<TicketSummary>& tickets, bool hasMore)
{
    const QString open = currentKey();
    const bool isFirst = m_model->rowCount() == 0;
    const int scroll = m_list->verticalScrollBar()->value();
    m_model->setTickets(tickets);
    m_hasMore = hasMore;
    m_problem = Problem::None;
    updateState();
    if (!select(open) && isFirst)
        m_list->setCurrentIndex(m_filter->index(0, 0));
    if (!isFirst)
        m_list->verticalScrollBar()->setValue(scroll);
}

void TicketListPane::showError(const JiraError& error)
{
    m_model->setTickets({});
    m_problem = Problem::Failed;
    m_state->showError(error, tr("Tickets did not load"));
    updateState();
}

void TicketListPane::setEmptyText(const QString& title, const QString& text)
{
    m_emptyTitle = title;
    m_emptyText = text;
}

void TicketListPane::updateState()
{
    const int count = m_filter->rowCount();
    m_count->setText(QString::number(count) + (m_hasMore ? u"+"_s : QString()));
    m_count->setVisible(m_problem == Problem::None);
    m_filterButton->setEnabled(m_model->rowCount() > 0);
    m_orderButton->setEnabled(m_model->rowCount() > 0);
    const QWidget* focused = window()->focusWidget();
    const bool hadFocus = focused && (focused == m_state || m_state->isAncestorOf(focused));
    // A new window chooses who holds the focus only when it is shown.
    const bool isUnmoved = focused == m_holdsFocus || !m_holdsFocus || m_holdsFocus == m_list;
    const bool isTyping = qobject_cast<const QLineEdit*>(focused) != nullptr;
    const bool isWaiting = m_wantsFocus && isUnmoved && !isTyping;
    const bool showList = m_problem == Problem::None && count > 0;
    const bool losesFocus = !showList && focused == m_list;
    m_list->setVisible(showList);
    m_state->setVisible(!showList);
    // Something else held the focus while there was no list to give it to.
    if (showList && (hadFocus || isWaiting))
        m_list->setFocus();
    if (showList)
        m_wantsFocus = false;
    if (losesFocus)
        focusList();
    if (m_problem == Problem::Loading)
        m_state->show(tr("Loading tickets"));
    else if (m_problem == Problem::None && count == 0 && !status().isEmpty())
        m_state->show(tr("No matching tickets"),
                      tr("No ticket here has the status %1.").arg(status()),
                      tr("Show all statuses"));
    else if (m_problem == Problem::None && count == 0)
        m_state->show(m_emptyTitle, m_emptyText, tr("Refresh"));
    arrange();
}

void TicketListPane::arrange()
{
    const qreal high = theme::list::headerHeight;
    qreal right = width() - 1 - theme::list::headerRight;
    for (Button* button : {m_orderButton, m_filterButton}) {
        const qreal size = theme::iconButton;
        button->place({right - size, (high - size) / 2, size, size});
        right -= size + theme::list::headerGap;
    }
    const qreal count = m_count->naturalWidth();
    qreal left = theme::list::headerLeft;
    const qreal title =
        std::min(m_title->naturalWidth(), right - left - count - theme::list::headerGap);
    m_title->place({left, 0, title, high});
    left += title + theme::list::headerGap;
    m_count->place({left, (high - theme::countHeight) / 2, count, theme::countHeight});
    const int top = theme::list::headerHeight;
    m_list->setGeometry(theme::list::side, top, width() - 1 - 2 * theme::list::side,
                        height() - top);
    m_state->setGeometry(0, top, width() - 1, height() - top);
}

void TicketListPane::resizeEvent(QResizeEvent*)
{
    arrange();
}

void TicketListPane::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.fillRect(width() - 1, 0, 1, height(), theme::colors().line);
}

void TicketListPane::move(int rows)
{
    const int row =
        std::clamp(m_list->currentIndex().row() + rows, 0, std::max(0, m_filter->rowCount() - 1));
    m_list->setCurrentIndex(m_filter->index(row, 0));
}

bool TicketListPane::select(const QString& key)
{
    for (int i = 0; i < m_filter->rowCount(); ++i) {
        const QModelIndex index = m_filter->index(i, 0);
        if (index.data(TicketListModel::KeyRole).toString() != key)
            continue;
        m_list->setCurrentIndex(index);
        return true;
    }
    return false;
}

void TicketListPane::selectNone()
{
    m_list->setCurrentIndex({});
    m_list->clearSelection();
}

QString TicketListPane::currentKey() const
{
    return m_list->currentIndex().data(TicketListModel::KeyRole).toString();
}

const QList<TicketSummary>& TicketListPane::tickets() const
{
    return m_model->tickets();
}

QStringList TicketListPane::statuses() const
{
    QList<TicketSummary> known;
    for (const TicketSummary& ticket : tickets()) {
        if (std::ranges::none_of(known, [&](const auto& k) { return k.status == ticket.status; }))
            known.append(ticket);
    }
    // In the order work moves.
    std::ranges::stable_sort(known, {}, &TicketSummary::statusGroup);
    QStringList names;
    for (const TicketSummary& ticket : std::as_const(known))
        names.append(ticket.status);
    return names;
}

QString TicketListPane::status() const
{
    return m_filter->status();
}

void TicketListPane::setStatus(const QString& name)
{
    m_filter->setStatus(name);
    updateState();
    if (!m_list->currentIndex().isValid())
        m_list->setCurrentIndex(m_filter->index(0, 0));
}

void TicketListPane::setSort(int role)
{
    m_filter->setSortRole(role);
    m_filter->sort(0, Qt::DescendingOrder);
}

void TicketListPane::focusList()
{
    m_list->setFocus(Qt::OtherFocusReason);
    // While the list is hidden, Qt gives the focus to another widget. If the user has not moved
    // it by the time the tickets arrive, the list takes it back.
    m_wantsFocus = m_list->isHidden();
    m_holdsFocus = window()->focusWidget();
}
