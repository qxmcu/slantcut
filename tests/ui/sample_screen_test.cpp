#include "api/sample_source.h"
#include "ui/board_view.h"
#include "ui/controls.h"
#include "ui/main_window.h"
#include "ui/navigation_pane.h"
#include "ui/onboarding_view.h"
#include "ui/popup.h"
#include "ui/rich_text_editor.h"
#include "ui/ticket_list_model.h"
#include "ui/ticket_list_pane.h"
#include "ui/ticket_view.h"

#include <QAction>
#include <QDir>
#include <QMimeData>
#include <QPointer>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <functional>

using namespace Qt::StringLiterals;

class SampleScreenTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void init();
    void cleanup();
    void movesACardToAnotherColumn();
    void openingACardShowsTheTicket();
    void createsATicket();
    void findsATicket();
    void saysWhenNothingIsFound();
    void opensSearchOrAddsALink();
    void refusesAddressesThatAreNotPages();
    void changesAFieldAndWritesAComment();
    void escapeClosesAPopupAndReturnsTheFocus();
    void pagesInJiraOfferToConnect();
    void focusModeHidesEverythingElse();
    void startsWithTwoChoices();
    void explainsSignInProblems_data();
    void explainsSignInProblems();
    void asksForASite();
    void takesScreenshots();

private:
    template <typename Widget = QWidget> Widget* named(const QString& name) const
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
    bool isShown(const QString& words) const
    {
        return std::ranges::any_of(m_window->findChildren<Label*>(), [&](const Label* label) {
            return label->isVisible() && label->text().contains(words);
        });
    }
    Popup* popup() const
    {
        return m_window->findChild<Popup*>();
    }
    TicketView* ticket() const
    {
        return m_window->findChild<TicketView*>();
    }
    void run(const QString& command) const
    {
        for (QAction* action : m_window->actions()) {
            if (action->text() == command)
                action->trigger();
        }
    }
    int cards(const QString& column) const;

    std::unique_ptr<SampleSource> m_source;
    std::unique_ptr<MainWindow> m_window;
};

void SampleScreenTest::initTestCase()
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
}

void SampleScreenTest::init()
{
    QSettings().clear();
    m_source = std::make_unique<SampleSource>(QDate(2026, 12, 22));
    m_window = std::make_unique<MainWindow>(m_source.get());
    m_window->setTheme(MainWindow::Theme::Light);
    m_window->show();
    QVERIFY(QTest::qWaitForWindowExposed(m_window.get()));
    QTRY_COMPARE(m_window->findChild<TicketView*>()->key(), u"PAY-2418"_s);
}

void SampleScreenTest::cleanup()
{
    m_window.reset();
    m_source.reset();
}

int SampleScreenTest::cards(const QString& column) const
{
    const auto* list = named<QListView>(column);
    return list ? list->model()->rowCount() : -1;
}

void SampleScreenTest::movesACardToAnotherColumn()
{
    QVERIFY(click(u"Board"_s));
    QTRY_COMPARE(cards(u"To do"_s), 4);
    QCOMPARE(cards(u"Done"_s), 3);
    QVERIFY(named<QListView>(u"To do"_s)->dragEnabled());

    QMimeData card;
    card.setData(u"application/x-slantcut-ticket"_s, "PAY-2417");
    QWidget* target = named(u"Done, 3 issues"_s);
    QVERIFY(target && target->acceptDrops());
    QDragEnterEvent enter(QPointF(5, 5), Qt::MoveAction, &card, Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(target, &enter);
    QVERIFY(enter.isAccepted());
    QDropEvent drop(QPointF(5, 5), Qt::MoveAction, &card, Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(target, &drop);
    QTRY_COMPARE(cards(u"Done"_s), 4);
    QCOMPARE(cards(u"To do"_s), 3);

    // The ticket itself has the new status too.
    m_window->openTicket(u"PAY-2417"_s);
    QTRY_VERIFY(named(u"Status: Done"_s));
}

void SampleScreenTest::openingACardShowsTheTicket()
{
    // The list held the focus. The board takes it, not a button that happens to come next.
    m_window->openPage(
        {.kind = Page::Kind::Board, .name = u"Board"_s, .space = {u"PAY"_s, u"Payments"_s}});
    QCOMPARE(m_window->focusWidget(), m_window->findChild<BoardView*>());
    QTRY_COMPARE(cards(u"Done"_s), 3);
    auto* list = named<QListView>(u"Done"_s);
    list->setCurrentIndex(list->model()->index(1, 0));
    QTest::keyClick(list, Qt::Key_Return);
    QTRY_COMPARE(ticket()->key(), u"PAY-2410"_s);
    QVERIFY(ticket()->isVisible());
}

void SampleScreenTest::createsATicket()
{
    run(u"Create"_s);
    auto* title = popup()->findChild<QLineEdit*>();
    QCOMPARE(m_window->focusWidget(), title);
    // Without a title there is nothing to create, so it stays open.
    QTest::keyClick(title, Qt::Key_Return);
    QVERIFY(popup()->isVisible());
    QTest::keyClicks(title, u"Check the new screen"_s);
    QTest::keyClick(title, Qt::Key_Return);
    QTRY_COMPARE(ticket()->key(), u"PAY-2419"_s);
    QCOMPARE(m_window->findChild<TicketListPane*>()->tickets().size(), 14);

    // From a column of the board it gets the status of that column.
    QVERIFY(click(u"Board"_s));
    QVERIFY(click(u"Add an issue to In review"_s));
    QTRY_VERIFY(popup() && popup()->isVisible());
    title = popup()->findChild<QLineEdit*>();
    title->setText(u"Another one"_s);
    QTest::keyClick(title, Qt::Key_Return);
    QTRY_COMPARE(cards(u"In review"_s), 4);
}

void SampleScreenTest::findsATicket()
{
    run(u"Search"_s);
    auto* words = popup()->findChild<QLineEdit*>();
    auto* results = popup()->findChild<ChoiceList*>();
    words->setText(u"vat"_s);
    QTRY_COMPARE(results->model()->rowCount(), 1);
    QCOMPARE(results->model()->index(0, 0).data().toString(),
             u"PAY-2409 \u00b7 Correct the VAT rate for Ireland"_s);
    QTest::keyClick(words, Qt::Key_Return);
    QTRY_COMPARE(ticket()->key(), u"PAY-2409"_s);

    // The arrow keys move through the results without leaving the words.
    m_window->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(m_window.get()));
    QTRY_VERIFY(!popup());
    run(u"Search"_s);
    words = popup()->findChild<QLineEdit*>();
    QTest::keyClick(words, Qt::Key_Down);
    QCOMPARE(m_window->focusWidget(), words);
    QTest::keyClick(words, Qt::Key_Return);
    QTRY_COMPARE(ticket()->key(), u"PAY-2417"_s);
}

void SampleScreenTest::saysWhenNothingIsFound()
{
    run(u"Search"_s);
    popup()->findChild<QLineEdit*>()->setText(u"nothing like this"_s);
    QTRY_VERIFY(isShown(u"No results"_s));
    // Commands can be found by their name.
    popup()->findChild<QLineEdit*>()->setText(u"dark th"_s);
    QCOMPARE(popup()->findChild<ChoiceList*>()->model()->index(0, 0).data().toString(),
             u"Dark theme"_s);
}

void SampleScreenTest::opensSearchOrAddsALink()
{
    QVERIFY(click(u"Edit comment by Aidan Kerr"_s));
    auto* editor = ticket()->findChild<CommentEditor*>()->editor();
    editor->setFocus();
    m_window->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(m_window.get()));

    // Without selected text the keys search, also from inside an editor.
    QTest::keyClick(editor, Qt::Key_K, Qt::ControlModifier);
    QTRY_VERIFY(popup());
    QCOMPARE(popup()->accessibleName(), u"Search"_s);
    QTest::keyClick(popup(), Qt::Key_Escape);
    QTRY_VERIFY(!popup());
    QCOMPARE(m_window->focusWidget(), editor);

    editor->moveCursor(QTextCursor::Start);
    editor->moveCursor(QTextCursor::EndOfWord, QTextCursor::KeepAnchor);
    QTest::keyClick(editor, Qt::Key_K, Qt::ControlModifier);
    QTRY_VERIFY(popup());
    QCOMPARE(popup()->accessibleName(), u"Add link"_s);
    auto* address = popup()->findChild<QLineEdit*>();
    address->setText(u"example.com/refunds"_s);
    QTest::keyClick(address, Qt::Key_Return);
    QTRY_VERIFY(!popup());
    QCOMPARE(editor->linkAtSelection(), u"https://example.com/refunds"_s);
    QVERIFY(QJsonDocument(editor->content()).toJson().contains("https://example.com/refunds"));

    // The same keys change or remove it.
    QTest::keyClick(editor, Qt::Key_K, Qt::ControlModifier);
    QTRY_VERIFY(popup());
    QVERIFY(click(u"Remove link"_s));
    QCOMPARE(editor->linkAtSelection(), QString());
}

void SampleScreenTest::refusesAddressesThatAreNotPages()
{
    QVERIFY(click(u"Edit comment by Aidan Kerr"_s));
    auto* editor = ticket()->findChild<CommentEditor*>()->editor();
    editor->setFocus();
    editor->selectAll();
    run(u"Search"_s);
    auto* address = popup()->findChild<QLineEdit*>();
    for (const QString& bad : {QString(), u"file:///etc/passwd"_s, u"javascript:alert(1)"_s,
                               u"https://"_s, u"two words"_s}) {
        address->setText(bad);
        QTest::keyClick(address, Qt::Key_Return);
        QVERIFY2(popup() && popup()->isVisible(), qPrintable(bad));
        QVERIFY(isShown(u"This is not a web address"_s));
    }
    QCOMPARE(editor->linkAtSelection(), QString());
}

void SampleScreenTest::changesAFieldAndWritesAComment()
{
    QVERIFY(click(u"Priority: High"_s));
    auto* choices = popup()->findChild<ChoiceList*>();
    QCOMPARE(choices->marked(), 0);
    QTest::keyClick(choices, Qt::Key_Down);
    QTest::keyClick(choices, Qt::Key_Return);
    QTRY_VERIFY(named(u"Priority: Medium"_s));

    auto* comment = named<QLineEdit>(u"Comment"_s);
    QVERIFY(comment);
    QTest::keyClicks(comment, u"Looks good"_s);
    QTest::keyClick(comment, Qt::Key_Return);
    QTRY_VERIFY(named(u"Edit comment by Mara Roth"_s));
}

void SampleScreenTest::escapeClosesAPopupAndReturnsTheFocus()
{
    QWidget* before = m_window->focusWidget();
    QVERIFY(before);
    for (const QString& command : {u"Search"_s, u"Create"_s, u"Settings"_s}) {
        run(command);
        QVERIFY(popup());
        QVERIFY(popup()->isAncestorOf(m_window->focusWidget()));
        QTest::keyClick(m_window->focusWidget(), Qt::Key_Escape);
        QTRY_VERIFY(!popup());
        QCOMPARE(m_window->focusWidget(), before);
    }
}

void SampleScreenTest::pagesInJiraOfferToConnect()
{
    for (const QString& page : {u"Backlog"_s, u"Reports"_s}) {
        QVERIFY(click(page));
        QTRY_VERIFY(popup());
        QVERIFY(isShown(u"Connect Jira to open %1."_s.arg(page)));
        if (page == u"Backlog") {
            QVERIFY(click(u"Close"_s));
            QTRY_VERIFY(!popup());
        }
    }
    QVERIFY(click(u"Connect Jira"_s));
    QTRY_VERIFY(m_window->findChild<OnboardingView*>());
}

void SampleScreenTest::focusModeHidesEverythingElse()
{
    QVERIFY(click(u"Focus mode"_s));
    QVERIFY(!m_window->findChild<NavigationPane*>()->isVisible());
    QVERIFY(!m_window->findChild<TicketListPane*>()->isVisible());
    QVERIFY(ticket()->isVisible());
    m_window->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(m_window.get()));
    QTest::keyClick(m_window.get(), Qt::Key_Escape);
    QTRY_VERIFY(m_window->findChild<TicketListPane*>()->isVisible());
}

void SampleScreenTest::startsWithTwoChoices()
{
    m_window = std::make_unique<MainWindow>();
    m_window->show();
    QVERIFY(QTest::qWaitForWindowExposed(m_window.get()));
    QCOMPARE(m_window->findChildren<Button*>().size(), 2);
    QVERIFY(named<Button>(u"Connect Jira"_s));
    QVERIFY(click(u"Try with sample tickets"_s));
    QTRY_VERIFY(ticket());
    QTRY_COMPARE(ticket()->key(), u"PAY-2418"_s);
    QCOMPARE(m_window->findChild<TicketListPane*>()->tickets().size(), 13);
}

void SampleScreenTest::explainsSignInProblems_data()
{
    using State = OnboardingView::State;
    QTest::addColumn<State>("state");
    QTest::addColumn<QString>("title");
    QTest::addColumn<QStringList>("steps");
    const QStringList again{u"Try again"_s};
    QTest::newRow("browser") << State::WaitingForBrowser << u"Finish in your browser"_s
                             << QStringList{u"Open the page again"_s,
                                            u"My admin needs to approve this"_s, u"Cancel"_s};
    QTest::newRow("no browser") << State::NoBrowser << u"Your browser did not open"_s
                                << QStringList{u"Copy the address"_s, u"Cancel"_s};
    QTest::newRow("finishing") << State::Finishing << u"Connecting to Jira"_s
                               << QStringList{u"Cancel"_s};
    QTest::newRow("cancelled") << State::Cancelled << u"Sign-in was cancelled"_s
                               << QStringList{u"Connect Jira"_s};
    QTest::newRow("offline") << State::Offline << u"You are offline"_s << again;
    QTest::newRow("no Jira") << State::NoAccess << u"No Jira on this account"_s
                             << QStringList{u"Use another account"_s};
    QTest::newRow("approval") << State::NeedsApproval << u"Your admin must approve this app"_s
                              << QStringList{u"Copy message"_s, u"Try again"_s};
    QTest::newRow("port") << State::PortBusy << u"Another app is in the way"_s << again;
    QTest::newRow("too long") << State::TookTooLong << u"Sign-in took too long"_s << again;
    QTest::newRow("clock") << State::WrongClock << u"Check the date and time"_s << again;
    QTest::newRow("server") << State::ServerDown << u"Sign-in is not available right now"_s
                            << again;
    QTest::newRow("failed") << State::Failed << u"Sign-in did not work"_s << again;
    QTest::newRow("ended") << State::SignInAgain << u"Sign in again"_s
                           << QStringList{u"Connect Jira"_s};
}

void SampleScreenTest::explainsSignInProblems()
{
    QFETCH(OnboardingView::State, state);
    QFETCH(QString, title);
    QFETCH(QStringList, steps);
    m_window = std::make_unique<MainWindow>();
    m_window->show();
    auto* start = m_window->findChild<OnboardingView*>();
    start->show(state);
    QVERIFY(isShown(title));
    QCOMPARE(isShown(u"We'll bring you back here."_s),
             state == OnboardingView::State::WaitingForBrowser);
    QStringList shown;
    for (const Button* button : start->findChildren<Button*>()) {
        if (button->isVisible())
            shown.append(button->accessibleName());
    }
    QCOMPARE(shown, steps);
}

void SampleScreenTest::asksForASite()
{
    m_window = std::make_unique<MainWindow>();
    m_window->show();
    auto* start = m_window->findChild<OnboardingView*>();
    int chosen = -1;
    connect(start, &OnboardingView::siteChosen, this, [&](int index) { chosen = index; });
    start->showSites({u"example-one.atlassian.net"_s, u"example-two.atlassian.net"_s});
    QVERIFY(click(u"example-two.atlassian.net"_s));
    QCOMPARE(chosen, 1);
    QVERIFY(named<Button>(u"Cancel"_s));
}

void SampleScreenTest::takesScreenshots()
{
    const QString folder = qEnvironmentVariable("SLANTCUT_SCREENSHOTS");
    if (!folder.isEmpty())
        QVERIFY(QDir().mkpath(folder));
    const auto save = [&](const QString& name, const std::function<void()>& prepare = {}) {
        // The size of the design, also on a computer with a smaller screen.
        m_window->resize(theme::windowWidth, theme::windowHeight);
        for (const auto& [theme, suffix] : {std::pair(MainWindow::Theme::Light, u"Light"_s),
                                            {MainWindow::Theme::Dark, u"Dark"_s}}) {
            m_window->setTheme(theme);
            if (prepare)
                prepare();
            QTest::qWait(100);
            const QPixmap picture = m_window->grab();
            QVERIFY(!picture.isNull());
            if (!folder.isEmpty())
                QVERIFY(picture.save(u"%1/%2-%3.png"_s.arg(folder, name, suffix)));
        }
    };
    QTest::qWait(300);
    save(u"Inbox"_s);
    m_window->openPage({.kind = Page::Kind::Board,
                        .name = u"Board"_s,
                        .space = {u"PAY"_s, u"Payments"_s, false, u"credit-card"_s}});
    QTest::qWait(300);
    save(u"Board"_s);
    for (const auto& [command, words] :
         {std::pair(u"Search"_s, u"re"_s), {u"Create"_s, u"Check the new screen"_s}}) {
        run(command);
        popup()->findChild<QLineEdit*>()->setText(words);
        QTest::qWait(300);
        save(command);
        popup()->close();
        QTRY_VERIFY(!popup());
    }
    // Opened again for each theme, because the box marks the theme it was opened with.
    save(u"Settings"_s, [this] {
        if (Popup* open = popup())
            open->close();
        QTRY_VERIFY(!popup());
        run(u"Settings"_s);
    });
    popup()->close();
    QTRY_VERIFY(!popup());
    QVERIFY(click(u"Reports"_s));
    save(u"Reports"_s);

    m_window = std::make_unique<MainWindow>();
    m_window->show();
    QVERIFY(QTest::qWaitForWindowExposed(m_window.get()));
    save(u"Onboarding"_s);
    m_window->findChild<OnboardingView*>()->show(OnboardingView::State::NeedsApproval);
    save(u"Onboarding-Approval"_s);
}

QTEST_MAIN(SampleScreenTest)
#include "sample_screen_test.moc"
