#include "api/session.h"
#include "fake_atlassian.h"
#include "free_port.h"
#include "memory_store.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QNetworkAccessManager>
#include <QNetworkInterface>
#include <QNetworkReply>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QUrlQuery>

using namespace Qt::StringLiterals;
using namespace std::chrono_literals;

namespace
{
QStringList logged;

void keepLog(QtMsgType, const QMessageLogContext&, const QString& message)
{
    logged.append(message);
    fprintf(stderr, "%s\n", qPrintable(message));
}
} // namespace

class SignInTest : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();
    void signsIn();
    void asksAtlassianForTheRightThings();
    void listensOnlyOnThisComputerAndOnlyWhileSigningIn();
    void refusesTheWrongState();
    void refusesOtherNamesForThisComputer();
    void refused_data();
    void refused();
    void saysWhenThePortIsBusy();
    void stopsWaitingForAClosedBrowser();
    void canBeCancelledAndStartedAgain();
    void serverProblems_data();
    void serverProblems();
    void waitsWhenTheServerIsBusy();
    void siteProblems_data();
    void siteProblems();
    void asksWhichSite();
    void saysWhenTheSignInIsNotKept_data();
    void saysWhenTheSignInIsNotKept();

private:
    void start();
    QString state() const
    {
        return QUrlQuery(m_page).queryItemValue(u"state"_s);
    }
    // Opens an address like a browser, and returns the text of the last page.
    QString browse(const QString& path, const QByteArray& host = {});
    QString comeBack()
    {
        return browse(u"/callback?code=fake-code&state="_s + state());
    }

    std::unique_ptr<QTemporaryDir> m_folder;
    std::unique_ptr<FakeAtlassian> m_atlassian;
    std::shared_ptr<MemoryStore::Memory> m_memory;
    std::unique_ptr<Session> m_session;
    std::unique_ptr<QSignalSpy> m_done;
    std::unique_ptr<QSignalSpy> m_failed;
    quint16 m_port = 0;
    QUrl m_page;
    int m_browserStatus = 0;
    QUrl m_lastPage;
};

void SignInTest::init()
{
    logged.clear();
    qInstallMessageHandler(keepLog);
    m_folder = std::make_unique<QTemporaryDir>();
    m_atlassian = std::make_unique<FakeAtlassian>();
    QVERIFY(m_atlassian->listen(QHostAddress::LocalHost));
    m_memory = std::make_shared<MemoryStore::Memory>();
    m_port = freePort();
    QVERIFY(m_port != 0);
    m_session = std::make_unique<Session>(Session::Setup{
        .signIn = {.page = QUrl(u"https://auth.example/authorize"_s),
                   .server = m_atlassian->address(),
                   .api = m_atlassian->address(),
                   .port = m_port,
                   .patience = 20s,
                   .pause = 10ms},
        .openStore = [memory = m_memory] { return std::make_unique<MemoryStore>(memory); },
        .folder = m_folder->path(),
        .savedFiles = {},
    });
    m_done = std::make_unique<QSignalSpy>(m_session.get(), &Session::signedIn);
    m_failed = std::make_unique<QSignalSpy>(m_session.get(), &Session::signInFailed);
}

void SignInTest::cleanup()
{
    m_session.reset();
    m_atlassian.reset();
    qInstallMessageHandler(nullptr);
    // The names of the fake tokens, codes and verifiers all start like this.
    for (const QString& line : std::as_const(logged))
        QVERIFY2(!line.contains(u"fake-"_s) && !line.contains(state()), qPrintable(line));
}

void SignInTest::start()
{
    QSignalSpy ready(m_session.get(), &Session::browserNeeded);
    m_session->signIn({"signed in page", "cancelled page", "failed page"});
    QVERIFY(ready.wait());
    m_page = ready.first().first().toUrl();
}

QString SignInTest::browse(const QString& path, const QByteArray& host)
{
    QNetworkAccessManager browser;
    QNetworkRequest request(QUrl(u"http://localhost:%1%2"_s.arg(m_port).arg(path)));
    if (!host.isEmpty())
        request.setRawHeader("Host", host);
    request.setTransferTimeout(5s);
    const std::unique_ptr<QNetworkReply> reply(browser.get(request));
    QSignalSpy finished(reply.get(), &QNetworkReply::finished);
    if (!finished.wait(8000))
        return u"no answer"_s;
    m_browserStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    m_lastPage = reply->url();
    return QString::fromUtf8(reply->readAll());
}

void SignInTest::signsIn()
{
    start();
    QCOMPARE(comeBack(), u"signed in page"_s);
    // The code is not in the address that stays in the browser.
    QCOMPARE(m_lastPage.path(), u"/signed-in"_s);
    QVERIFY(!m_lastPage.hasQuery());
    QTRY_COMPARE(m_done->size(), 1);
    const auto account = m_done->first().at(0).value<Account>();
    QCOMPARE(account.personId, u"fake-person"_s);
    QCOMPARE(account.personName, u"Mara Roth"_s);
    QCOMPARE(account.siteId, u"example-one-id"_s);
    QCOMPARE(account.site, QUrl(u"https://example-one.atlassian.net"_s));
    QCOMPARE(m_done->first().at(1).value<Session::Kept>(), Session::Kept::Yes);
    QVERIFY(m_memory->now()->contains(m_atlassian->refreshToken()));
    QCOMPARE(m_failed->size(), 0);
}

void SignInTest::asksAtlassianForTheRightThings()
{
    start();
    const QUrlQuery query(m_page);
    const auto value = [&](const QString& name) {
        return query.queryItemValue(name, QUrl::FullyDecoded);
    };
    QCOMPARE(m_page.host(), u"auth.example"_s);
    QCOMPARE(value(u"audience"_s), u"api.atlassian.com"_s);
    QCOMPARE(value(u"redirect_uri"_s), u"http://localhost:%1/callback"_s.arg(m_port));
    QCOMPARE(value(u"response_type"_s), u"code"_s);
    QCOMPARE(value(u"prompt"_s), u"consent"_s);
    QCOMPARE(value(u"code_challenge_method"_s), u"S256"_s);
    QCOMPARE(value(u"scope"_s).split(u' '), SignIn::scopes());
    QCOMPARE_GE(value(u"state"_s).size(), 43);

    const QString first = state();
    comeBack();
    QTRY_COMPARE(m_done->size(), 1);
    for (const FakeJira::Request& request : m_atlassian->requests()) {
        if (request.path != "/token")
            continue;
        const QByteArray verifier = request.body["verifier"_L1].toString().toLatin1();
        QCOMPARE(QCryptographicHash::hash(verifier, QCryptographicHash::Sha256)
                     .toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals),
                 value(u"code_challenge"_s).toLatin1());
    }
    start();
    QVERIFY(state() != first);
}

void SignInTest::listensOnlyOnThisComputerAndOnlyWhileSigningIn()
{
    const auto canConnect = [this](const QHostAddress& address) {
        QTcpSocket socket;
        socket.connectToHost(address, m_port);
        if (!socket.waitForConnected(1000))
            return false;
        qInfo("Port %d answered port %d", socket.peerPort(), socket.localPort());
        return true;
    };
    QVERIFY(!canConnect(QHostAddress::LocalHost));
    start();
    QVERIFY(canConnect(QHostAddress::LocalHost));
    // Every other address of this computer is one that other computers could use.
    for (const QHostAddress& address : QNetworkInterface::allAddresses()) {
        if (!address.isLoopback())
            QVERIFY2(!canConnect(address), qPrintable(address.toString()));
    }
    m_session->cancelSignIn();
    QTRY_VERIFY(!canConnect(QHostAddress::LocalHost));
}

void SignInTest::refusesTheWrongState()
{
    start();
    QCOMPARE(browse(u"/callback?code=fake-code&state=wrong"_s), u"failed page"_s);
    QCOMPARE(browse(u"/callback?code=fake-code"_s), u"failed page"_s);
    QCOMPARE(m_atlassian->count("/token"), 0);
    // The real answer still counts after that.
    QCOMPARE(comeBack(), u"signed in page"_s);
    QTRY_COMPARE(m_done->size(), 1);
}

void SignInTest::refusesOtherNamesForThisComputer()
{
    start();
    browse(u"/callback?code=fake-code&state="_s + state(),
           "bad.example:" + QByteArray::number(m_port));
    QCOMPARE(m_browserStatus, 400);
    QCOMPARE(m_atlassian->count("/token"), 0);
}

void SignInTest::refused_data()
{
    QTest::addColumn<QString>("query");
    QTest::addColumn<SignInProblem>("problem");
    QTest::addColumn<QString>("page");
    QTest::newRow("cancelled")
        << u"error=access_denied&error_description=User%20did%20not%20authorize%20the%20request"_s
        << SignInProblem::Cancelled << u"cancelled page"_s;
    QTest::newRow("admin")
        << u"error=access_denied&error_description=Your+site+admin+must+authorize+this+app"_s
        << SignInProblem::NeedsApproval << u"failed page"_s;
    QTest::newRow("other") << u"error=server_error"_s << SignInProblem::Failed << u"failed page"_s;
    QTest::newRow("no code") << u"nothing=here"_s << SignInProblem::Failed << u"failed page"_s;
}

void SignInTest::refused()
{
    QFETCH(QString, query);
    QFETCH(SignInProblem, problem);
    QFETCH(QString, page);
    start();
    QCOMPARE(browse(u"/callback?%1&state=%2"_s.arg(query, state())), page);
    QTRY_COMPARE(m_failed->size(), 1);
    QCOMPARE(m_failed->first().first().value<SignInProblem>(), problem);
    QCOMPARE(m_atlassian->count("/token"), 0);
}

void SignInTest::saysWhenThePortIsBusy()
{
    QTcpServer other;
    QVERIFY(other.listen(QHostAddress::LocalHost, m_port));
    m_session->signIn({});
    QTRY_COMPARE(m_failed->size(), 1);
    QCOMPARE(m_failed->first().first().value<SignInProblem>(), SignInProblem::PortBusy);
    other.close();
    start();
    comeBack();
    QTRY_COMPARE(m_done->size(), 1);
}

void SignInTest::stopsWaitingForAClosedBrowser()
{
    m_session = std::make_unique<Session>(Session::Setup{
        .signIn = {.server = m_atlassian->address(),
                   .api = m_atlassian->address(),
                   .port = m_port,
                   .patience = 100ms},
        .openStore = [memory = m_memory] { return std::make_unique<MemoryStore>(memory); },
        .folder = m_folder->path(),
        .savedFiles = {},
    });
    QSignalSpy failed(m_session.get(), &Session::signInFailed);
    start();
    QTRY_COMPARE(failed.size(), 1);
    QCOMPARE(failed.first().first().value<SignInProblem>(), SignInProblem::TookTooLong);
}

void SignInTest::canBeCancelledAndStartedAgain()
{
    start();
    const QString old = state();
    m_session->cancelSignIn();
    start();
    QCOMPARE(browse(u"/callback?code=fake-code&state="_s + old), u"failed page"_s);
    QCOMPARE(comeBack(), u"signed in page"_s);
    QTRY_COMPARE(m_done->size(), 1);
    QCOMPARE(m_failed->size(), 0);
}

void SignInTest::serverProblems_data()
{
    QTest::addColumn<int>("status");
    QTest::addColumn<QByteArray>("body");
    QTest::addColumn<SignInProblem>("problem");
    QTest::newRow("used code") << 401 << QByteArray(R"({"error":"sign_in_again"})")
                               << SignInProblem::Failed;
    QTest::newRow("Atlassian down")
        << 502 << QByteArray(R"({"error":"atlassian_unavailable"})") << SignInProblem::ServerDown;
    QTest::newRow("no secret") << 503 << QByteArray(R"({"error":"server_not_ready"})")
                               << SignInProblem::ServerDown;
    QTest::newRow("Cloudflare limit")
        << 429 << QByteArray("<html>error code: 1027</html>") << SignInProblem::ServerDown;
    QTest::newRow("not there") << 404 << QByteArray("<html>") << SignInProblem::ServerDown;
    QTest::newRow("redirect") << 302 << QByteArray() << SignInProblem::ServerDown;
    QTest::newRow("no server") << 0 << QByteArray() << SignInProblem::Offline;
}

void SignInTest::serverProblems()
{
    QFETCH(int, status);
    QFETCH(QByteArray, body);
    QFETCH(SignInProblem, problem);
    start();
    if (status)
        m_atlassian->fail("/token", {.status = status, .body = body});
    else
        m_atlassian->close();
    QCOMPARE(comeBack(), u"failed page"_s);
    QTRY_COMPARE(m_failed->size(), 1);
    QCOMPARE(m_failed->first().first().value<SignInProblem>(), problem);
    QVERIFY(!m_memory->now());
    QCOMPARE(m_done->size(), 0);
}

void SignInTest::waitsWhenTheServerIsBusy()
{
    start();
    m_atlassian->fail("/token", {.status = 429, .body = R"({"error":"too_many_requests"})"}, 3);
    QCOMPARE(comeBack(), u"signed in page"_s);
    QTRY_COMPARE(m_done->size(), 1);
    QCOMPARE(m_failed->size(), 0);
    QCOMPARE(m_atlassian->count("/token"), 4);
    // Apps that were limited together must not come back together.
    for (int attempt = 0; attempt < 6; ++attempt) {
        QSet<qint64> pauses;
        for (int i = 0; i < 50; ++i) {
            const auto pause = SignIn::pauseBefore(attempt, 4s);
            QVERIFY(pause >= 2s && pause <= 32s);
            pauses.insert(pause.count());
        }
        QCOMPARE_GT(pauses.size(), 10);
    }
}

void SignInTest::siteProblems_data()
{
    QTest::addColumn<QJsonArray>("sites");
    QTest::addColumn<int>("personStatus");
    QTest::addColumn<SignInProblem>("problem");
    QTest::newRow("no sites") << QJsonArray() << 200 << SignInProblem::NoAccess;
    QTest::newRow("only Confluence")
        << QJsonArray{FakeAtlassian::site(u"wiki"_s, u"read:confluence-content.all"_s)} << 200
        << SignInProblem::NoAccess;
    const QJsonArray one{FakeAtlassian::site(u"example-one"_s)};
    QTest::newRow("no Jira licence") << one << 403 << SignInProblem::NoAccess;
    QTest::newRow("Jira down") << one << 503 << SignInProblem::Failed;
}

void SignInTest::siteProblems()
{
    QFETCH(QJsonArray, sites);
    QFETCH(int, personStatus);
    QFETCH(SignInProblem, problem);
    m_atlassian->setSites(sites);
    if (personStatus != 200)
        m_atlassian->fail("/ex/jira/example-one-id/rest/api/3/myself", {.status = personStatus});
    start();
    QCOMPARE(comeBack(), u"failed page"_s);
    QTRY_COMPARE(m_failed->size(), 1);
    QCOMPARE(m_failed->first().first().value<SignInProblem>(), problem);
    QVERIFY(!m_memory->now());
}

void SignInTest::asksWhichSite()
{
    m_atlassian->setSites({FakeAtlassian::site(u"example-one"_s),
                           FakeAtlassian::site(u"wiki"_s, u"read:confluence-content.all"_s),
                           FakeAtlassian::site(u"example-two"_s)});
    QSignalSpy sites(m_session.get(), &Session::sitesFound);
    start();
    QCOMPARE(comeBack(), u"signed in page"_s);
    QTRY_COMPARE(sites.size(), 1);
    QCOMPARE(sites.first().first().toStringList(),
             QStringList({u"example-one.atlassian.net"_s, u"example-two.atlassian.net"_s}));
    QCOMPARE(m_done->size(), 0);
    m_session->chooseSite(1);
    QTRY_COMPARE(m_done->size(), 1);
    QCOMPARE(m_done->first().at(0).value<Account>().siteId, u"example-two-id"_s);
}

void SignInTest::saysWhenTheSignInIsNotKept_data()
{
    QTest::addColumn<TokenStore::Status>("status");
    QTest::addColumn<Session::Kept>("kept");
    QTest::newRow("no store") << TokenStore::Status::NoStore << Session::Kept::NoStore;
    QTest::newRow("refused") << TokenStore::Status::Refused << Session::Kept::Refused;
}

void SignInTest::saysWhenTheSignInIsNotKept()
{
    QFETCH(TokenStore::Status, status);
    QFETCH(Session::Kept, kept);
    m_memory->saveProblem = status;
    m_memory->readProblem = status;
    start();
    comeBack();
    QTRY_COMPARE(m_done->size(), 1);
    QCOMPARE(m_done->first().at(1).value<Session::Kept>(), kept);
    // It works until the app closes, also after a renewal.
    QSignalSpy notKept(m_session.get(), &Session::notKept);
    for (const QByteArray& refused : {QByteArray(), "Bearer " + m_atlassian->access()}) {
        QByteArray given;
        m_session->authorize(refused, this,
                             [&](const Session::Permit& permit) { given = permit.authorization; });
        QTRY_COMPARE(given, "Bearer " + m_atlassian->access());
    }
    QCOMPARE(m_atlassian->count("/refresh"), 1);
    QCOMPARE(notKept.size(), 0);
}

QTEST_GUILESS_MAIN(SignInTest)
#include "sign_in_test.moc"
