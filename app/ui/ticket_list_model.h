#pragma once

#include "core/ticket.h"

#include <QAbstractListModel>
#include <QSortFilterProxyModel>

class TicketListModel : public QAbstractListModel
{
    Q_OBJECT

public:
    enum Role { KeyRole = Qt::UserRole + 1, TicketRole, CreatedRole, UpdatedRole, NumberRole };

    using QAbstractListModel::QAbstractListModel;

    void setTickets(const QList<TicketSummary>& tickets);
    const QList<TicketSummary>& tickets() const
    {
        return m_tickets;
    }

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;

    // The ticket of a row of this model or of a filter over it, without making a copy.
    static const TicketSummary& ticket(const QModelIndex& index);
    // "4m", "3h", "Mon" or "9 Jan".
    static QString shortAge(const QDateTime& time, const QDateTime& now);

private:
    QList<TicketSummary> m_tickets;
};

// Narrows and orders the tickets already loaded.
class TicketListFilter : public QSortFilterProxyModel
{
    Q_OBJECT

public:
    explicit TicketListFilter(QObject* parent = nullptr);

    // An invalid index when the ticket is not in the list.
    QModelIndex find(const QString& key) const;
    // An empty name shows every status.
    void setStatus(const QString& name);
    QString status() const
    {
        return m_status;
    }

protected:
    bool filterAcceptsRow(int row, const QModelIndex& parent) const override;
    bool lessThan(const QModelIndex& left, const QModelIndex& right) const override;

private:
    const TicketSummary& ticket(int row) const;

    QString m_status;
};
