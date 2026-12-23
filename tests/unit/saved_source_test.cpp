#include "api/saved_source.h"
#include "core/ticket_store.h"
#include "saved_tickets.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;

namespace
{
QJsonObject issue(const QString& key, const QString& title, const QString& updated,
                  const QString& assignee = u"me"_s, const QString& group = u"new"_s)
{
    const QJsonObject status{{u"id"_s, u"1"_s},
                             {u"name"_s, u"Open"_s},
                             {u"statusCategory"_s, QJsonObject{{u"key"_s, group}}}};
    const QJsonObject space{{u"key"_s, key.section(u'-', 0, 0)},
                            {u"name"_s, u"Payments"_s},
                            {u"style"_s, u"next-gen"_s}};
    const QJsonObject fields{
        {u"summary"_s, title},
        {u"status"_s, status},
        {u"project"_s, space},
        {u"assignee"_s, QJsonObject{{u"accountId"_s, assignee}, {u"displayName"_s, assignee}}},
        {u"created"_s, u"2026-12-01T10:00:00.000+0000"_s},
        {u"updated"_s, updated},
        {u"labels"_s, QJsonArray{u"refunds"_s}},
        {u"description"_s, QJsonObject{{u"type"_s, u"doc"_s}, {u"note"_s, title}}},
    };
    return {{u"key"_s, key}, {u"fields"_s, fields}};
}

QStringList keys(const QList<TicketSummary>& tickets)
{
    QStringList found;
    for (const TicketSummary& ticket : tickets)
        found.append(ticket.key);
    return found;
}
} // namespace

class SavedSourceTest : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();
    void keepsTicketsAfterARestart();
    void listsTicketsInOrder();
    void searchesTitlesAndKeys();
    void savesAllOrNothing();
    void leavesANewerFileAlone();
    void explainsAFileThatCannotBeRead();
    void answersInTwoParts();
    void needsAConnectionForTheRest();
    void makesTheAskedNumberOfTickets();

private:
    QString path() const
    {
        return SavedSource::fileIn(m_folder->path());
    }
    std::unique_ptr<QTemporaryDir> m_folder;
};

void SavedSourceTest::init()
{
    m_folder = std::make_unique<QTemporaryDir>();
    TicketStore store(path());
    QVERIFY(store.isOpen());
    QVERIFY(store.savePerson({{u"accountId"_s, u"me"_s}, {u"displayName"_s, u"Mara Roth"_s}}));
    QVERIFY(store.save({
        issue(u"PAY-1"_s, u"Fix the refund total"_s, u"2026-12-20T10:00:00.000+0000"_s),
        issue(u"PAY-2"_s, u"\u00dcberweisung pr\u00fcfen"_s, u"2026-12-22T10:00:00.000+0000"_s),
        issue(u"WEB-3"_s, u"Finished work"_s, u"2026-12-23T10:00:00.000+0000"_s, u"me"_s,
              u"done"_s),
        issue(u"WEB-4"_s, u"Total of somebody else"_s, u"2026-12-21T10:00:00.000+0000"_s, u"you"_s),
    }));
}

void SavedSourceTest::cleanup()
{
    m_folder.reset();
}

void SavedSourceTest::keepsTicketsAfterARestart()
{
    TicketStore store(path());
    QVERIFY(store.isOpen());
    QCOMPARE(store.personName(), u"Mara Roth"_s);
    const std::optional<Ticket> ticket = store.ticket(u"PAY-2"_s);
    QVERIFY(ticket);
    // The list and the whole ticket agree, and nothing is lost on the way.
    const TicketSummary listed = store.find(TicketStore::withKeys({u"PAY-2"_s})).value(0);
    QCOMPARE(listed.title, u"\u00dcberweisung pr\u00fcfen"_s);
    QCOMPARE(listed.title, ticket->summary.title);
    QCOMPARE(listed.updated, ticket->summary.updated);
    QCOMPARE(listed.created, ticket->summary.created);
    QCOMPARE(listed.tag, u"refunds"_s);
    QCOMPARE(listed.space, u"Payments"_s);
    QCOMPARE(ticket->description["note"_L1].toString(), listed.title);
    QVERIFY(!store.ticket(u"PAY-99"_s));

    // Saving it again replaces it.
    QVERIFY(store.save({issue(u"PAY-2"_s, u"New"_s, u"2026-12-22T11:00:00.000+0000"_s)}));
    QCOMPARE(store.ticket(u"PAY-2"_s)->summary.title, u"New"_s);
    QCOMPARE(store.find(TicketStore::inSpace(u"PAY"_s)).size(), 2);
}

void SavedSourceTest::listsTicketsInOrder()
{
    TicketStore store(path());
    QCOMPARE(keys(store.find(TicketStore::openAndMine())), QStringList({u"PAY-2"_s, u"PAY-1"_s}));
    QCOMPARE(keys(store.find(TicketStore::assignedToMe())), QStringList({u"PAY-2"_s, u"PAY-1"_s}));
    QCOMPARE(keys(store.find(TicketStore::inSpace(u"WEB"_s))),
             QStringList({u"WEB-3"_s, u"WEB-4"_s}));
    QCOMPARE(keys(store.find(TicketStore::withKeys({u"WEB-4"_s, u"it's"_s}))),
             QStringList({u"WEB-4"_s}));
    QCOMPARE(store.find(TicketStore::openAndMine(), 1).size(), 1);
    QCOMPARE(store.spaces().value(0).key, u"WEB"_s);
    QVERIFY(store.spaces().value(0).isTeamManaged);
}

void SavedSourceTest::searchesTitlesAndKeys()
{
    TicketStore store(path());
    const auto find = [&](const QString& words) {
        return keys(store.find(TicketStore::matching(words)));
    };
    QCOMPARE(find(u"TOTAL"_s), QStringList({u"WEB-4"_s, u"PAY-1"_s}));
    QCOMPARE(find(u"total refund"_s), QStringList({u"PAY-1"_s}));
    QCOMPARE(find(u"\u00dcBERWEIS"_s), QStringList({u"PAY-2"_s}));
    QCOMPARE(find(u"web-3"_s), QStringList({u"WEB-3"_s}));
    QCOMPARE(find(u"100%_' OR 1=1"_s), QStringList());
}

void SavedSourceTest::savesAllOrNothing()
{
    TicketStore store(path());
    {
        // Another program changing the file at the wrong moment.
        QSqlDatabase other = QSqlDatabase::addDatabase(u"QSQLITE"_s, u"other"_s);
        other.setDatabaseName(path());
        QVERIFY(other.open());
        QSqlQuery query(other);
        QVERIFY(query.exec(u"CREATE TRIGGER stop BEFORE INSERT ON issues WHEN NEW.key = 'PAY-6' "
                           "BEGIN SELECT raise(ABORT, 'full'); END"_s));
        other.close();
    }
    QSqlDatabase::removeDatabase(u"other"_s);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"A ticket could not be saved"_s));
    QVERIFY(!store.save({issue(u"PAY-5"_s, u"One"_s, u"2026-12-20T10:00:00.000+0000"_s),
                         issue(u"PAY-6"_s, u"Two"_s, u"2026-12-20T10:00:00.000+0000"_s)}));
    QVERIFY(!store.ticket(u"PAY-5"_s));
    QCOMPARE(store.find(TicketStore::inSpace(u"PAY"_s)).size(), 2);
}

void SavedSourceTest::leavesANewerFileAlone()
{
    {
        QSqlDatabase other = QSqlDatabase::addDatabase(u"QSQLITE"_s, u"other"_s);
        other.setDatabaseName(path());
        QVERIFY(other.open());
        QSqlQuery query(other);
        QVERIFY(query.exec(u"PRAGMA user_version = 99"_s));
        other.close();
    }
    QSqlDatabase::removeDatabase(u"other"_s);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"another version"_s));
    const TicketStore store(path());
    QVERIFY(!store.isOpen());
}

void SavedSourceTest::explainsAFileThatCannotBeRead()
{
    QFile file(path());
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(QByteArray(4096, 'x'));
    file.close();
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u".*"_s));
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u".*"_s));
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u".*"_s));
    SavedSource source(path());
    JiraError error;
    source.fetchTickets({}, this, [&](const TicketListReply& reply) { error = reply.error; });
    QTRY_VERIFY(error);
    QVERIFY(error.message.contains(u"could not be read"));
}

void SavedSourceTest::answersInTwoParts()
{
    QVERIFY(makeSavedTickets(m_folder->path(), 300));
    SavedSource source(path());
    QList<TicketListReply> replies;
    source.fetchTickets({}, this, [&](const TicketListReply& reply) { replies.append(reply); });
    QTRY_COMPARE(replies.size(), 2);
    QVERIFY(replies[0].isPartial);
    QVERIFY(!replies[1].isPartial);
    QCOMPARE(replies[1].tickets.size(), 300);
    QCOMPARE(keys(replies[0].tickets), keys(replies[1].tickets).first(replies[0].tickets.size()));

    // A search shows what fits and says that there is more.
    replies.clear();
    source.fetchTickets({.kind = TicketQuery::Kind::Search, .value = u"team"_s}, this,
                        [&](const TicketListReply& reply) { replies.append(reply); });
    QTRY_COMPARE(replies.size(), 1);
    QCOMPARE(replies[0].tickets.size(), 50);
    QVERIFY(replies[0].hasMore);
}

void SavedSourceTest::needsAConnectionForTheRest()
{
    SavedSource source(path());
    int offline = 0;
    const auto count = [&](const JiraError& error) {
        offline += error.kind == JiraError::Kind::Offline;
    };
    source.fetchTicket(u"PAY-99"_s, this, [&](const TicketReply& reply) { count(reply.error); });
    source.fetchFilters(this, [&](const FiltersReply& reply) { count(reply.error); });
    source.fetchBoard(u"PAY"_s, this, [&](const BoardReply& reply) { count(reply.error); });
    source.fetchTickets({.kind = TicketQuery::Kind::Filter, .value = u"priority = High"_s}, this,
                        [&](const TicketListReply& reply) { count(reply.error); });
    source.saveComment(u"PAY-1"_s, {}, {}, this,
                       [&](const SaveCommentReply& reply) { count(reply.error); });
    QTRY_COMPARE(offline, 5);
}

void SavedSourceTest::makesTheAskedNumberOfTickets()
{
    QTemporaryDir folder;
    QVERIFY(makeSavedTickets(folder.path(), 120));
    TicketStore store(SavedSource::fileIn(folder.path()));
    QCOMPARE(store.find(TicketStore::openAndMine()).size(), 120);
    QCOMPARE_GT(store.spaces().size(), 5);
}

QTEST_GUILESS_MAIN(SavedSourceTest)
#include "saved_source_test.moc"
