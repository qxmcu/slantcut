#include "ui/ticket_list_model.h"

#include <QLocale>

using namespace Qt::StringLiterals;

void TicketListModel::setTickets(const QList<TicketSummary>& tickets)
{
    beginResetModel();
    m_tickets = tickets;
    endResetModel();
}

int TicketListModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : int(m_tickets.size());
}

QVariant TicketListModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid())
        return {};
    const TicketSummary& ticket = m_tickets[index.row()];
    switch (role) {
    case Qt::DisplayRole:
        return ticket.title;
    case KeyRole:
        return ticket.key;
    case StatusRole:
        return ticket.status;
    case StatusGroupRole:
        return int(ticket.statusGroup);
    case InitialsRole:
        return initials(ticket.assignee);
    case AgeRole:
        return shortAge(ticket.updated, QDateTime::currentDateTime());
    case CreatedRole:
        return ticket.created;
    case UpdatedRole:
        return ticket.updated;
    case NumberRole:
        return ticket.key.section(u'-', -1).toInt();
    case Qt::AccessibleTextRole:
        return tr("%1, %2, %3, %4, updated %5")
            .arg(ticket.title, ticket.key, ticket.status,
                 ticket.assignee.isEmpty() ? tr("Unassigned") : ticket.assignee,
                 QLocale().toString(ticket.updated.toLocalTime(), QLocale::ShortFormat));
    default:
        return {};
    }
}

QString TicketListModel::shortAge(const QDateTime& time, const QDateTime& now)
{
    if (!time.isValid())
        return {};
    const qint64 minutes = std::max<qint64>(0, time.secsTo(now) / 60);
    if (minutes < 1)
        return tr("now");
    if (minutes < 60)
        return tr("%1m").arg(minutes);
    if (minutes < 24 * 60)
        return tr("%1h").arg(minutes / 60);
    const QDate day = time.toLocalTime().date();
    const QDate today = now.toLocalTime().date();
    const QLocale locale;
    if (day.daysTo(today) < 7)
        return locale.toString(day, u"ddd"_s);
    return locale.toString(day, day.year() == today.year() ? u"d MMM"_s : u"d MMM yyyy"_s);
}

QString TicketListModel::initials(const QString& name)
{
    const QStringList parts = name.split(u' ', Qt::SkipEmptyParts);
    if (parts.isEmpty())
        return {};
    const QString first = parts.first().first(1);
    return (parts.size() == 1 ? first : first + parts.last().first(1)).toUpper();
}

TicketListFilter::TicketListFilter(QObject* parent) : QSortFilterProxyModel(parent)
{
    setSortRole(TicketListModel::UpdatedRole);
}

void TicketListFilter::setWords(const QString& words)
{
    beginFilterChange();
    m_words = words.split(u' ', Qt::SkipEmptyParts);
    endFilterChange(Direction::Rows);
}

void TicketListFilter::setGroup(std::optional<StatusGroup> group)
{
    beginFilterChange();
    m_group = group;
    endFilterChange(Direction::Rows);
}

bool TicketListFilter::filterAcceptsRow(int row, const QModelIndex& parent) const
{
    const QModelIndex index = sourceModel()->index(row, 0, parent);
    if (m_group && index.data(TicketListModel::StatusGroupRole).toInt() != int(*m_group))
        return false;
    const QString title = index.data().toString();
    const QString key = index.data(TicketListModel::KeyRole).toString();
    return std::ranges::all_of(m_words, [&](const QString& word) {
        return title.contains(word, Qt::CaseInsensitive) || key.contains(word, Qt::CaseInsensitive);
    });
}
