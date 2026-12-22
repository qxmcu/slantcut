#include "ui/board_view.h"

#include "ui/controls.h"
#include "ui/state_pane.h"
#include "ui/ticket_list_model.h"

#include <QDrag>
#include <QDragEnterEvent>
#include <QListView>
#include <QLocale>
#include <QMimeData>
#include <QScrollArea>
#include <QStyledItemDelegate>

using namespace Qt::StringLiterals;

namespace
{
const QString ticketType = u"application/x-slantcut-ticket"_s;

constexpr qreal laneTop = theme::board::lanePadding + theme::board::headTop + theme::iconButton +
                          theme::board::headBottom;
constexpr qreal tagHeight = 22;
constexpr qreal summaryHeight = 16;
constexpr qreal headerHeight = theme::board::titleHeight + theme::board::summaryTop +
                               summaryHeight + theme::board::summaryBottom;

qreal cardHeight(const TicketSummary& ticket, qreal width)
{
    const paint::Lines title(ticket.title, theme::text::cardTitle, theme::cardTitleLine,
                             width - 2 * theme::board::cardPadding);
    return 2 * theme::board::cardPadding + theme::board::cardTop + theme::board::cardTitleTop +
           title.height() + theme::board::cardTitleBottom + tagHeight;
}

void paintCard(QPainter& painter, const QRectF& place, const TicketSummary& ticket, bool isLit)
{
    const theme::Colors& colors = theme::colors();
    paint::box(painter, place.translated(0, 1), theme::cardRadius, theme::cardShadow());
    paint::box(painter, place.adjusted(-1, 0, 1, 2), theme::cardRadius + 1, theme::cardShadow());
    paint::box(painter, place, theme::cardRadius, isLit ? colors.hover : colors.card, colors.line);
    const qreal padding = theme::board::cardPadding;
    const QRectF inside = place.adjusted(padding, padding, -padding, -padding);

    paint::Row top(&painter, {inside.left(), inside.top(), inside.width(), theme::board::cardTop},
                   theme::gap);
    if (!ticket.priority.isEmpty()) {
        const paint::Symbol priority = paint::prioritySymbol(ticket.priority);
        paint::Row lifted(&painter,
                          {inside.left(), inside.top() - theme::board::priorityLift, inside.width(),
                           theme::board::cardTop},
                          theme::gap);
        lifted.rightIcon(priority.icon, theme::smallIcon, colors.*priority.color);
    }
    const paint::Symbol type = paint::typeSymbol(ticket);
    top.icon(type.icon, theme::smallIcon, colors.*type.color);
    top.text(ticket.key, theme::text::meta, colors.muted);

    const paint::Lines title(ticket.title, theme::text::cardTitle, theme::cardTitleLine,
                             inside.width());
    title.draw(painter,
               {inside.left(), inside.top() + theme::board::cardTop + theme::board::cardTitleTop},
               colors.text);

    paint::Row bottom(&painter,
                      {inside.left(), inside.bottom() - tagHeight, inside.width(), tagHeight},
                      theme::gap);
    if (!ticket.assignee.isEmpty())
        bottom.rightAvatar(ticket.assignee, theme::avatar);
    if (!ticket.tag.isEmpty())
        bottom.tag(ticket.tag, theme::text::cardTag, colors.hover, colors.body);
}

// The cards of one column, as tall as all of them so that the board scrolls as one page.
class CardList : public QListView
{
public:
    CardList(const QString& name, bool canDrag, QWidget* parent)
        : QListView(parent), m_model(new TicketListModel(this))
    {
        setAccessibleName(name);
        setModel(m_model);
        setFrameShape(QFrame::NoFrame);
        setAttribute(Qt::WA_MacShowFocusRect, false);
        setMouseTracking(true);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        viewport()->setAutoFillBackground(false);
        setDragEnabled(canDrag);
        viewport()->setCursor(canDrag ? Qt::OpenHandCursor : Qt::PointingHandCursor);
        setSelectionMode(SingleSelection);
        setItemDelegate(new Delegate(this));
    }

    TicketListModel* tickets() const
    {
        return m_model;
    }

    qreal arrange(qreal width)
    {
        m_tops = {0};
        for (const TicketSummary& ticket : m_model->tickets())
            m_tops.append(m_tops.last() + cardHeight(ticket, width) + theme::board::cardGap);
        scheduleDelayedItemsLayout();
        return m_tops.last();
    }

    // Where the first card starts inside this widget, which sits on whole pixels.
    void setInset(const QPointF& inset, qreal width)
    {
        m_inset = inset;
        m_cardWidth = width;
    }

protected:
    void startDrag(Qt::DropActions) override
    {
        const QModelIndex index = currentIndex();
        if (!index.isValid())
            return;
        const auto ticket = index.data(TicketListModel::TicketRole).value<TicketSummary>();
        const QRectF place = card(index.row());
        QPixmap picture(place.size().toSize() * devicePixelRatio());
        picture.setDevicePixelRatio(devicePixelRatio());
        picture.fill(Qt::transparent);
        QPainter painter(&picture);
        painter.setOpacity(0.9);
        paintCard(painter, QRectF(QPointF(), place.size()), ticket, false);
        painter.end();
        auto* carried = new QMimeData;
        carried->setData(ticketType, ticket.key.toUtf8());
        auto* drag = new QDrag(this);
        drag->setMimeData(carried);
        drag->setPixmap(picture);
        drag->setHotSpot(viewport()->mapFromGlobal(QCursor::pos()) - place.topLeft().toPoint());
        drag->exec(Qt::MoveAction);
    }

    void wheelEvent(QWheelEvent* event) override
    {
        event->ignore();
    }

    void keyPressEvent(QKeyEvent* event) override
    {
        if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) &&
            currentIndex().isValid())
            emit clicked(currentIndex());
        else
            QListView::keyPressEvent(event);
    }

    void focusOutEvent(QFocusEvent* event) override
    {
        QListView::focusOutEvent(event);
        setCurrentIndex({});
    }

    void focusInEvent(QFocusEvent* event) override
    {
        QListView::focusInEvent(event);
        if (event->reason() != Qt::MouseFocusReason && !currentIndex().isValid())
            setCurrentIndex(m_model->index(0, 0));
    }

private:
    QRectF card(int row) const
    {
        return {m_inset.x(), m_inset.y() + m_tops[row], m_cardWidth,
                m_tops[row + 1] - m_tops[row] - theme::board::cardGap};
    }

    class Delegate : public QStyledItemDelegate
    {
    public:
        explicit Delegate(CardList* list) : QStyledItemDelegate(list), m_list(list) {}

        void paint(QPainter* painter, const QStyleOptionViewItem& option,
                   const QModelIndex& index) const override
        {
            // Boxes start on whole pixels, like in browsers, so that their lines stay sharp.
            const QRectF exact = m_list->card(index.row());
            const QPoint window = m_list->mapTo(m_list->window(), QPoint());
            const qreal top = std::round(exact.top() + window.y()) - window.y();
            const qreal bottom = std::round(exact.bottom() + window.y()) - window.y();
            const QRectF place(exact.left(), top, exact.width(), bottom - top);
            painter->save();
            // The shadow reaches a little outside the row.
            painter->setClipping(false);
            paintCard(*painter, place,
                      index.data(TicketListModel::TicketRole).value<TicketSummary>(),
                      option.state & QStyle::State_MouseOver);
            if (option.state & QStyle::State_HasFocus)
                paint::focusRing(*painter, place, theme::cardRadius);
            painter->restore();
        }

        QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex& index) const override
        {
            const int row = index.row();
            if (row + 1 >= m_list->m_tops.size())
                return {};
            return {qRound(m_list->m_cardWidth),
                    qFloor(m_list->m_tops[row + 1]) - qFloor(m_list->m_tops[row])};
        }

    private:
        CardList* m_list;
    };

    TicketListModel* m_model;
    QList<qreal> m_tops{0};
    QPointF m_inset;
    qreal m_cardWidth = 0;
};
} // namespace

// One column of the board.
class Lane : public QWidget
{
    Q_OBJECT

public:
    Lane(const BoardColumn& column, const QList<TicketSummary>& tickets, bool canChange,
         QWidget* parent)
        : QWidget(parent), m_column(column), m_count(int(tickets.size())),
          m_cards(new CardList(column.name, canChange, this)),
          m_add(Button::iconButton(tr("Add an issue to %1").arg(column.name), u"plus"_s, this))
    {
        setAccessibleName(tr("%1, %2 issues").arg(column.name).arg(m_count));
        setAcceptDrops(canChange);
        m_add->setContent(
            [](paint::Row& row, bool) { row.icon(u"plus"_s, theme::icon, theme::colors().text); });
        m_cards->tickets()->setTickets(tickets);
        connect(m_cards, &QListView::clicked, this, [this](const QModelIndex& index) {
            emit ticketChosen(index.data(TicketListModel::KeyRole).toString());
        });
        connect(m_add, &Button::clicked, this, &Lane::addClicked);
    }

    qreal arrangeCards(qreal width)
    {
        m_cardsHeight = m_cards->arrange(width - 2 * theme::board::lanePadding);
        return laneTop + m_cardsHeight + theme::board::lanePadding;
    }

    void place(const QRectF& place)
    {
        m_place = QRectF(placeWidget(*this, place), place.size());
        const qreal padding = theme::board::lanePadding;
        const qreal inside = place.width() - 2 * padding;
        const qreal size = theme::iconButton;
        m_add->place({m_place.right() - padding - theme::board::headRight - size,
                      m_place.top() + padding + theme::board::headTop, size, size});
        const QRectF cards(m_place.left() + padding, m_place.top() + laneTop, inside,
                           m_cardsHeight);
        const QPointF inset = placeWidget(*m_cards, cards.adjusted(0, 0, 0, 1));
        m_cards->setInset(inset, inside);
    }

signals:
    void ticketChosen(const QString& key);
    void addClicked();
    void dropped(const QString& key);

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        const theme::Colors& colors = theme::colors();
        const QRectF box(m_place.left(), std::round(y() + m_place.top()) - y(), m_place.width(),
                         m_place.height());
        paint::box(painter, box, theme::largeRadius, colors.side,
                   m_isTarget ? colors.accent : QColor());
        const qreal left = m_place.left() + theme::board::lanePadding + theme::board::headLeft;
        paint::Row head(&painter,
                        {left, m_place.top() + theme::board::lanePadding + theme::board::headTop,
                         m_add->x() - left - theme::gap, theme::iconButton},
                        theme::gap);
        head.status(m_column.group);
        head.text(m_column.name, theme::text::laneTitle, colors.text);
        head.count(QString::number(m_count));
    }

    void dragEnterEvent(QDragEnterEvent* event) override
    {
        if (!event->mimeData()->hasFormat(ticketType))
            return;
        event->acceptProposedAction();
        setTarget(true);
    }

    void dragLeaveEvent(QDragLeaveEvent*) override
    {
        setTarget(false);
    }

    void dropEvent(QDropEvent* event) override
    {
        setTarget(false);
        event->acceptProposedAction();
        emit dropped(QString::fromUtf8(event->mimeData()->data(ticketType)));
    }

private:
    void setTarget(bool isTarget)
    {
        m_isTarget = isTarget;
        update();
    }

    BoardColumn m_column;
    int m_count;
    CardList* m_cards;
    Button* m_add;
    QRectF m_place;
    qreal m_cardsHeight = 0;
    bool m_isTarget = false;
};

BoardView::BoardView(TicketSource& source, QWidget* parent)
    : QWidget(parent), m_source(source), m_state(new StatePane(this)),
      m_scroll(new QScrollArea(this)), m_page(new QWidget),
      m_header(new Picture(
          [this](QPainter& painter, const QRectF& place) { paintHeader(painter, place); }, m_page))
{
    setAccessibleName(tr("Board"));
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setFocusPolicy(Qt::NoFocus);
    m_scroll->setWidget(m_page);
    new ScrollThumb(m_scroll);
    new ScrollThumb(m_scroll, Qt::Horizontal);
    m_scroll->hide();
    connect(m_state, &StatePane::buttonClicked, this, [this] {
        if (m_opensJira)
            emit openInJiraClicked();
        else
            refresh();
    });
}

void BoardView::open(const Space& space)
{
    if (space.key != m_space.key) {
        m_hasBoard = false;
        m_scroll->hide();
        m_state->show(tr("Loading the board"));
        m_state->QWidget::show();
    }
    m_space = space;
    refresh();
}

void BoardView::refresh()
{
    if (m_space.key.isEmpty())
        return;
    m_source.fetchBoard(m_space.key, this, [this, request = ++m_request](const BoardReply& reply) {
        if (request != m_request)
            return;
        m_opensJira = false;
        if (!reply.error && reply.board.id != 0 &&
            (!reply.board.hasSprints || !reply.board.sprint.isEmpty())) {
            show(reply.board);
            return;
        }
        // An old board is more useful than an empty page.
        if (reply.error && m_hasBoard) {
            emit failed(reply.error);
            return;
        }
        m_hasBoard = false;
        if (reply.error) {
            m_state->showError(reply.error, tr("The board did not load"));
        } else {
            m_opensJira = true;
            if (reply.board.id == 0)
                m_state->show(tr("No board yet"),
                              tr("%1 has no board. You can make one in Jira.").arg(m_space.name),
                              tr("Open Jira"));
            else
                m_state->show(tr("No sprint is running"),
                              tr("Start a sprint in Jira to see its tickets here."),
                              tr("Open Jira"));
        }
        m_scroll->hide();
        m_state->QWidget::show();
    });
}

void BoardView::show(const Board& board)
{
    m_board = board;
    m_hasBoard = true;
    for (Lane* lane : std::exchange(m_lanes, {})) {
        lane->hide();
        lane->deleteLater();
    }
    for (const BoardColumn& column : board.columns) {
        QList<TicketSummary> tickets;
        for (const TicketSummary& ticket : board.tickets) {
            if (column.statusIds.contains(ticket.statusId))
                tickets.append(ticket);
        }
        auto* lane = new Lane(column, tickets, m_source.editing() != nullptr, m_page);
        connect(lane, &Lane::ticketChosen, this, &BoardView::ticketChosen);
        connect(lane, &Lane::addClicked, this, [this, column] { emit createClicked(column.name); });
        connect(lane, &Lane::dropped, this,
                [this, column](const QString& key) { moveTicket(key, column); });
        m_lanes.append(lane);
    }
    m_state->hide();
    m_scroll->show();
    arrange();
    for (Lane* lane : std::as_const(m_lanes))
        lane->show();
}

void BoardView::moveTicket(const QString& key, const BoardColumn& column)
{
    const auto ticket = std::ranges::find(m_board.tickets, key, &TicketSummary::key);
    if (ticket == m_board.tickets.end() || column.statusIds.contains(ticket->statusId))
        return;
    m_source.editing()->change(key, TicketEditing::Field::Status, column.name);
    emit changed();
}

void BoardView::paintHeader(QPainter& painter, const QRectF& place) const
{
    const theme::Colors& colors = theme::colors();
    const bool hasSprint = !m_board.sprint.isEmpty();
    const QRectF top(place.left(), place.top(), place.width(), theme::board::titleHeight);

    // The avatars overlap, the last one in front.
    constexpr qsizetype mostPeople = 8;
    const QStringList people = m_board.people.first(std::min(mostPeople, m_board.people.size()));
    const qreal size = theme::largeAvatar;
    qreal x = top.right() - size - (people.size() - 1) * theme::board::avatarStep + 0.0;
    const qreal peopleLeft = people.isEmpty() ? top.right() : x;
    for (const QString& person : people) {
        const QRectF circle(x, top.top() + (top.height() - size) / 2, size, size);
        const qreal outline = theme::board::avatarOutline;
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(colors.background);
        painter.drawEllipse(circle.adjusted(-outline, -outline, outline, outline));
        paint::avatar(painter, circle, person);
        x += theme::board::avatarStep;
    }
    paint::Row title(&painter, {top.left(), top.top(), peopleLeft - top.left(), top.height()},
                     theme::board::tagGap);
    title.text(hasSprint ? m_board.sprint : m_board.name, theme::text::title, colors.text);
    if (hasSprint)
        title.tag(tr("Active sprint"), theme::text::tag, colors.select, colors.accent);

    paint::Row summary(
        &painter,
        {place.left(), top.bottom() + theme::board::summaryTop, place.width(), summaryHeight},
        theme::gap);
    const auto done =
        std::ranges::count(m_board.tickets, StatusGroup::Done, &TicketSummary::statusGroup);
    const qsizetype all = m_board.tickets.size();
    if (all > 0) {
        summary.rightText(tr("%1 completed").arg(done), theme::text::meta, colors.muted);
        const QRectF bar =
            summary.takeRight(theme::board::progressWidth, theme::board::progressHeight);
        paint::progress(painter, bar, qreal(done) / qreal(all));
    }
    if (hasSprint && m_board.start.isValid() && m_board.end.isValid()) {
        const auto day = [](const QDate& date) {
            const QLocale locale;
            const bool isDayFirst = locale.dateFormat(QLocale::ShortFormat).startsWith(u'd');
            return locale.toString(date, isDayFirst ? u"d MMM"_s : u"MMM d"_s);
        };
        summary.icon(u"calendar-days"_s, theme::icon, colors.muted);
        summary.text(day(m_board.start) + u" \u2013 "_s + day(m_board.end), theme::text::meta,
                     colors.muted);
        summary.text(u"\u00b7"_s, theme::text::meta, colors.muted);
    }
    summary.text((all == 1 ? tr("1 issue") : tr("%1 issues").arg(all)) +
                     (m_board.hasMore ? u"+"_s : QString()),
                 theme::text::meta, colors.muted);
}

void BoardView::arrange()
{
    if (m_scroll->isHidden())
        return;
    const qreal padding = theme::board::padding;
    const qreal room = m_scroll->width() - 2 * padding;
    const qsizetype count = std::max<qsizetype>(1, m_lanes.size());
    const qsizetype side = std::min<qsizetype>(count, theme::board::columns);
    const qreal gap = theme::board::laneGap;
    // More than four columns keep the width of four and scroll sideways.
    const qreal wide = std::max(theme::board::smallestLane, (room - (side - 1) * gap) / side);
    const qreal all = count * wide + (count - 1) * gap;
    m_header->place({padding, padding, std::max(room, qreal(0)), headerHeight});
    qreal high = theme::board::laneHeight;
    for (Lane* lane : std::as_const(m_lanes))
        high = std::max(high, lane->arrangeCards(wide));
    qreal x = padding;
    const qreal top = padding + headerHeight;
    for (Lane* lane : std::as_const(m_lanes)) {
        lane->place({x, top, wide, high});
        x += wide + gap;
    }
    m_page->resize(qCeil(std::max(room, all) + 2 * padding),
                   std::max(m_scroll->height(), qCeil(top + high + padding)));
    m_header->update();
}

void BoardView::resizeEvent(QResizeEvent*)
{
    m_state->setGeometry(rect());
    m_scroll->setGeometry(rect());
    arrange();
}

#include "board_view.moc"
