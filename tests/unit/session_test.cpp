#include "api/jira_client.h"
#include "api/session.h"
#include "fake_atlassian.h"
#include "memory_store.h"

#include <QDir>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;
using namespace std::chrono_literals;
using Kind = JiraError::Kind;

namespace
{
QStringList logged;

void keepLog(QtMsgType, const QMessageLogContext&, const QString& message)
{
    logged.append(message);
    fprintf(stderr, "%s\n", qPrintable(message));
}

const Account account{u"fake-person"_s, u"Mara Roth"_s, u"example-one-id"_s,
                      QUrl(u"https://example-one.atlassian.net"_s)};
} // namespace

// One copy of the app, with its connection to Jira.
struct App {
    std::unique_ptr<Session> session;
    std::unique_ptr<JiraClient> jira;
    int ended = 0;
    int notKept = 0;
    QList<Account> signedIn;
};

class SessionTest : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();
    void goesOnAfterARestart();
    void renewsAnOldSignInOnStart();
    void renewsAfterJiraRefuses();
    void doesNotTrustTheClock_data();
    void doesNotTrustTheClock();
    void renewsOnceForManyRequests();
    void twoCopiesRenewOnce();
    void savesBeforeUse();
    void goesOnWhenSavingFails();
    void temporaryProblemsNeverSignOut_data();
    void temporaryProblemsNeverSignOut();
    void waitsWhenTheServerIsBusy();
    void usesTheOldTokenAgainAfterALostAnswer();
    void endsWhenAccessIsRevoked();
    void aLockedStoreIsNotASignOut();
    void endsWhenNothingIsSaved();
    void followsAnotherCopyThatSignedOut();
    void followsAnotherCopyWithAnotherAccount();
    void aSecondRefusalIsNotASignOut();
    void signsOut();
    void signsOutWhileRenewing();
    void saysWhenSignOutLeftSomething();
    void savesWhileClosing();

private:
    void saveTokens(int secondsLeft, const Account& owner = account);
    std::unique_ptr<App> open();
    PersonReply ask(App& app);
    QByteArray savedRefresh() const;

    std::unique_ptr<QTemporaryDir> m_folder;
    std::unique_ptr<FakeAtlassian> m_atlassian;
    std::shared_ptr<MemoryStore::Memory> m_memory;
};

void SessionTest::init()
{
    logged.clear();
    qInstallMessageHandler(keepLog);
    m_folder = std::make_unique<QTemporaryDir>();
    m_atlassian = std::make_unique<FakeAtlassian>();
    QVERIFY(m_atlassian->listen(QHostAddress::LocalHost));
    m_atlassian->setTickets({});
    m_memory = std::make_shared<MemoryStore::Memory>();
    saveTokens(3600);
}

void SessionTest::cleanup()
{
    m_atlassian.reset();
    qInstallMessageHandler(nullptr);
    for (const QString& line : std::as_const(logged))
        QVERIFY2(!line.contains(u"fake-"_s), qPrintable(line));
}

void SessionTest::saveTokens(int secondsLeft, const Account& owner)
{
    m_memory->secret =
        QJsonDocument(
            QJsonObject{
                {u"access"_s, QString::fromLatin1(m_atlassian->access())},
                {u"refresh"_s, QString::fromLatin1(m_atlassian->refreshToken())},
                {u"lifetime"_s, 3600},
                {u"expires"_s,
                 QDateTime::currentDateTimeUtc().addSecs(secondsLeft).toString(Qt::ISODate)},
                {u"personId"_s, owner.personId},
                {u"personName"_s, owner.personName},
                {u"siteId"_s, owner.siteId},
                {u"site"_s, owner.site.toString()}})
            .toJson();
}

QByteArray SessionTest::savedRefresh() const
{
    return QJsonDocument::fromJson(m_memory->now().value_or(QByteArray()))["refresh"_L1]
        .toString()
        .toLatin1();
}

std::unique_ptr<App> SessionTest::open()
{
    auto app = std::make_unique<App>();
    app->session = std::make_unique<Session>(Session::Setup{
        .signIn = {.server = m_atlassian->address(), .api = m_atlassian->address(), .pause = 10ms},
        .openStore = [memory = m_memory] { return std::make_unique<MemoryStore>(memory); },
        .folder = m_folder->path(),
        .savedFiles = {m_folder->filePath(u"tickets.sqlite"_s),
                       m_folder->filePath(u"tickets.sqlite-wal"_s)},
        .serverTimeout = 2s,
    });
    Session* session = app->session.get();
    connect(session, &Session::ended, session, [app = app.get()] { ++app->ended; });
    connect(session, &Session::notKept, session, [app = app.get()] { ++app->notKept; });
    connect(session, &Session::signedIn, session,
            [app = app.get()](const Account& found) { app->signedIn.append(found); });
    session->restore(account);
    app->jira = std::make_unique<JiraClient>(
        session->api(account),
        [session](const QByteArray& refused, QObject* receiver, const JiraClient::Permit& done) {
            session->authorize(refused, receiver, [done](const Session::Permit& permit) {
                done(permit.error, permit.authorization);
            });
        });
    return app;
}

PersonReply SessionTest::ask(App& app)
{
    std::optional<PersonReply> answer;
    app.jira->fetchPerson(this, [&](const PersonReply& reply) { answer = reply; });
    if (!QTest::qWaitFor([&] { return answer.has_value(); }, 10000))
        qWarning("No answer arrived");
    return answer.value_or(PersonReply());
}

void SessionTest::goesOnAfterARestart()
{
    for (int start = 0; start < 2; ++start) {
        const auto app = open();
        QCOMPARE(ask(*app).name, u"Mara Roth"_s);
    }
    QCOMPARE(m_atlassian->count("/refresh"), 0);
}

void SessionTest::renewsAnOldSignInOnStart()
{
    saveTokens(-7200);
    m_atlassian->expire();
    auto app = open();
    QCOMPARE(ask(*app).name, u"Mara Roth"_s);
    QCOMPARE(m_atlassian->count("/refresh"), 1);
    // It was renewed before Jira had to refuse anything.
    QCOMPARE(m_atlassian->count("/ex/jira/example-one-id/rest/api/3/myself"), 1);
    QCOMPARE(savedRefresh(), m_atlassian->refreshToken());
    app.reset();
    app = open();
    QCOMPARE(ask(*app).name, u"Mara Roth"_s);
    QCOMPARE(m_atlassian->count("/refresh"), 1);
}

void SessionTest::renewsAfterJiraRefuses()
{
    const auto app = open();
    QCOMPARE(ask(*app).name, u"Mara Roth"_s);
    for (int i = 1; i <= 3; ++i) {
        m_atlassian->expire();
        QCOMPARE(ask(*app).name, u"Mara Roth"_s);
        QCOMPARE(m_atlassian->count("/refresh"), i);
    }
    QCOMPARE(app->ended, 0);
}

void SessionTest::doesNotTrustTheClock_data()
{
    QTest::addColumn<int>("secondsLeft");
    // The clock was years off when the tokens were saved, or is now.
    QTest::newRow("behind") << 400'000'000;
    QTest::newRow("ahead") << -400'000'000;
}

void SessionTest::doesNotTrustTheClock()
{
    QFETCH(int, secondsLeft);
    saveTokens(secondsLeft);
    m_atlassian->expire();
    const auto app = open();
    QCOMPARE(ask(*app).name, u"Mara Roth"_s);
    QCOMPARE(m_atlassian->count("/refresh"), 1);
    QCOMPARE(ask(*app).name, u"Mara Roth"_s);
    QCOMPARE(m_atlassian->count("/refresh"), 1);
}

void SessionTest::renewsOnceForManyRequests()
{
    const auto app = open();
    ask(*app);
    m_atlassian->expire();
    m_atlassian->setRefreshTime(100ms);
    int right = 0;
    for (int i = 0; i < 20; ++i)
        app->jira->fetchPerson(
            this, [&](const PersonReply& reply) { right += reply.name == u"Mara Roth"; });
    QTRY_COMPARE(right, 20);
    QCOMPARE(m_atlassian->count("/refresh"), 1);
}

void SessionTest::twoCopiesRenewOnce()
{
    const auto one = open();
    const auto two = open();
    ask(*one);
    ask(*two);
    for (int round = 1; round <= 3; ++round) {
        m_atlassian->expire();
        m_atlassian->setRefreshTime(100ms);
        int right = 0;
        for (App* app : {one.get(), two.get()})
            app->jira->fetchPerson(
                this, [&](const PersonReply& reply) { right += reply.name == u"Mara Roth"; });
        QTRY_COMPARE_WITH_TIMEOUT(right, 2, 10000);
        QCOMPARE(m_atlassian->count("/refresh"), round);
    }
    QCOMPARE(savedRefresh(), m_atlassian->refreshToken());
    QCOMPARE(one->ended + two->ended, 0);
}

void SessionTest::savesBeforeUse()
{
    const auto app = open();
    m_atlassian->expire();
    QStringList unsaved;
    connect(m_atlassian.get(), &FakeAtlassian::jiraAsked, this, [&](const QByteArray& header) {
        // Whatever Jira gets to see is in the store already.
        if (!m_memory->now()->contains(header.sliced(QByteArrayView("Bearer ").size())))
            unsaved.append(QString::fromLatin1(header));
    });
    QCOMPARE(ask(*app).name, u"Mara Roth"_s);
    QCOMPARE(m_atlassian->count("/refresh"), 1);
    QCOMPARE(unsaved, QStringList());
}

void SessionTest::goesOnWhenSavingFails()
{
    const auto app = open();
    ask(*app);
    m_memory->saveProblem = TokenStore::Status::Refused;
    for (int i = 1; i <= 3; ++i) {
        m_atlassian->expire();
        // Not the older tokens that are still in the store.
        QCOMPARE(ask(*app).name, u"Mara Roth"_s);
        QCOMPARE(m_atlassian->count("/refresh"), i);
    }
    QTRY_VERIFY(app->notKept > 0);
    QCOMPARE(app->ended, 0);
    m_memory->saveProblem.reset();
    m_atlassian->expire();
    ask(*app);
    QCOMPARE(savedRefresh(), m_atlassian->refreshToken());
}

void SessionTest::temporaryProblemsNeverSignOut_data()
{
    QTest::addColumn<int>("status");
    QTest::addColumn<QByteArray>("body");
    QTest::addColumn<Kind>("kind");
    QTest::newRow("no internet") << 0 << QByteArray() << Kind::Offline;
    QTest::newRow("Atlassian down")
        << 502 << QByteArray(R"({"error":"atlassian_unavailable"})") << Kind::SignInDown;
    QTest::newRow("no secret") << 503 << QByteArray(R"({"error":"server_not_ready"})")
                               << Kind::SignInDown;
    QTest::newRow("daily limit") << 429 << QByteArray("<html>error code: 1027</html>")
                                 << Kind::SignInDown;
    // A hotel or company network can answer in place of the server.
    QTest::newRow("a proxy") << 401 << QByteArray("<html>Log in to the network</html>")
                             << Kind::SignInDown;
    QTest::newRow("removed server") << 404 << QByteArray("{}") << Kind::SignInDown;
    QTest::newRow("a page") << 200 << QByteArray("<html>") << Kind::SignInDown;
}

void SessionTest::temporaryProblemsNeverSignOut()
{
    QFETCH(int, status);
    QFETCH(QByteArray, body);
    QFETCH(Kind, kind);
    const auto app = open();
    ask(*app);
    m_atlassian->expire();
    const quint16 port = m_atlassian->serverPort();
    const auto before = m_memory->now();
    if (status) {
        m_atlassian->fail("/refresh", {.status = status, .body = body}, 100);
    } else {
        // Closes the open connections as well.
        m_atlassian->close();
        for (QTcpSocket* socket : m_atlassian->findChildren<QTcpSocket*>())
            socket->abort();
    }
    for (int i = 0; i < 5; ++i)
        QCOMPARE(ask(*app).error.kind, kind);
    QCOMPARE(app->ended, 0);
    QCOMPARE(m_memory->now(), before);

    if (!status)
        QVERIFY(m_atlassian->listen(QHostAddress::LocalHost, port));
    m_atlassian->work();
    QTRY_COMPARE(ask(*app).name, u"Mara Roth"_s);
    QCOMPARE(app->ended, 0);
}

void SessionTest::waitsWhenTheServerIsBusy()
{
    const auto app = open();
    ask(*app);
    m_atlassian->expire();
    m_atlassian->fail("/refresh", {.status = 429, .body = R"({"error":"too_many_requests"})"}, 8);
    const PersonReply reply = ask(*app);
    QCOMPARE(reply.error.kind, Kind::None);
    QCOMPARE(reply.name, u"Mara Roth"_s);
    QCOMPARE(m_atlassian->count("/refresh"), 9);
    QCOMPARE(app->ended, 0);
}

void SessionTest::usesTheOldTokenAgainAfterALostAnswer()
{
    const auto app = open();
    ask(*app);
    m_atlassian->expire();
    m_atlassian->fail("/refresh", {.loseAnswer = true});
    QCOMPARE(ask(*app).name, u"Mara Roth"_s);
    QCOMPARE(m_atlassian->count("/refresh"), 2);
    QCOMPARE(savedRefresh(), m_atlassian->refreshToken());
}

void SessionTest::endsWhenAccessIsRevoked()
{
    const auto app = open();
    ask(*app);
    m_atlassian->revoke();
    QCOMPARE(ask(*app).error.kind, Kind::SignedOut);
    QTRY_COMPARE(app->ended, 1);
    QVERIFY(!m_memory->now());
    QCOMPARE(ask(*app).error.kind, Kind::SignedOut);
    QCOMPARE(app->ended, 1);
}

void SessionTest::aLockedStoreIsNotASignOut()
{
    m_memory->readProblem = TokenStore::Status::Refused;
    const auto app = open();
    QCOMPARE(ask(*app).error.kind, Kind::SignInLocked);
    m_memory->readProblem.reset();
    QCOMPARE(ask(*app).name, u"Mara Roth"_s);
    // Locked again later, the tokens in memory are enough.
    m_memory->readProblem = TokenStore::Status::Refused;
    m_atlassian->expire();
    QCOMPARE(ask(*app).name, u"Mara Roth"_s);
    QCOMPARE(app->ended, 0);
}

void SessionTest::endsWhenNothingIsSaved()
{
    m_memory->secret.reset();
    const auto app = open();
    QCOMPARE(ask(*app).error.kind, Kind::SignedOut);
    QTRY_COMPARE(app->ended, 1);
}

void SessionTest::followsAnotherCopyThatSignedOut()
{
    const auto one = open();
    const auto two = open();
    ask(*one);
    ask(*two);
    QSignalSpy out(one->session.get(), &Session::signedOut);
    one->session->signOut();
    QTRY_COMPARE(out.size(), 1);
    m_atlassian->expire();
    QCOMPARE(ask(*two).error.kind, Kind::SignedOut);
    QTRY_COMPARE(two->ended, 1);
    // It must not save the sign-in again.
    QVERIFY(!m_memory->now());
    QCOMPARE(m_atlassian->count("/refresh"), 0);
}

void SessionTest::followsAnotherCopyWithAnotherAccount()
{
    const auto app = open();
    ask(*app);
    Account other = account;
    other.personId = u"someone-else"_s;
    saveTokens(3600, other);
    m_atlassian->expire();
    QCOMPARE(ask(*app).error.kind, Kind::SignedOut);
    QTRY_COMPARE(app->signedIn.size(), 1);
    QCOMPARE(app->signedIn.first().personId, u"someone-else"_s);
    QCOMPARE(app->ended, 0);
}

void SessionTest::aSecondRefusalIsNotASignOut()
{
    const auto app = open();
    ask(*app);
    // Jira refuses a request that a scope is missing for, whatever the token is.
    m_atlassian->fail("/ex/jira/example-one-id/rest/api/3/myself",
                      {.status = 401, .body = R"({"message":"scope does not match"})"}, 2);
    QCOMPARE(ask(*app).error.kind, Kind::NotAllowed);
    QCOMPARE(m_atlassian->count("/refresh"), 1);
    QCOMPARE(app->ended, 0);
    QCOMPARE(ask(*app).name, u"Mara Roth"_s);
}

void SessionTest::signsOut()
{
    for (const QString& name : {u"tickets.sqlite"_s, u"tickets.sqlite-wal"_s}) {
        QFile file(m_folder->filePath(name));
        QVERIFY(file.open(QIODevice::WriteOnly));
    }
    const auto app = open();
    ask(*app);
    QSignalSpy out(app->session.get(), &Session::signedOut);
    app->session->signOut();
    QTRY_COMPARE(out.size(), 1);
    QCOMPARE(out.first().first().toBool(), true);
    QVERIFY(!m_memory->now());
    QCOMPARE(QDir(m_folder->path()).entryList(QDir::Files), QStringList());
    QCOMPARE(ask(*app).error.kind, Kind::SignedOut);
}

void SessionTest::signsOutWhileRenewing()
{
    const auto app = open();
    ask(*app);
    m_atlassian->expire();
    m_atlassian->setRefreshTime(300ms);
    bool isAnswered = false;
    app->jira->fetchPerson(this, [&](const PersonReply&) { isAnswered = true; });
    QTRY_COMPARE(m_atlassian->count("/refresh"), 1);
    QSignalSpy out(app->session.get(), &Session::signedOut);
    app->session->signOut();
    QTRY_COMPARE(out.size(), 1);
    QTRY_VERIFY(isAnswered);
    QTest::qWait(500);
    // The answer came after the sign-out and must not bring the sign-in back.
    QVERIFY(!m_memory->now());
}

void SessionTest::saysWhenSignOutLeftSomething()
{
    m_memory->removeProblem = TokenStore::Status::Refused;
    const auto app = open();
    QSignalSpy out(app->session.get(), &Session::signedOut);
    app->session->signOut();
    QTRY_COMPARE(out.size(), 1);
    QCOMPARE(out.first().first().toBool(), false);
    m_memory->removeProblem.reset();
    app->session->signOut();
    QTRY_COMPARE(out.size(), 2);
    QCOMPARE(out.last().first().toBool(), true);
}

void SessionTest::savesWhileClosing()
{
    // The server runs on this thread, so it gets one of its own while the app closes.
    auto app = open();
    ask(*app);
    m_atlassian->expire();
    m_atlassian->setRefreshTime(300ms);
    app->jira->fetchPerson(this, [](const PersonReply&) {});
    QTRY_COMPARE(m_atlassian->count("/refresh"), 1);
    QThread* closing =
        QThread::create([session = std::shared_ptr<Session>(std::move(app->session))]() mutable {
            session.reset();
        });
    closing->start();
    QTRY_VERIFY(closing->isFinished());
    delete closing;
    QCOMPARE(savedRefresh(), m_atlassian->refreshToken());
}

QTEST_GUILESS_MAIN(SessionTest)
#include "session_test.moc"
