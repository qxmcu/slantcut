#pragma once

#include "core/ticket.h"

#include <QAbstractListModel>
#include <QSortFilterProxyModel>
#include <optional>

class TicketListModel : public QAbstractListModel
{
    Q_OBJECT

public:
    enum Role {
        KeyRole = Qt::UserRole + 1,
        StatusRole,
        StatusGroupRole,
        InitialsRole,
        AgeRole,
        CreatedRole,
        UpdatedRole,
        NumberRole,
    };

    using QAbstractListModel::QAbstractListModel;

    void setTickets(const QList<TicketSummary>& tickets);

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;

    // "4m", "3h", "Mon" or "9 Jan".
    static QString shortAge(const QDateTime& time, const QDateTime& now);
    static QString initials(const QString& name);

private:
    QList<TicketSummary> m_tickets;
};

// Narrows and orders the tickets already loaded.
class TicketListFilter : public QSortFilterProxyModel
{
    Q_OBJECT

public:
    explicit TicketListFilter(QObject* parent = nullptr);

    void setWords(const QString& words);
    void setGroup(std::optional<StatusGroup> group);
    bool isNarrowed() const
    {
        return !m_words.isEmpty() || m_group;
    }

protected:
    bool filterAcceptsRow(int row, const QModelIndex& parent) const override;

private:
    QStringList m_words;
    std::optional<StatusGroup> m_group;
};
