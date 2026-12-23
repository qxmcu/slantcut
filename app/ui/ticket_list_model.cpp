#include "ui/ticket_list_model.h"

#include <QLocale>
#include <algorithm>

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
    case TicketRole:
        return QVariant::fromValue(ticket);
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

// Asking the system for the name of a day takes longer than drawing the rest of a row.
static QString dayName(QDate day, const QString& format)
{
    static QLocale language;
    static QHash<std::pair<QDate, QString>, QString> known;
    if (const QLocale now; now != language || known.size() > 2000) {
        language = now;
        known.clear();
    }
    QString& name = known[{day, format}];
    if (name.isEmpty())
        name = language.toString(day, format);
    return name;
}

const TicketSummary& TicketListModel::ticket(const QModelIndex& index)
{
    const auto* filter = qobject_cast<const TicketListFilter*>(index.model());
    const QModelIndex row = filter ? filter->mapToSource(index) : index;
    return static_cast<const TicketListModel*>(row.model())->m_tickets[row.row()];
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
    if (day.daysTo(today) < 7)
        return dayName(day, u"ddd"_s);
    return dayName(day, day.year() == today.year() ? u"d MMM"_s : u"d MMM yyyy"_s);
}

TicketListFilter::TicketListFilter(QObject* parent) : QSortFilterProxyModel(parent)
{
    setSortRole(TicketListModel::UpdatedRole);
}

void TicketListFilter::setStatus(const QString& name)
{
    beginFilterChange();
    m_status = name;
    endFilterChange(Direction::Rows);
}

bool TicketListFilter::filterAcceptsRow(int row, const QModelIndex& parent) const
{
    return !parent.isValid() && (m_status.isEmpty() || ticket(row).status == m_status);
}

const TicketSummary& TicketListFilter::ticket(int row) const
{
    return static_cast<const TicketListModel*>(sourceModel())->tickets()[row];
}

// Read from the tickets themselves. Asking the model for every value takes much longer.
bool TicketListFilter::lessThan(const QModelIndex& left, const QModelIndex& right) const
{
    const TicketSummary& a = ticket(left.row());
    const TicketSummary& b = ticket(right.row());
    switch (sortRole()) {
    case TicketListModel::UpdatedRole:
        return a.updated < b.updated;
    case TicketListModel::CreatedRole:
        return a.created < b.created;
    default:
        return QSortFilterProxyModel::lessThan(left, right);
    }
}

QModelIndex TicketListFilter::find(const QString& key) const
{
    const QList<TicketSummary>& tickets =
        static_cast<const TicketListModel*>(sourceModel())->tickets();
    const auto found = std::ranges::find(tickets, key, &TicketSummary::key);
    if (key.isEmpty() || found == tickets.end())
        return {};
    return mapFromSource(sourceModel()->index(int(found - tickets.begin()), 0));
}
