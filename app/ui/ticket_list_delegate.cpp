#include "ui/ticket_list_delegate.h"

#include "ui/painting.h"
#include "ui/ticket_list_model.h"

#include <QApplication>

namespace
{
constexpr qreal rowHeight =
    2 * theme::list::rowPaddingY + theme::list::titleHeight + theme::list::metaTop + theme::avatar;
}

void TicketListDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option,
                               const QModelIndex& index) const
{
    const theme::Colors& colors = theme::colors();
    const auto ticket = index.data(TicketListModel::TicketRole).value<TicketSummary>();
    const QRectF row(option.rect.left(), option.rect.top(), option.rect.width(), rowHeight);
    painter->save();
    if (option.state & QStyle::State_Selected)
        paint::box(*painter, row, theme::cardRadius, colors.select);
    else if (option.state & QStyle::State_MouseOver)
        paint::box(*painter, row, theme::cardRadius, colors.hover);

    const QRectF inside = row.adjusted(theme::list::rowPaddingX, theme::list::rowPaddingY,
                                       -theme::list::rowPaddingX, -theme::list::rowPaddingY);
    paint::Row title(painter,
                     QRectF(inside.left(), inside.top(), inside.width(), theme::list::titleHeight),
                     theme::gap);
    title.rightText(TicketListModel::shortAge(ticket.updated, QDateTime::currentDateTime()),
                    theme::text::time, colors.muted);
    title.text(ticket.title, theme::text::ticketTitle, colors.text);

    paint::Row meta(
        painter,
        QRectF(inside.left(), inside.bottom() - theme::avatar, inside.width(), theme::avatar),
        theme::list::metaGap);
    if (!ticket.assignee.isEmpty())
        meta.rightAvatar(ticket.assignee, theme::avatar);
    const paint::Symbol type = paint::typeSymbol(ticket);
    meta.icon(type.icon, theme::smallIcon, colors.*type.color);
    meta.text(ticket.key, theme::text::meta, colors.muted);
    meta.separator();
    meta.status(ticket.statusGroup);
    meta.text(ticket.status, theme::text::meta, colors.muted);

    // Only for people who move with the keyboard. The selection already shows the row.
    const QWidget* list = option.widget;
    if (option.state & QStyle::State_HasFocus && list && list->property("showsFocus").toBool())
        paint::focusRing(*painter, row, theme::cardRadius);
    painter->restore();
}

QSize TicketListDelegate::sizeHint(const QStyleOptionViewItem& option, const QModelIndex&) const
{
    return {option.rect.width(), qRound(rowHeight + theme::list::rowGap)};
}
