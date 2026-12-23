#include "core/ticket_store.h"

#include <QJsonDocument>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

using namespace Qt::StringLiterals;

namespace
{
// Raised whenever the tables change.
constexpr int version = 1;

QString accountId(const QJsonValue& person)
{
    return person.toObject()["accountId"_L1].toString();
}

QByteArray compact(const QJsonObject& json)
{
    return QJsonDocument(json).toJson(QJsonDocument::Compact);
}

QJsonObject object(const QByteArray& json)
{
    return QJsonDocument::fromJson(json).object();
}
} // namespace

TicketStore::TicketStore(const QString& path)
    : m_connection(QUuid::createUuid().toString()),
      m_database(QSqlDatabase::addDatabase(u"QSQLITE"_s, m_connection))
{
    m_database.setDatabaseName(path);
    if (!m_database.open()) {
        qWarning("The saved tickets could not be opened: %s",
                 qPrintable(m_database.lastError().text()));
        return;
    }
    // Readers do not wait for a sync, and a crash cannot leave half of a change behind.
    run(u"PRAGMA journal_mode = WAL"_s);
    run(u"PRAGMA synchronous = NORMAL"_s);

    QSqlQuery now(m_database);
    now.exec(u"PRAGMA user_version"_s);
    const int found = now.next() ? now.value(0).toInt() : -1;
    now.finish();
    if (found == version) {
        m_isOpen = true;
        return;
    }
    if (found != 0) {
        qWarning("The saved tickets were made by another version of the app");
        return;
    }
    // Lists read only the first table, so the long texts of the second do not slow them down.
    m_isOpen = m_database.transaction() &&
               run(u"CREATE TABLE facts (name TEXT PRIMARY KEY, value TEXT) WITHOUT ROWID"_s) &&
               run(u"CREATE TABLE tickets (key TEXT PRIMARY KEY, title TEXT, words TEXT, "
                   "space_key TEXT, space TEXT, team_managed INTEGER, status TEXT, status_id TEXT, "
                   "status_group INTEGER, assignee TEXT, assignee_id TEXT, reporter_id TEXT, "
                   "type TEXT, priority TEXT, tag TEXT, created INTEGER, updated INTEGER)"_s) &&
               run(u"CREATE INDEX tickets_updated ON tickets (updated DESC)"_s) &&
               run(u"CREATE TABLE issues (key TEXT PRIMARY KEY, json BLOB)"_s) &&
               run(u"PRAGMA user_version = %1"_s.arg(version)) && m_database.commit();
    if (!m_isOpen)
        m_database.rollback();
}

TicketStore::~TicketStore()
{
    m_database.close();
    m_database = {};
    QSqlDatabase::removeDatabase(m_connection);
}

bool TicketStore::run(const QString& statement)
{
    QSqlQuery query(m_database);
    if (query.exec(statement))
        return true;
    qWarning("The saved tickets could not be changed: %s", qPrintable(query.lastError().text()));
    return false;
}

QString TicketStore::fact(const QString& name)
{
    QSqlQuery query(m_database);
    query.prepare(u"SELECT value FROM facts WHERE name = ?"_s);
    query.addBindValue(name);
    return query.exec() && query.next() ? query.value(0).toString() : QString();
}

bool TicketStore::saveFact(const QString& name, const QString& value)
{
    QSqlQuery query(m_database);
    query.prepare(u"INSERT OR REPLACE INTO facts VALUES (?, ?)"_s);
    query.addBindValue(name);
    query.addBindValue(value);
    return query.exec();
}

QString TicketStore::shared(const QString& name)
{
    const auto known = m_shared.constFind(name);
    return known == m_shared.cend() ? *m_shared.insert(name, name) : *known;
}

bool TicketStore::savePerson(const QJsonObject& person)
{
    return saveFact(u"person"_s, person["accountId"_L1].toString()) &&
           saveFact(u"personName"_s, person["displayName"_L1].toString());
}

QString TicketStore::personName()
{
    return fact(u"personName"_s);
}

bool TicketStore::save(const QList<QJsonObject>& issues)
{
    if (!m_database.transaction())
        return false;
    QSqlQuery ticket(m_database);
    ticket.prepare(u"INSERT OR REPLACE INTO tickets VALUES "
                   "(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"_s);
    QSqlQuery whole(m_database);
    whole.prepare(u"INSERT OR REPLACE INTO issues VALUES (?, ?)"_s);
    for (const QJsonObject& issue : issues) {
        const TicketSummary summary = jira::readSummary(issue);
        const QJsonObject fields = issue["fields"_L1].toObject();
        const QJsonObject space = fields["project"_L1].toObject();
        const QVariantList values{
            summary.key,
            summary.title,
            // SQLite ignores case only for English letters, so the search has its own copy.
            QString(summary.key + u' ' + summary.title).toCaseFolded(),
            space["key"_L1].toString(),
            summary.space,
            space["style"_L1].toString() == u"next-gen",
            summary.status,
            summary.statusId,
            int(summary.statusGroup),
            summary.assignee,
            accountId(fields["assignee"_L1]),
            accountId(fields["reporter"_L1]),
            summary.type,
            summary.priority,
            summary.tag,
            summary.created.toMSecsSinceEpoch(),
            summary.updated.toMSecsSinceEpoch(),
        };
        for (const QVariant& value : values)
            ticket.addBindValue(value);
        whole.addBindValue(summary.key);
        whole.addBindValue(compact(issue));
        if (!ticket.exec() || !whole.exec()) {
            qWarning("A ticket could not be saved: %s", qPrintable(m_database.lastError().text()));
            m_database.rollback();
            return false;
        }
    }
    return m_database.commit();
}

std::optional<Ticket> TicketStore::ticket(const QString& key)
{
    QSqlQuery query(m_database);
    query.prepare(u"SELECT json FROM issues WHERE key = ?"_s);
    query.addBindValue(key);
    if (!query.exec() || !query.next())
        return {};
    return jira::readTicket(object(query.value(0).toByteArray()));
}

TicketStore::List TicketStore::openAndMine()
{
    return {
        u"(assignee_id = (SELECT value FROM facts WHERE name = 'person') OR "
        "reporter_id = (SELECT value FROM facts WHERE name = 'person')) AND status_group <> ?"_s,
        {int(StatusGroup::Done)}};
}

TicketStore::List TicketStore::assignedToMe()
{
    return {u"assignee_id = (SELECT value FROM facts WHERE name = 'person') AND "
            "status_group <> ?"_s,
            {int(StatusGroup::Done)}};
}

TicketStore::List TicketStore::inSpace(const QString& key)
{
    return {u"space_key = ?"_s, {key}};
}

TicketStore::List TicketStore::withKeys(const QStringList& keys)
{
    // A list of tickets can be longer than the number of values SQLite accepts.
    QStringList quoted;
    for (QString key : keys)
        quoted.append(u'\'' + key.replace(u'\'', u"''"_s) + u'\'');
    return {u"key IN (%1)"_s.arg(quoted.join(u','))};
}

TicketStore::List TicketStore::matching(const QString& words)
{
    List list{u"1"_s};
    for (const QString& word : words.toCaseFolded().split(u' ', Qt::SkipEmptyParts)) {
        list.condition += u" AND instr(words, ?)"_s;
        list.values.append(word);
    }
    return list;
}

QList<TicketSummary> TicketStore::find(const List& list, int limit)
{
    QSqlQuery query(m_database);
    query.setForwardOnly(true);
    query.prepare(u"SELECT key, title, space, status, status_group, assignee, created, updated, "
                  "status_id, type, priority, tag FROM tickets WHERE %1 "
                  "ORDER BY updated DESC LIMIT %2"_s.arg(list.condition)
                      .arg(limit));
    for (const QVariant& value : list.values)
        query.addBindValue(value);
    QList<TicketSummary> found;
    if (!query.exec()) {
        qWarning("The saved tickets could not be read: %s", qPrintable(query.lastError().text()));
        return found;
    }
    const auto text = [&](int column) { return shared(query.value(column).toString()); };
    const auto time = [&](int column) {
        return QDateTime::fromMSecsSinceEpoch(query.value(column).toLongLong());
    };
    while (query.next()) {
        found.append({.key = query.value(0).toString(),
                      .title = query.value(1).toString(),
                      .space = text(2),
                      .status = text(3),
                      .statusGroup = StatusGroup(query.value(4).toInt()),
                      .assignee = text(5),
                      .created = time(6),
                      .updated = time(7),
                      .statusId = text(8),
                      .type = text(9),
                      .priority = text(10),
                      .tag = text(11)});
    }
    return found;
}

QList<Space> TicketStore::spaces()
{
    QSqlQuery query(m_database);
    query.exec(u"SELECT space_key, space, team_managed FROM tickets GROUP BY space_key "
               "ORDER BY max(updated) DESC LIMIT 10"_s);
    QList<Space> found;
    while (query.next())
        found.append(
            {query.value(0).toString(), query.value(1).toString(), query.value(2).toBool()});
    return found;
}
