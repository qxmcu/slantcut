#include "api/session.h"
#include "fake_atlassian.h"
#include "memory_store.h"
#include "ui/controls.h"
#include "ui/main_window.h"
#include "ui/onboarding_view.h"
#include "ui/popup.h"
#include "ui/rich_text_editor.h"
#include "ui/ticket_list_pane.h"
#include "ui/ticket_view.h"

#include <QAction>
#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QTest>
#include <QUrlQuery>

using namespace Qt::StringLiterals;
using namespace std::chrono_literals;
using State = OnboardingView::State;

// Goes through signing in and out like a user does. Only the browser, Atlassian, Jira and the
// password store are stand-ins.
class SignInScreenTest : public QObject
{
    Q_OBJECT

public slots:
    // Stands in for the web browser.
    void openLink(const QUrl& link)
    {
        m_pages.append(link);
    }

private slots:
    void initTestCase();
    void init();
    void cleanup();
    void staysSignedInAfterARestart();
    void showsEveryBrowserPage();
    void opensThePageAgain();
    void copiesTheAddressWithoutABrowser();
    void cancelsAndStartsAgain();
    void helpsToAskAnAdmin();
    void goesOnWhenTheAdminApproves();
    void explainsProblems_data();
    void explainsProblems();
    void explainsABusyPort();
    void choosesASite();
    void cancelsAtTheListOfSites();
    void samplesStopTheSignIn();
    void signsOut();
    void keepsEverythingWhenSignOutIsCancelled();
    void finishesASignOutAtTheNextStart();
    void aNewSignInEndsAnUnfinishedSignOut();
    void keepsStarsWhenJiraEndsTheSignIn();
    void removesStarsForAnotherPerson();
    void keepsACommentWhenJiraEndsTheSignIn();
    void staysSignedInWithoutInternet();
    void saysWhenTheSignInIsNotKept_data();
    void saysWhenTheSignInIsNotKept();
    void takesScreenshots();

private:
    void open();
    void close()
    {
        m_window.reset();
        m_session.reset();
    }
    template <typename Widget> Widget* named(const QString& name) const
    {
        for (Widget* widget : m_window->findChildren<Widget*>()) {
            if (widget->isVisible() && widget->accessibleName() == name)
                return widget;
        }
        return nullptr;
    }
    bool click(const QString& name) const
    {
        if (!QTest::qWaitFor([&] { return named<Button>(name) != nullptr; }))
            return false;
        named<Button>(name)->click();
        return true;
    }
    bool waitForWords(const QString& words) const
    {
        return QTest::qWaitFor([&] {
            return std::ranges::any_of(m_window->findChildren<Label*>(), [&](const Label* label) {
                return label->isVisible() && label->text().contains(words);
            });
        });
    }
    bool waitForState(State state) const
    {
        return QTest::qWaitFor([&] {
            const auto* start = m_window->findChild<OnboardingView*>();
            return start && start->isVisible() && start->state() == state;
        });
    }
    bool waitForTickets() const
    {
        return QTest::qWaitFor([&] {
            const auto* ticket = m_window->findChild<TicketView*>();
            return ticket && ticket->key() == u"PAY-2418" && named<Button>(u"More details"_s);
        });
    }
    Popup* popup() const
    {
        return m_window->findChild<Popup*>();
    }
    // Chooses a row of the settings, the way the keyboard does.
    bool chooseInSettings(const QString& row) const;
    // Presses Connect Jira and waits for the page.
    bool startSignIn();
    // The browser returns to the app with this. The reply is the last page it shows.
    QString comeBack(const QString& answer = u"code=fake-code"_s) const;
    bool signIn()
    {
        return startSignIn() && comeBack().contains(u"You're signed in"_s) && waitForTickets();
    }
    QString settingsText() const;

    std::unique_ptr<QTemporaryDir> m_folder;
    std::unique_ptr<FakeAtlassian> m_atlassian;
    std::shared_ptr<MemoryStore::Memory> m_memory;
    std::unique_ptr<Session> m_session;
    std::unique_ptr<MainWindow> m_window;
    QJsonObject m_sample;
    QUrl m_address;
    QList<QUrl> m_pages;
    quint16 m_port = 0;
};

void SignInScreenTest::initTestCase()
{
    // Qt gives tests a screen setting that no Mac has, and letters are then too far apart.
    QCoreApplication::setAttribute(Qt::AA_Use96Dpi, false);
    // Never the settings of the person running the tests.
    QStandardPaths::setTestModeEnabled(true);
    QSettings::setDefaultFormat(QSettings::IniFormat);
    static QTemporaryDir folder;
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, folder.path());
    QCoreApplication::setOrganizationName(u"Slantcut"_s);
    QCoreApplication::setApplicationName(u"Test"_s);
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
    QFile file(QStringLiteral(SLANTCUT_FIXTURES) + u"/jira/tickets.json"_s);
    QVERIFY(file.open(QIODevice::ReadOnly));
    m_sample = QJsonDocument::fromJson(file.readAll()).object();
}

void SignInScreenTest::init()
{
    QSettings().clear();
    m_pages.clear();
    QDesktopServices::setUrlHandler(u"https"_s, this, "openLink");
    m_folder = std::make_unique<QTemporaryDir>();
    m_atlassian = std::make_unique<FakeAtlassian>();
    QVERIFY(m_atlassian->listen(QHostAddress::LocalHost));
    // Stays the same while the server is away.
    m_address = m_atlassian->address();
    m_atlassian->setTickets(m_sample);
    m_memory = std::make_shared<MemoryStore::Memory>();
    QTcpServer free;
    QVERIFY(free.listen(QHostAddress::LocalHost));
    m_port = free.serverPort();
    free.close();
    open();
}

void SignInScreenTest::cleanup()
{
    close();
    m_atlassian.reset();
    QDesktopServices::unsetUrlHandler(u"https"_s);
    QVERIFY2(!settingsText().contains(u"fake-access"_s) &&
                 !settingsText().contains(u"fake-refresh"_s),
             "A token is in the settings");
}

void SignInScreenTest::open()
{
    m_session = std::make_unique<Session>(Session::Setup{
        .signIn = {.page = QUrl(u"https://auth.example/authorize"_s),
                   .server = m_address,
                   .api = m_address,
                   .port = m_port,
                   .pause = 10ms},
        .openStore = [memory = m_memory] { return std::make_unique<MemoryStore>(memory); },
        .folder = m_folder->path(),
        .savedFiles = {m_folder->filePath(u"tickets.sqlite"_s)},
    });
    m_window = std::make_unique<MainWindow>(*m_session, nullptr, QUrl());
    m_window->setTheme(MainWindow::Theme::Light);
    m_window->show();
    QVERIFY(QTest::qWaitForWindowExposed(m_window.get()));
}

QString SignInScreenTest::settingsText() const
{
    QSettings settings;
    settings.sync();
    QFile file(settings.fileName());
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
}

bool SignInScreenTest::chooseInSettings(const QString& row) const
{
    for (QAction* action : m_window->actions()) {
        if (action->text() == u"Settings")
            action->trigger();
    }
    auto* choices = popup() ? popup()->findChild<ChoiceList*>() : nullptr;
    if (!choices)
        return false;
    for (int i = 0; i < choices->model()->rowCount(); ++i) {
        if (choices->model()->index(i, 0).data().toString() != row)
            continue;
        choices->setCurrentIndex(choices->model()->index(i, 0));
        QTest::keyClick(choices, Qt::Key_Return);
        return true;
    }
    return false;
}

bool SignInScreenTest::startSignIn()
{
    const qsizetype before = m_pages.size();
    return click(u"Connect Jira"_s) && QTest::qWaitFor([&] { return m_pages.size() > before; }) &&
           waitForState(State::WaitingForBrowser);
}

QString SignInScreenTest::comeBack(const QString& answer) const
{
    QNetworkAccessManager browser;
    const QString state = QUrlQuery(m_pages.last()).queryItemValue(u"state"_s);
    const std::unique_ptr<QNetworkReply> reply(browser.get(QNetworkRequest(
        QUrl(u"http://localhost:%1/callback?%2&state=%3"_s.arg(m_port).arg(answer, state)))));
    QSignalSpy finished(reply.get(), &QNetworkReply::finished);
    return finished.wait(8000) ? QString::fromUtf8(reply->readAll()) : QString();
}

void SignInScreenTest::staysSignedInAfterARestart()
{
    QVERIFY(waitForState(State::Welcome));
    QVERIFY(signIn());
    QVERIFY(!m_window->findChild<OnboardingView*>());
    QCOMPARE(m_atlassian->count("/token"), 1);

    close();
    open();
    // There is no first screen in between.
    QVERIFY(!m_window->findChild<OnboardingView*>());
    QVERIFY(waitForTickets());
    QCOMPARE(m_atlassian->count("/refresh"), 0);

    // An expired token renews itself without a word.
    close();
    m_atlassian->expire();
    open();
    QVERIFY(waitForTickets());
    QVERIFY(!popup());
    QCOMPARE(m_atlassian->count("/refresh"), 1);
    QCOMPARE(m_atlassian->count("/token"), 1);
}

void SignInScreenTest::showsEveryBrowserPage()
{
    for (const auto& [answer, words] :
         {std::pair(u"error=access_denied"_s, u"Sign-in was cancelled"_s),
          {u"error=server_error"_s, u"Sign-in did not work"_s},
          {u"code=fake-code"_s, u"You're signed in.You can close this tab."_s}}) {
        if (!named<Button>(u"Connect Jira"_s))
            QVERIFY(click(u"Try again"_s) && waitForState(State::WaitingForBrowser));
        else
            QVERIFY(startSignIn());
        QTRY_VERIFY(!m_pages.isEmpty());
        QTest::qWait(100);
        QString page = comeBack(answer);
        // The page must not load anything from anywhere.
        QVERIFY(!page.contains(u"src=\"http"_s) && !page.contains(u"href=\"http"_s));
        static const QRegularExpression tag(u"<[^>]*>"_s);
        page.remove(tag);
        QVERIFY2(page.contains(words), qPrintable(page.right(200)));
        QTest::qWait(100);
    }
}

void SignInScreenTest::opensThePageAgain()
{
    QVERIFY(startSignIn());
    QVERIFY(click(u"Open the page again"_s));
    QTRY_COMPARE(m_pages.size(), 2);
    QCOMPARE(m_pages[0], m_pages[1]);
}

void SignInScreenTest::copiesTheAddressWithoutABrowser()
{
    QVERIFY(startSignIn());
    m_window->findChild<OnboardingView*>()->show(State::NoBrowser);
    QVERIFY(click(u"Copy the address"_s));
    QCOMPARE(QUrl(QGuiApplication::clipboard()->text()), m_pages.first());
    QVERIFY(waitForState(State::WaitingForBrowser));
}

void SignInScreenTest::cancelsAndStartsAgain()
{
    QVERIFY(startSignIn());
    QVERIFY(click(u"Cancel"_s));
    QVERIFY(waitForState(State::Cancelled));
    QVERIFY(signIn());
}

void SignInScreenTest::helpsToAskAnAdmin()
{
    QVERIFY(startSignIn());
    QVERIFY(click(u"My admin needs to approve this"_s));
    QVERIFY(waitForState(State::NeedsApproval));
    QVERIFY(click(u"Copy message"_s));
    const QString message = QGuiApplication::clipboard()->text();
    QVERIFY(message.contains(u"Could you approve it?"_s));
    QCOMPARE_LT(message.size(), 400);
    QVERIFY(click(u"Try again"_s));
    QTRY_COMPARE(m_pages.size(), 2);
    comeBack();
    QVERIFY(waitForTickets());
}

void SignInScreenTest::goesOnWhenTheAdminApproves()
{
    QVERIFY(startSignIn());
    QVERIFY(click(u"My admin needs to approve this"_s));
    // The page in the browser is still open and works after the approval.
    QVERIFY(comeBack().contains(u"You're signed in"_s));
    QVERIFY(waitForTickets());
}

void SignInScreenTest::explainsProblems_data()
{
    QTest::addColumn<QString>("answer");
    QTest::addColumn<QByteArray>("path");
    QTest::addColumn<int>("status");
    QTest::addColumn<State>("state");
    const QString code = u"code=fake-code"_s;
    QTest::newRow("cancelled") << u"error=access_denied"_s << QByteArray() << 0 << State::Cancelled;
    QTest::newRow("admin") << u"error=access_denied&error_description=Your+admin+must+authorize"_s
                           << QByteArray() << 0 << State::NeedsApproval;
    QTest::newRow("server down") << code << QByteArray("/token") << 502 << State::ServerDown;
    QTest::newRow("no Jira") << code << QByteArray("/ex/jira/example-one-id/rest/api/3/myself")
                             << 403 << State::NoAccess;
    QTest::newRow("used code") << code << QByteArray("/token") << 401 << State::Failed;
}

void SignInScreenTest::explainsProblems()
{
    QFETCH(QString, answer);
    QFETCH(QByteArray, path);
    QFETCH(int, status);
    QFETCH(State, state);
    if (!path.isEmpty())
        m_atlassian->fail(path, {.status = status, .body = R"({"error":"sign_in_again"})"});
    QVERIFY(startSignIn());
    comeBack(answer);
    QVERIFY(waitForState(state));
    // Its button starts again, and this time it works.
    auto* start = m_window->findChild<OnboardingView*>();
    QSignalSpy again(start, &OnboardingView::connectClicked);
    for (const QString& name : {u"Connect Jira"_s, u"Try again"_s, u"Use another account"_s}) {
        if (auto* button = named<Button>(name))
            button->click();
    }
    QCOMPARE(again.size(), 1);
    QTRY_COMPARE(m_pages.size(), 2);
    comeBack();
    QVERIFY(waitForTickets());
}

void SignInScreenTest::explainsABusyPort()
{
    QTcpServer other;
    QVERIFY(other.listen(QHostAddress::LocalHost, m_port));
    QVERIFY(click(u"Connect Jira"_s));
    QVERIFY(waitForState(State::PortBusy));
    QCOMPARE(m_pages.size(), 0);
    other.close();
    QVERIFY(click(u"Try again"_s));
    QTRY_COMPARE(m_pages.size(), 1);
}

void SignInScreenTest::choosesASite()
{
    m_atlassian->setSites(
        {FakeAtlassian::site(u"example-one"_s), FakeAtlassian::site(u"example-two"_s)});
    QVERIFY(startSignIn());
    comeBack();
    QVERIFY(waitForState(State::ChooseSite));
    QVERIFY(click(u"example-two.atlassian.net"_s));
    QVERIFY(waitForTickets());
    QCOMPARE(QSettings().value("account/siteId"_L1).toString(), u"example-two-id"_s);
    QVERIFY(m_window->findChild<TicketView*>()->address().host() == u"example-two.atlassian.net");
}

void SignInScreenTest::cancelsAtTheListOfSites()
{
    m_atlassian->setSites(
        {FakeAtlassian::site(u"example-one"_s), FakeAtlassian::site(u"example-two"_s)});
    QVERIFY(startSignIn());
    comeBack();
    QVERIFY(waitForState(State::ChooseSite));
    QVERIFY(click(u"Cancel"_s));
    QVERIFY(waitForState(State::Cancelled));
    QVERIFY(!m_memory->now());
}

void SignInScreenTest::samplesStopTheSignIn()
{
    QVERIFY(startSignIn());
    QVERIFY(click(u"Cancel"_s));
    close();
    open();
    QVERIFY(click(u"Try with sample tickets"_s));
    QVERIFY(waitForTickets());
    QCOMPARE(m_atlassian->count("/token"), 0);
    QVERIFY(!m_memory->now());
    // The settings of the samples lead back to the first screen.
    QVERIFY(chooseInSettings(u"Connect Jira"_s));
    QVERIFY(waitForState(State::Welcome));
}

void SignInScreenTest::signsOut()
{
    QVERIFY(signIn());
    QVERIFY(click(u"Star issue"_s));
    QVERIFY(settingsText().contains(u"PAY-2418"_s));
    QFile saved(m_folder->filePath(u"tickets.sqlite"_s));
    QVERIFY(saved.open(QIODevice::WriteOnly));
    saved.close();

    QVERIFY(chooseInSettings(u"Sign out"_s));
    QVERIFY(waitForWords(u"Sign out of example-one.atlassian.net?"_s));
    QVERIFY(click(u"Sign out"_s));
    QVERIFY(waitForState(State::Welcome));
    QTRY_VERIFY(!QSettings().value("account/isLeaving"_L1).toBool());
    QVERIFY(!m_memory->now());
    QVERIFY(!saved.exists());
    const QString left = settingsText();
    for (const QString& word : {u"PAY-2418"_s, u"example-one"_s, u"fake-person"_s, u"Mara"_s})
        QVERIFY2(!left.contains(word), qPrintable(word));

    close();
    open();
    QVERIFY(waitForState(State::Welcome));
}

void SignInScreenTest::keepsEverythingWhenSignOutIsCancelled()
{
    QVERIFY(signIn());
    QVERIFY(chooseInSettings(u"Sign out"_s));
    QVERIFY(waitForWords(u"Sign out of"_s));
    // The safe choice has the focus.
    QTest::keyClick(m_window->focusWidget(), Qt::Key_Return);
    QTRY_VERIFY(!popup());
    QVERIFY(waitForTickets());
    QVERIFY(m_memory->now());
}

void SignInScreenTest::finishesASignOutAtTheNextStart()
{
    QVERIFY(signIn());
    m_memory->removeProblem = TokenStore::Status::Refused;
    QVERIFY(chooseInSettings(u"Sign out"_s));
    QVERIFY(click(u"Sign out"_s));
    QVERIFY(waitForWords(u"Something is still on this computer"_s));
    QVERIFY(m_memory->now());
    close();
    m_memory->removeProblem.reset();
    open();
    QVERIFY(waitForState(State::Welcome));
    QTRY_VERIFY(!m_memory->now());
    QTRY_VERIFY(!QSettings().value("account/isLeaving"_L1).toBool());
}

void SignInScreenTest::aNewSignInEndsAnUnfinishedSignOut()
{
    QVERIFY(signIn());
    m_memory->removeProblem = TokenStore::Status::Refused;
    QVERIFY(chooseInSettings(u"Sign out"_s));
    QVERIFY(click(u"Sign out"_s));
    QVERIFY(waitForWords(u"Something is still on this computer"_s));
    QVERIFY(click(u"OK"_s));
    m_memory->removeProblem.reset();
    QVERIFY(signIn());
    close();
    open();
    QVERIFY(waitForTickets());
    QVERIFY(m_memory->now());
}

void SignInScreenTest::keepsStarsWhenJiraEndsTheSignIn()
{
    QVERIFY(signIn());
    QVERIFY(click(u"Star issue"_s));
    close();
    m_atlassian->revoke();
    open();
    QVERIFY(waitForState(State::SignInAgain));
    QVERIFY(settingsText().contains(u"PAY-2418"_s));
    // Also when the app closes before the next sign-in.
    close();
    open();
    QVERIFY(waitForState(State::Welcome));
    QVERIFY(signIn());
    QTRY_VERIFY(named<Button>(u"Star issue"_s)->isChecked());
}

void SignInScreenTest::removesStarsForAnotherPerson()
{
    QVERIFY(signIn());
    QVERIFY(click(u"Star issue"_s));
    close();
    m_atlassian->revoke();
    // The last sign-in on this computer was by someone else.
    QSettings().setValue("account/person"_L1, u"someone-else"_s);
    open();
    QVERIFY(waitForState(State::SignInAgain));
    QVERIFY(signIn());
    QVERIFY(!settingsText().contains(u"PAY-2418"_s));
    QVERIFY(!named<Button>(u"Star issue"_s)->isChecked());
}

void SignInScreenTest::keepsACommentWhenJiraEndsTheSignIn()
{
    QVERIFY(signIn());
    QVERIFY(click(u"Edit comment by Mara Roth"_s));
    auto* ticket = m_window->findChild<TicketView*>();
    auto* editor = ticket->findChild<CommentEditor*>()->editor();
    editor->moveCursor(QTextCursor::End);
    QTest::keyClicks(editor, u" now"_s);
    m_atlassian->revoke();
    QVERIFY(click(u"Save"_s));
    QVERIFY(waitForWords(u"Your comment is still here"_s));
    QVERIFY(click(u"OK"_s));
    QTRY_VERIFY(!popup());
    QVERIFY(ticket->isEditing());
    QVERIFY(ticket->findChild<CommentEditor*>()->editor()->toPlainText().endsWith(u" now"_s));
    QVERIFY(chooseInSettings(u"Sign in again"_s));
    QTRY_VERIFY(m_window->findChild<OnboardingView*>());
    QVERIFY(signIn());
}

void SignInScreenTest::staysSignedInWithoutInternet()
{
    QVERIFY(signIn());
    close();
    m_atlassian->expire();
    const quint16 port = m_atlassian->serverPort();
    m_atlassian->close();
    open();
    QVERIFY(waitForWords(u"You are offline"_s));
    QVERIFY(!m_window->findChild<OnboardingView*>());
    QVERIFY(m_atlassian->listen(QHostAddress::LocalHost, port));
    QVERIFY(click(u"Try again"_s));
    QVERIFY(waitForTickets());
    QCOMPARE(m_atlassian->count("/token"), 1);
}

void SignInScreenTest::saysWhenTheSignInIsNotKept_data()
{
    QTest::addColumn<TokenStore::Status>("status");
    QTest::addColumn<QString>("words");
    QTest::newRow("no store") << TokenStore::Status::NoStore << u"no safe place"_s;
    QTest::newRow("refused") << TokenStore::Status::Refused << u"did not let Slantcut save"_s;
}

void SignInScreenTest::saysWhenTheSignInIsNotKept()
{
    QFETCH(TokenStore::Status, status);
    QFETCH(QString, words);
    m_memory->readProblem = m_memory->saveProblem = status;
    QVERIFY(signIn());
    QVERIFY(waitForWords(words));
    QVERIFY(click(u"OK"_s));
    close();
    // Nothing pretends that there is still a sign-in.
    open();
    QVERIFY(waitForState(State::Welcome));
}

void SignInScreenTest::takesScreenshots()
{
    const QString folder = qEnvironmentVariable("SLANTCUT_SCREENSHOTS");
    if (!folder.isEmpty())
        QVERIFY(QDir().mkpath(folder));
    const auto save = [&](const QString& name) {
        m_window->resize(theme::windowWidth, theme::windowHeight);
        for (const auto& [theme, suffix] : {std::pair(MainWindow::Theme::Light, u"Light"_s),
                                            {MainWindow::Theme::Dark, u"Dark"_s}}) {
            m_window->setTheme(theme);
            QTest::qWait(100);
            const QPixmap picture = m_window->grab();
            QVERIFY(!picture.isNull());
            if (!folder.isEmpty())
                QVERIFY(picture.save(u"%1/SignIn-%2-%3.png"_s.arg(folder, name, suffix)));
        }
    };
    auto* start = m_window->findChild<OnboardingView*>();
    for (const auto& [state, name] : {std::pair(State::WaitingForBrowser, u"Waiting"_s),
                                      {State::NoBrowser, u"NoBrowser"_s},
                                      {State::Finishing, u"Finishing"_s},
                                      {State::NeedsApproval, u"Approval"_s},
                                      {State::PortBusy, u"PortBusy"_s},
                                      {State::WrongClock, u"WrongClock"_s},
                                      {State::ServerDown, u"ServerDown"_s},
                                      {State::SignInAgain, u"SignInAgain"_s}}) {
        start->show(state);
        save(name);
    }
    start->showSites({u"example-one.atlassian.net"_s, u"example-two.atlassian.net"_s});
    save(u"Sites"_s);
    start->show(State::Welcome);
    QVERIFY(startSignIn());
    const QString page = comeBack();
    if (!folder.isEmpty()) {
        QFile file(folder + u"/SignIn-Browser.html"_s);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(page.toUtf8());
    }
    QVERIFY(waitForTickets());
    QVERIFY(chooseInSettings(u"Sign out"_s));
    save(u"SignOut"_s);
}

QTEST_MAIN(SignInScreenTest)
#include "sign_in_screen_test.moc"
