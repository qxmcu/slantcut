#include "ui/ticket_list_delegate.h"

#include "core/ticket.h"
#include "ui/theme.h"
#include "ui/ticket_list_model.h"

#include <QPainter>

namespace
{
QColor statusColor(int group)
{
    switch (StatusGroup(group)) {
    case StatusGroup::ToDo:
        return theme::colors().statusGrey;
    case StatusGroup::InProgress:
        return theme::colors().statusBlue;
    case StatusGroup::Done:
        return theme::colors().statusGreen;
    }
    Q_UNREACHABLE_RETURN({});
}
} // namespace

QSize TicketListDelegate::sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const
{
    return {0, theme::listRowHeight};
}

void TicketListDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option,
                               const QModelIndex& index) const
{
    const theme::Colors& colors = theme::colors();
    const bool selected = option.state & QStyle::State_Selected;
    painter->save();

    if (selected)
        painter->fillRect(option.rect, colors.selection);
    else if (option.state & QStyle::State_MouseOver)
        painter->fillRect(option.rect, colors.hover);
    painter->fillRect(QRect(option.rect.left() + theme::space16, option.rect.bottom(),
                            option.rect.width() - theme::space16, 1),
                      colors.line);
    if (selected) {
        QRect bar = option.rect;
        bar.setWidth(theme::selectionBar);
        painter->fillRect(bar, colors.accent);
    }
    if (option.state & QStyle::State_HasFocus && option.state & QStyle::State_KeyboardFocusChange) {
        painter->setPen(colors.accent);
        painter->drawRect(option.rect.adjusted(0, 0, -1, -1));
    }

    const QRect area =
        option.rect.adjusted(theme::space16, theme::space8, -theme::space16, -theme::space8);
    const int half = area.height() / 2;
    QRect top(area.left(), area.top(), area.width(), half);
    QRect bottom(area.left(), area.top() + half, area.width(), half);

    const QFont numbers = theme::numberFont(theme::smallText);
    const QFontMetrics numberWidth(numbers);
    painter->setFont(numbers);
    painter->setPen(colors.secondaryText);
    const QString age = index.data(TicketListModel::AgeRole).toString();
    painter->drawText(top, Qt::AlignRight | Qt::AlignVCenter, age);
    painter->drawText(bottom, Qt::AlignRight | Qt::AlignVCenter,
                      index.data(TicketListModel::InitialsRole).toString());
    const QString key = index.data(TicketListModel::KeyRole).toString();
    painter->drawText(bottom, Qt::AlignLeft | Qt::AlignVCenter, key);

    // Statuses line up unless a key is unusually long.
    const int keyColumn = numberWidth.horizontalAdvance(QStringLiteral("MMMM-0000"));
    bottom.setLeft(bottom.left() +
                   std::max(keyColumn, numberWidth.horizontalAdvance(key) + theme::space12));
    const QFont small = theme::textFont(theme::smallText);
    painter->setFont(small);
    painter->setPen(statusColor(index.data(TicketListModel::StatusGroupRole).toInt()));
    painter->drawText(
        bottom, Qt::AlignLeft | Qt::AlignVCenter,
        QFontMetrics(small).elidedText(index.data(TicketListModel::StatusRole).toString(),
                                       Qt::ElideRight, bottom.width() - theme::space32));

    const QFont title =
        theme::textFont(theme::normalText, selected ? QFont::DemiBold : QFont::Normal);
    painter->setFont(title);
    painter->setPen(colors.text);
    top.setRight(top.right() - numberWidth.horizontalAdvance(age) - theme::space12);
    painter->drawText(
        top, Qt::AlignLeft | Qt::AlignVCenter,
        QFontMetrics(title).elidedText(index.data().toString(), Qt::ElideRight, top.width()));
    painter->restore();
}
