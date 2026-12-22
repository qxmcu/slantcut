#include "fake_jira.h"
#include "ui/details_pane.h"
#include "ui/main_window.h"
#include "ui/navigation_pane.h"
#include "ui/rich_text_editor.h"
#include "ui/theme.h"
#include "ui/ticket_list_model.h"
#include "ui/ticket_list_pane.h"
#include "ui/ticket_view.h"
#include "ui/top_bar.h"

#include <QAbstractTextDocumentLayout>
#include <QAction>
#include <QDir>
#include <QFile>
#include <QFontDatabase>
#include <QFontInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSettings>
#include <QStandardPaths>
#include <QStyleHints>
#include <QTemporaryDir>
#include <QTest>
#include <QTextBlock>
#include <QTimeZone>

using namespace Qt::StringLiterals;

namespace
{
// The sample tickets, moved in time so that the newest changed a few minutes ago.
QJsonObject sampleTickets()
{
    QFile file(QStringLiteral(SLANTCUT_FIXTURES) + u"/jira/tickets.json"_s);
    if (!file.open(QIODevice::ReadOnly))
        qFatal("The sample tickets are missing");
    QString json = QString::fromUtf8(file.readAll());
    static const QRegularExpression time(uR"(\d{4}-\d\d-\d\dT\d\d:\d\d:\d\d\.\d{3}\+0000)"_s);
    const qint64 shift = QDateTime(QDate(2026, 12, 22), QTime(15, 0), QTimeZone::UTC)
                             .secsTo(QDateTime::currentDateTimeUtc());
    QString moved;
    qsizetype done = 0;
    for (const QRegularExpressionMatch& match : time.globalMatch(json)) {
        moved += json.sliced(done, match.capturedStart() - done);
        moved += QDateTime::fromString(match.captured(), Qt::ISODateWithMs)
                     .addSecs(shift)
                     .toUTC()
                     .toString(u"yyyy-MM-ddTHH:mm:ss.zzz+0000"_s);
        done = match.capturedEnd();
    }
    return QJsonDocument::fromJson((moved + json.sliced(done)).toUtf8()).object();
}
} // namespace

class MainScreenTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void init();
    void cleanup();
    void usesTheBundledFonts();
    void showsTicketsAndTheFirstOne();
    void showsDetailsInOrder();
    void movesWithTheKeyboard();
    void typingDoesNotRunShortcuts();
    void searchesAndFilters();
    void opensASpace();
    void showsHistoryAndWork();
    void limitedCommentsCannotBeEdited();
    void editsACommentInPlace();
    void explainsProblems_data();
    void explainsProblems();
    void keepsTicketsWhenARefreshFails();
    void saysWhenAListIsEmpty();
    void loadsEveryPage();
    void saysWhenNotConnected();
    void buildsTheTicketOnceForAThemeChange();
    void showsLongTextInFull();
    void remembersTheLayout();
    void formatsAges();
    void everyControlHasAName();
    void takesScreenshots();

private:
    void openWindow();
    // How many texts are on screen, or 0 if one of them is cut short.
    int wholeTexts() const;
    // New controls appear a moment after they are added.
    bool click(const QString& text) const;
    bool isShown(const QString& words) const;
    QPushButton* button(const QString& text) const;
    QListView* list() const
    {
        return m_window->findChild<TicketListPane*>()->findChild<QListView*>();
    }
    TicketView* ticket() const
    {
        return m_window->findChild<TicketView*>();
    }
    bool waitFor(const QString& words)
    {
        return QTest::qWaitFor([&] { return isShown(words); });
    }

    QJsonObject m_sample;
    std::unique_ptr<FakeJira> m_jira;
    std::unique_ptr<JiraClient> m_client;
    std::unique_ptr<MainWindow> m_window;
};

void MainScreenTest::initTestCase()
{
    // Never the settings of the person running the tests.
    QStandardPaths::setTestModeEnabled(true);
    QSettings::setDefaultFormat(QSettings::IniFormat);
    static QTemporaryDir folder;
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, folder.path());
    QCoreApplication::setOrganizationName(u"Slantcut"_s);
    QCoreApplication::setApplicationName(u"Test"_s);
    m_sample = sampleTickets();
}

void MainScreenTest::init()
{
    QSettings().clear();
    m_jira = std::make_unique<FakeJira>();
    QVERIFY(m_jira->listen(QHostAddress::LocalHost));
    m_jira->setTickets(m_sample);
    m_client = std::make_unique<JiraClient>(m_jira->address(), "Basic dGVzdA==");
}

void MainScreenTest::cleanup()
{
    m_window.reset();
    m_client.reset();
    m_jira.reset();
}

void MainScreenTest::openWindow()
{
    m_window = std::make_unique<MainWindow>(m_client.get(), m_jira->address());
    m_window->setTheme(MainWindow::Theme::Light);
    m_window->show();
    QVERIFY(QTest::qWaitForWindowExposed(m_window.get()));
}

bool MainScreenTest::isShown(const QString& words) const
{
    for (const QLabel* label : m_window->findChildren<QLabel*>()) {
        if (label->isVisible() && label->text().contains(words))
            return true;
    }
    return false;
}

bool MainScreenTest::click(const QString& text) const
{
    if (!QTest::qWaitFor([&] { return button(text) != nullptr; }))
        return false;
    button(text)->click();
    return true;
}

QPushButton* MainScreenTest::button(const QString& text) const
{
    for (QPushButton* candidate : m_window->findChildren<QPushButton*>()) {
        if (candidate->isVisible() && candidate->text() == text)
            return candidate;
    }
    return nullptr;
}

void MainScreenTest::usesTheBundledFonts()
{
    openWindow();
    const QStringList families = QFontDatabase::families();
    for (const QString& family : {u"Inter"_s, u"Geist"_s}) {
        QVERIFY2(families.contains(family), qPrintable(family));
        for (const QFont::Weight weight : {QFont::Normal, QFont::Medium, QFont::DemiBold}) {
            QFont font(family);
            font.setWeight(weight);
            QCOMPARE(QFontInfo(font).family(), family);
            QCOMPARE(QFontInfo(font).weight(), int(weight));
        }
    }
}

void MainScreenTest::showsTicketsAndTheFirstOne()
{
    openWindow();
    QVERIFY(waitFor(u"Refund fails when an order has two shipping addresses"_s));
    QCOMPARE(list()->model()->rowCount(), 22);
    QVERIFY(isShown(u"22 tickets"_s));
    QVERIFY(isShown(u"Payments  /  PAY-2418"_s));
    QVERIFY(isShown(u"For you"_s));
}

void MainScreenTest::showsDetailsInOrder()
{
    openWindow();
    QVERIFY(waitFor(u"Payments  /  PAY-2418"_s));
    QStringList names;
    const auto* details = m_window->findChild<DetailsPane*>();
    for (const QPushButton* field : details->findChildren<QPushButton*>())
        names.append(field->accessibleName());
    const QStringList expected{
        u"Status: In progress"_s, u"Assignee: Mara Roth"_s,      u"Reporter: Aidan Kerr"_s,
        u"Priority: High"_s,      u"Sprint: Payments 31"_s,      u"Story point estimate: 3"_s,
        u"Fix versions: 4.12"_s,  u"Labels: refunds, support"_s, u"Due date: 9 January 2027"_s};
    QCOMPARE(names, expected);
}

void MainScreenTest::movesWithTheKeyboard()
{
    openWindow();
    QVERIFY(waitFor(u"Payments  /  PAY-2418"_s));
    QCOMPARE(m_window->focusWidget(), list());
    // Shortcuts work only in the window in front.
    m_window->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(m_window.get()));
    QTest::keyClick(list(), Qt::Key_J);
    QVERIFY(waitFor(u"Payments  /  PAY-2417"_s));
    QTest::keyClick(m_window.get(), Qt::Key_K);
    QVERIFY(waitFor(u"Payments  /  PAY-2418"_s));
    QTest::keyClick(m_window.get(), Qt::Key_Slash);
    QCOMPARE(m_window->focusWidget(), m_window->findChild<TopBar*>()->search());
}

void MainScreenTest::typingDoesNotRunShortcuts()
{
    openWindow();
    QVERIFY(waitFor(u"Payments  /  PAY-2418"_s));
    QLineEdit* search = m_window->findChild<TopBar*>()->search();
    search->setFocus();
    QTest::keyClicks(search, u"jk"_s);
    QCOMPARE(search->text(), u"jk"_s);
}

void MainScreenTest::searchesAndFilters()
{
    openWindow();
    QVERIFY(waitFor(u"Payments  /  PAY-2418"_s));
    QLineEdit* search = m_window->findChild<TopBar*>()->search();
    search->setText(u"refund order"_s);
    QCOMPARE(list()->model()->rowCount(), 1);
    search->setText(u"2414"_s);
    QCOMPARE(list()->model()->rowCount(), 1);
    search->setText(u"nothing like this"_s);
    QVERIFY(isShown(u"No matching tickets"_s));
    QVERIFY(click(u"Show all tickets"_s));
    QCOMPARE(list()->model()->rowCount(), 22);
    QVERIFY(search->text().isEmpty());

    auto* filter = qobject_cast<TicketListFilter*>(list()->model());
    filter->setGroup(StatusGroup::Done);
    QCOMPARE(filter->rowCount(), 4);
    filter->setGroup({});
    filter->setSortRole(TicketListModel::NumberRole);
    QCOMPARE(filter->index(0, 0).data(TicketListModel::KeyRole).toString(), u"PAY-2418"_s);
}

void MainScreenTest::opensASpace()
{
    openWindow();
    auto* navigation = m_window->findChild<NavigationPane*>();
    QTRY_COMPARE(navigation->findItems(u"Customer portal"_s, Qt::MatchExactly).size(), 1);
    navigation->setCurrentItem(
        navigation->findItems(u"Customer portal"_s, Qt::MatchExactly).first());
    QVERIFY(isShown(u"Customer portal"_s));
    QTRY_VERIFY(std::ranges::any_of(m_jira->requests(), [](const FakeJira::Request& request) {
        return request.body["jql"_L1].toString().startsWith(u"project = \"PORT\"");
    }));
}

void MainScreenTest::showsHistoryAndWork()
{
    openWindow();
    QVERIFY(waitFor(u"Payments  /  PAY-2418"_s));
    QVERIFY(click(u"History"_s));
    QVERIFY(waitFor(u"Status: To do to In progress"_s));
    QVERIFY(isShown(u"Assignee: None to Mara Roth"_s));
    QVERIFY(!button(u"See all in Jira"_s));
    QVERIFY(click(u"Work log"_s));
    QVERIFY(waitFor(u"2h, Reproduced on staging"_s));
}

void MainScreenTest::limitedCommentsCannotBeEdited()
{
    openWindow();
    QVERIFY(waitFor(u"Only some people can see this"_s));
    int edits = 0;
    for (const QPushButton* candidate : ticket()->findChildren<QPushButton*>()) {
        edits += candidate->isVisibleTo(ticket()) && candidate->text() == u"Edit";
        QVERIFY(candidate->accessibleName() != u"Edit comment by Aidan Kerr");
    }
    QCOMPARE(edits, 2);
}

void MainScreenTest::editsACommentInPlace()
{
    m_jira->setComment(
        u"PAY-2418"_s,
        m_sample["issues"_L1][0]["fields"_L1]["comment"_L1]["comments"_L1][2].toObject());
    openWindow();
    QVERIFY(waitFor(u"Payments  /  PAY-2418"_s));
    QVERIFY(click(u"Edit"_s));
    QVERIFY(ticket()->isEditing());
    auto* editor = ticket()->findChild<CommentEditor*>();
    editor->editor()->moveCursor(QTextCursor::End);
    QTest::keyClicks(editor->editor(), u" now"_s);

    // Moving to another ticket must not throw the text away.
    list()->setCurrentIndex(list()->model()->index(1, 0));
    QVERIFY(ticket()->isEditing());
    QVERIFY(isShown(u"Save or cancel your comment"_s));

    QVERIFY(click(u"Save"_s));
    QTRY_VERIFY(!ticket()->isEditing());
    const QJsonObject saved = m_jira->comment(u"PAY-2418"_s, u"503"_s);
    QVERIFY(QJsonDocument(saved).toJson().contains("Add a test with two addresses now"));
}

void MainScreenTest::explainsProblems_data()
{
    QTest::addColumn<int>("status");
    QTest::addColumn<QString>("title");
    QTest::addColumn<bool>("canRetry");
    QTest::newRow("offline") << 0 << u"You are offline"_s << true;
    QTest::newRow("no permission") << 403 << u"You do not have access"_s << false;
    QTest::newRow("Jira is down") << 503 << u"Tickets did not load"_s << true;
}

void MainScreenTest::explainsProblems()
{
    QFETCH(int, status);
    QFETCH(QString, title);
    QFETCH(bool, canRetry);
    m_jira->failNext("POST", {.status = status, .dropConnection = status == 0});
    openWindow();
    QVERIFY(waitFor(title));
    QPushButton* retry = button(u"Try again"_s);
    QCOMPARE(retry != nullptr, canRetry);
    if (retry) {
        retry->click();
        QVERIFY(waitFor(u"22 tickets"_s));
    }
}

void MainScreenTest::keepsTicketsWhenARefreshFails()
{
    openWindow();
    QVERIFY(waitFor(u"22 tickets"_s));
    m_jira->failNext("POST", {.status = 503});
    for (QAction* action : m_window->actions()) {
        if (action->text() == u"Refresh")
            action->trigger();
    }
    QVERIFY(waitFor(u"Not updated."_s));
    QCOMPARE(list()->model()->rowCount(), 22);
}

void MainScreenTest::saysWhenAListIsEmpty()
{
    QJsonObject empty = m_sample;
    empty["issues"_L1] = QJsonArray();
    m_jira->setTickets(empty);
    openWindow();
    QVERIFY(waitFor(u"No tickets here"_s));
}

void MainScreenTest::loadsEveryPage()
{
    QJsonObject many = m_sample;
    QJsonArray issues;
    for (int i = 0; i < 250; ++i) {
        QJsonObject issue = m_sample["issues"_L1][i % 22].toObject();
        issue["key"_L1] = u"PAY-%1"_s.arg(i + 1);
        issues.append(issue);
    }
    many["issues"_L1] = issues;
    m_jira->setTickets(many);
    openWindow();
    QVERIFY(waitFor(u"250 tickets"_s));
    QCOMPARE(list()->model()->rowCount(), 250);
}

void MainScreenTest::saysWhenNotConnected()
{
    m_window = std::make_unique<MainWindow>();
    m_window->show();
    QVERIFY(isShown(u"Not connected to Jira"_s));
    QVERIFY(!button(u"Create"_s)->isEnabled());
}

int MainScreenTest::wholeTexts() const
{
    int seen = 0;
    for (const RichTextEditor* text : ticket()->findChildren<RichTextEditor*>()) {
        if (!text->isVisible())
            continue;
        ++seen;
        // Taken first, because asking where the last line is can correct the height.
        const int height = text->height();
        const QTextDocument* words = text->document();
        if (height < words->documentLayout()->blockBoundingRect(words->lastBlock()).bottom())
            return 0;
        // The row around it must have room for it too.
        if (!text->parentWidget()->rect().contains(text->geometry()))
            return 0;
    }
    return seen;
}

void MainScreenTest::buildsTheTicketOnceForAThemeChange()
{
    openWindow();
    QVERIFY(waitFor(u"Payments  /  PAY-2418"_s));
    m_window->setTheme(MainWindow::Theme::Dark);
    QTRY_COMPARE(wholeTexts(), 4);
    QPointer<RichTextEditor> text;
    for (RichTextEditor* candidate : ticket()->findChildren<RichTextEditor*>()) {
        if (candidate->isVisible() && candidate->accessibleName() == u"Description")
            text = candidate;
    }
    QVERIFY(text);
    // What the system sends when it confirms the change.
    emit QGuiApplication::styleHints() -> colorSchemeChanged(Qt::ColorScheme::Dark);
    QTest::qWait(100);
    QVERIFY(text);
}

void MainScreenTest::showsLongTextInFull()
{
    QJsonObject sample = m_sample;
    QJsonArray issues = sample["issues"_L1].toArray();
    QJsonObject issue = issues[0].toObject();
    QJsonObject fields = issue["fields"_L1].toObject();
    QJsonObject description = fields["description"_L1].toObject();
    QJsonArray blocks = description["content"_L1].toArray();
    const qsizetype blockCount = blocks.size();
    for (int i = 0; i < 400; ++i)
        blocks.append(blocks[i % blockCount]);
    description["content"_L1] = blocks;
    fields["description"_L1] = description;
    issue["fields"_L1] = fields;
    issues[0] = issue;
    sample["issues"_L1] = issues;
    m_jira->setTickets(sample);

    openWindow();
    QVERIFY(waitFor(u"Payments  /  PAY-2418"_s));
    QTRY_COMPARE(wholeTexts(), 4);
    m_window->setTheme(MainWindow::Theme::Dark);
    QCOMPARE(wholeTexts(), 4);
    m_window->resize(m_window->minimumSizeHint());
    QTRY_COMPARE(wholeTexts(), 4);
}

void MainScreenTest::remembersTheLayout()
{
    openWindow();
    const auto showList = [&] {
        for (QAction* action : m_window->actions()) {
            if (action->text() == u"Show ticket list")
                return action;
        }
        return static_cast<QAction*>(nullptr);
    };
    m_window->setTheme(MainWindow::Theme::Dark);
    showList()->trigger();
    QVERIFY(!m_window->findChild<TicketListPane*>()->isVisible());
    m_window->close();
    m_window = std::make_unique<MainWindow>(m_client.get(), m_jira->address());
    m_window->show();
    QVERIFY(!m_window->findChild<TicketListPane*>()->isVisible());
    QVERIFY(theme::isDark());
}

void MainScreenTest::formatsAges()
{
    QLocale::setDefault(QLocale::c());
    const QDateTime now(QDate(2026, 12, 22), QTime(15, 0));
    const auto age = [&](qint64 minutes) {
        return TicketListModel::shortAge(now.addSecs(-minutes * 60), now);
    };
    QCOMPARE(age(0), u"now"_s);
    QCOMPARE(age(-5), u"now"_s);
    QCOMPARE(age(4), u"4m"_s);
    QCOMPARE(age(190), u"3h"_s);
    QCOMPARE(age(2 * 24 * 60), u"Sun"_s);
    QCOMPARE(age(20 * 24 * 60), u"2 Dec"_s);
    QCOMPARE(age(400 * 24 * 60), u"17 Nov 2025"_s);
    QCOMPARE(TicketListModel::initials(u"Mara van Roth"_s), u"MR"_s);
    QCOMPARE(TicketListModel::initials({}), QString());
}

void MainScreenTest::everyControlHasAName()
{
    openWindow();
    QVERIFY(waitFor(u"Payments  /  PAY-2418"_s));
    for (const QWidget* widget : m_window->findChildren<QWidget*>()) {
        if (!widget->isVisible() || !(widget->focusPolicy() & Qt::TabFocus) ||
            qobject_cast<const QScrollArea*>(widget))
            continue;
        const auto* pushButton = qobject_cast<const QPushButton*>(widget);
        QVERIFY2(!widget->accessibleName().isEmpty() ||
                     (pushButton && !pushButton->text().isEmpty()),
                 widget->metaObject()->className());
    }
}

void MainScreenTest::takesScreenshots()
{
    const QString folder = qEnvironmentVariable("SLANTCUT_SCREENSHOTS");
    if (!folder.isEmpty())
        QVERIFY(QDir().mkpath(folder));
    const auto save = [&](const QString& name) {
        for (const auto& [theme, suffix] : {std::pair(MainWindow::Theme::Light, u"light"_s),
                                            {MainWindow::Theme::Dark, u"dark"_s}}) {
            m_window->setTheme(theme);
            // Whole from the first moment, with no flicker while the page is arranged.
            if (!ticket()->key().isEmpty())
                QCOMPARE(wholeTexts(), 4);
            // The system confirms a theme change a moment later. That must not disturb the page.
            QTest::qWait(100);
            if (!ticket()->key().isEmpty())
                QCOMPARE(wholeTexts(), 4);
            const QPixmap picture = m_window->grab();
            QVERIFY(!picture.isNull());
            // Taking a picture resizes every text again, like resizing the window does.
            if (!ticket()->key().isEmpty())
                QCOMPARE(wholeTexts(), 4);
            if (!folder.isEmpty())
                QVERIFY(picture.save(u"%1/%2-%3.png"_s.arg(folder, name, suffix)));
        }
    };
    openWindow();
    QVERIFY(waitFor(u"Payments  /  PAY-2418"_s));
    save(u"main"_s);
    m_window.reset();

    m_jira->failNext("POST", {.dropConnection = true});
    openWindow();
    QVERIFY(waitFor(u"You are offline"_s));
    save(u"error"_s);
    m_window.reset();

    QJsonObject empty = m_sample;
    empty["issues"_L1] = QJsonArray();
    m_jira->setTickets(empty);
    openWindow();
    QVERIFY(waitFor(u"No tickets here"_s));
    save(u"empty"_s);
}

QTEST_MAIN(MainScreenTest)
#include "main_screen_test.moc"
