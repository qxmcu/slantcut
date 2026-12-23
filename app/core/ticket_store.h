#pragma once

#include "core/ticket.h"

#include <QHash>
#include <QSqlDatabase>
#include <optional>

// The tickets saved on this computer, in one SQLite file. Slow enough to need a thread of its own,
// and only the thread that made a store may use it.
class TicketStore
{
public:
    // Makes the file when there is none. Check isOpen() before anything else.
    explicit TicketStore(const QString& path);
    ~TicketStore();
    Q_DISABLE_COPY_MOVE(TicketStore)

    bool isOpen() const
    {
        return m_isOpen;
    }

    // The signed-in user, as Jira sends it.
    bool savePerson(const QJsonObject& person);
    QString personName();

    // Tickets in the form Jira sends them, with "names", "schema" and "changelog". Either all of
    // them are saved or none.
    bool save(const QList<QJsonObject>& issues);
    std::optional<Ticket> ticket(const QString& key);

    // The newest change first. A limit of -1 means all of them.
    struct List {
        QString condition;
        QVariantList values = {};
    };
    static List openAndMine();
    static List assignedToMe();
    static List inSpace(const QString& key);
    static List withKeys(const QStringList& keys);
    // Tickets whose key or title has all of the words in it.
    static List matching(const QString& words);
    QList<TicketSummary> find(const List& list, int limit = -1);

    // The spaces with the latest activity first.
    QList<Space> spaces();

private:
    bool run(const QString& statement);
    QString fact(const QString& name);
    bool saveFact(const QString& name, const QString& value);
    // Thousands of tickets share a few names. Each is kept in memory once.
    QString shared(const QString& name);

    QString m_connection;
    QSqlDatabase m_database;
    bool m_isOpen = false;
    QHash<QString, QString> m_shared;
};
