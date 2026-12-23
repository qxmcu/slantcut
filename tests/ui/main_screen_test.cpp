#include "api/jira_client.h"
#include "fake_jira.h"
#include "ui/board_view.h"
#include "ui/main_window.h"
#include "ui/navigation_pane.h"
#include "ui/popup.h"
#include "ui/rich_text_editor.h"
#include "ui/theme.h"
#include "ui/ticket_list_model.h"
#include "ui/ticket_list_pane.h"
#include "ui/ticket_view.h"

#include <QAbstractTextDocumentLayout>
#include <QAction>
#include <QDesktopServices>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFontDatabase>
#include <QFontInfo>
#include <QJsonArray>
#include <QJsonDocument>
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

public slots:
    // Stands in for the web browser.
    void openLink(const QUrl& link)
    {
        m_opened = link;
        m_wasNoticeDrawn = m_notice && m_notice->wasDrawn;
    }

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
    void showsTheFirstTicketsBeforeTheRest();
    void keepsTheFirstTicketsWhenTheRestFail();
    void startsWithOnboarding();
    void buildsTheTicketOnceForAThemeChange();
    void showsLongTextInFull();
    void scrollsLongTextWithoutGaps();
    void changesThemeWithin100Milliseconds();
    void remembersTheLayout();
    void dragsTheEdgeOfTheList();
    void saysThatJiraOpensBeforeItDoes();
    void formatsAges();
    void everyControlHasAName();
    void starsStayOnThisComputer();
    void opensASavedFilter();
    void showsTheBoard();
    void aBoardWithoutSprintsShowsItsTickets();
    void explainsAMissingBoard_data();
    void explainsAMissingBoard();
    void scrollsAWideBoardSideways();
    void makesJiraAddresses();
    void takesScreenshots();

private:
    void openWindow();
    void useLongTicket();
    // The first tickets repeated under other keys, PAY-1 and up.
    void useManyTickets(int count);
    // How many texts are on screen, or 0 if one of them is cut short.
    int wholeTexts() const;
    // New controls appear a moment after they are added.
    bool click(const QString& text) const;
    bool isShown(const QString& words) const;
    // The ticket with this key is open and drawn.
    bool waitForTicket(const QString& key)
    {
        return QTest::qWaitFor(
            [&] { return ticket()->key() == key && button(u"More details"_s) != nullptr; });
    }
    // The rows of the list, taken from Jira.
    bool waitForRows(int rows)
    {
        return QTest::qWaitFor([&] { return list()->model()->rowCount() == rows; });
    }
    QAction* action(const QString& name) const;
    Popup* popup() const
    {
        return m_window->findChild<Popup*>();
    }
    // Remembers whether a widget was drawn.
    struct DrawnWatch : QObject {
        bool wasDrawn = false;
        bool eventFilter(QObject*, QEvent* event) override
        {
            wasDrawn = wasDrawn || event->type() == QEvent::Paint;
            return false;
        }
    };
    QUrl m_opened;
    DrawnWatch* m_notice = nullptr;
    bool m_wasNoticeDrawn = false;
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
    for (const Label* label : m_window->findChildren<Label*>()) {
        if (label->isVisible() && label->text().contains(words))
            return true;
    }
    const auto* notice = m_window->findChild<Notice*>();
    return notice && notice->isVisible() && notice->text().contains(words);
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
        if (candidate->isVisible() && candidate->accessibleName() == text)
            return candidate;
    }
    return nullptr;
}

QAction* MainScreenTest::action(const QString& name) const
{
    for (QAction* candidate : m_window->actions()) {
        if (candidate->text() == name)
            return candidate;
    }
    return nullptr;
}

void MainScreenTest::usesTheBundledFonts()
{
    openWindow();
    const QStringList families = QFontDatabase::families();
    for (const theme::TextStyle& style : {theme::text::normal, theme::text::title}) {
        const QFont font = theme::font(style);
        QVERIFY2(families.contains(font.family()), qPrintable(font.family()));
        QCOMPARE(QFontInfo(font).family(), font.family());
    }
    // Half sizes are really drawn as such. Qt alone would round them up.
    theme::TextStyle half = theme::text::normal;
    half.size = 13.5;
    half.spacing = 0;
    theme::TextStyle twice = half;
    twice.size = 27;
    const QString title = u"Refund fails for split shipments"_s;
    QCOMPARE_LT(std::abs(paint::width(title, half) - paint::width(title, twice) / 2), 0.1);
    // A heavier weight makes the same words wider. It would not if the system ignored weights.
    theme::TextStyle heavy = theme::text::normal;
    heavy.weight = 700;
    const QString words = u"Refund fails for split shipments"_s;
    QCOMPARE_GT(QFontMetricsF(theme::font(heavy)).horizontalAdvance(words),
                QFontMetricsF(theme::font(theme::text::normal)).horizontalAdvance(words));
}

void MainScreenTest::showsTicketsAndTheFirstOne()
{
    openWindow();
    QVERIFY(waitFor(u"Refund fails when an order has two shipping addresses"_s));
    QCOMPARE(list()->model()->rowCount(), 22);
    QVERIFY(isShown(u"22"_s));
    QVERIFY(isShown(u"Inbox"_s));
    QCOMPARE(ticket()->key(), u"PAY-2418"_s);
    // The Inbox asks for what the user has to look at, not for everything.
    QVERIFY(std::ranges::any_of(m_jira->requests(), [](const FakeJira::Request& request) {
        const QString jql = request.body["jql"_L1].toString();
        return jql.contains(u"assignee = currentUser() OR reporter = currentUser()") &&
               jql.contains(u"statusCategory != Done") && jql.endsWith(u"ORDER BY updated DESC");
    }));
}

void MainScreenTest::showsDetailsInOrder()
{
    openWindow();
    QVERIFY(waitForTicket(u"PAY-2418"_s));
    for (const QString& name :
         {u"Status: In progress"_s, u"Assignee: Mara Roth"_s, u"Priority: High"_s})
        QVERIFY2(button(name), qPrintable(name));
    QVERIFY(!isShown(u"Reporter"_s));
    QVERIFY(click(u"More details"_s));
    QVERIFY(waitFor(u"Reporter"_s));
    // Read in the order they are on the page, row by row.
    QList<const Label*> labels;
    for (const Label* label : ticket()->findChildren<Label*>()) {
        if (label->isVisible())
            labels.append(label);
    }
    std::ranges::sort(labels, {}, [](const Label* label) {
        const QPoint place = label->mapToGlobal(QPoint());
        return std::pair(place.y(), place.x());
    });
    QStringList words;
    for (const Label* label : std::as_const(labels))
        words.append(label->text());
    const QStringList expected{u"Status"_s,
                               u"Assignee"_s,
                               u"Priority"_s,
                               u"Sprint"_s,
                               u"Reporter"_s,
                               u"Aidan Kerr"_s,
                               u"Story point estimate"_s,
                               u"3"_s,
                               u"Fix versions"_s,
                               u"4.12"_s,
                               u"Labels"_s,
                               u"refunds, support"_s,
                               u"Due date"_s,
                               u"9 January 2027"_s};
    qsizetype from = 0;
    for (const QString& word : expected) {
        const qsizetype at = words.indexOf(word, from);
        QVERIFY2(at >= 0, qPrintable(word + u" is missing from "_s + words.join(u", "_s)));
        from = at + 1;
    }
}

void MainScreenTest::movesWithTheKeyboard()
{
    openWindow();
    QVERIFY(waitForTicket(u"PAY-2418"_s));
    QCOMPARE(m_window->focusWidget(), list());
    // Shortcuts work only in the window in front.
    m_window->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(m_window.get()));
    QTest::keyClick(list(), Qt::Key_J);
    QVERIFY(waitForTicket(u"PAY-2417"_s));
    QTest::keyClick(m_window.get(), Qt::Key_K);
    QVERIFY(waitForTicket(u"PAY-2418"_s));
    QTest::keyClick(m_window.get(), Qt::Key_Slash);
    QVERIFY(popup());
    QVERIFY(qobject_cast<QLineEdit*>(m_window->focusWidget()));
}

void MainScreenTest::typingDoesNotRunShortcuts()
{
    openWindow();
    QVERIFY(waitForTicket(u"PAY-2418"_s));
    m_window->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(m_window.get()));
    action(u"Search"_s)->trigger();
    auto* search = popup()->findChild<QLineEdit*>();
    QTest::keyClicks(search, u"jkcs"_s);
    QCOMPARE(search->text(), u"jkcs"_s);
    QCOMPARE(ticket()->key(), u"PAY-2418"_s);
}

void MainScreenTest::searchesAndFilters()
{
    openWindow();
    QVERIFY(waitForTicket(u"PAY-2418"_s));
    action(u"Search"_s)->trigger();
    QPointer<Popup> open = popup();
    auto* search = open->findChild<QLineEdit*>();
    auto* results = open->findChild<ChoiceList*>();
    QCOMPARE(results->model()->rowCount(), 22);
    search->setText(u"2414"_s);
    QCOMPARE(results->model()->rowCount(), 1);
    // Jira is asked as well, for tickets that are not in the list.
    QTRY_VERIFY(std::ranges::any_of(m_jira->requests(), [](const FakeJira::Request& request) {
        return request.body["jql"_L1].toString().startsWith(u"summary ~ \"2414*\"");
    }));
    // The answer of the test server holds every ticket, whatever was asked.
    QTRY_COMPARE(results->model()->rowCount(), 22);
    QTest::keyClick(search, Qt::Key_Return);
    QTRY_VERIFY(!open);
    QVERIFY(waitForTicket(u"PAY-2414"_s));

    m_window->findChild<TicketListPane*>()->setStatus(u"Done"_s);
    QCOMPARE(list()->model()->rowCount(), 4);
    m_window->findChild<TicketListPane*>()->setStatus({});
    QCOMPARE(list()->model()->rowCount(), 22);
    action(u"Sort by key"_s)->trigger();
    QCOMPARE(list()->model()->index(0, 0).data(TicketListModel::KeyRole).toString(), u"PAY-2418"_s);
}

void MainScreenTest::opensASpace()
{
    openWindow();
    QVERIFY(click(u"Customer portal"_s));
    QVERIFY(isShown(u"Customer portal"_s));
    QTRY_VERIFY(std::ranges::any_of(m_jira->requests(), [](const FakeJira::Request& request) {
        return request.body["jql"_L1].toString().startsWith(u"project = \"PORT\"");
    }));
}

void MainScreenTest::showsHistoryAndWork()
{
    openWindow();
    QVERIFY(waitForTicket(u"PAY-2418"_s));
    QVERIFY(click(u"More details"_s));
    QVERIFY(click(u"History"_s));
    QVERIFY(waitFor(u"Status: To do to In progress"_s));
    QVERIFY(isShown(u"Assignee: None to Mara Roth"_s));
    QVERIFY(!button(u"See all in Jira"_s));
    QTest::keyClick(popup(), Qt::Key_Escape);
    QTRY_VERIFY(!popup());
    QVERIFY(click(u"Work log"_s));
    QVERIFY(waitFor(u"2h, Reproduced on staging"_s));
}

void MainScreenTest::limitedCommentsCannotBeEdited()
{
    openWindow();
    QVERIFY(waitForTicket(u"PAY-2418"_s));
    int edits = 0;
    int limited = 0;
    for (const QWidget* widget : ticket()->findChildren<QWidget*>()) {
        edits += widget->accessibleName().startsWith(u"Edit comment by");
        limited += widget->accessibleName().contains(u"Only some people can see this");
        QVERIFY(widget->accessibleName() != u"Edit comment by Aidan Kerr");
    }
    QCOMPARE(edits, 2);
    QCOMPARE(limited, 1);
}

void MainScreenTest::editsACommentInPlace()
{
    m_jira->setComment(
        u"PAY-2418"_s,
        m_sample["issues"_L1][0]["fields"_L1]["comment"_L1]["comments"_L1][2].toObject());
    openWindow();
    QVERIFY(waitForTicket(u"PAY-2418"_s));
    QVERIFY(click(u"Edit comment by Mara Roth"_s));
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
        QVERIFY(waitForRows(22));
    }
}

void MainScreenTest::keepsTicketsWhenARefreshFails()
{
    openWindow();
    QVERIFY(waitForRows(22));
    m_jira->failNext("POST", {.status = 503});
    action(u"Refresh"_s)->trigger();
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

void MainScreenTest::useManyTickets(int count)
{
    QJsonObject many = m_sample;
    QJsonArray issues;
    for (int i = 0; i < count; ++i) {
        QJsonObject issue = m_sample["issues"_L1][i % 22].toObject();
        issue["key"_L1] = u"PAY-%1"_s.arg(i + 1);
        issues.append(issue);
    }
    many["issues"_L1] = issues;
    m_jira->setTickets(many);
}

void MainScreenTest::loadsEveryPage()
{
    useManyTickets(250);
    openWindow();
    QVERIFY(waitForRows(250));
    // Jira is asked for a few tickets first and for full pages after that.
    QList<int> sizes;
    for (const FakeJira::Request& request : m_jira->requests()) {
        if (request.path.endsWith("/search/jql"))
            sizes.append(request.body["maxResults"_L1].toInt());
    }
    QCOMPARE(sizes, QList<int>({20, 100, 100, 100}));
}

void MainScreenTest::showsTheFirstTicketsBeforeTheRest()
{
    useManyTickets(60);
    openWindow();
    QList<int> counts;
    connect(list()->model(), &QAbstractItemModel::modelReset, this,
            [&] { counts.append(list()->model()->rowCount()); });
    QVERIFY(waitForRows(60));
    QCOMPARE(counts, QList<int>({20, 60}));
    const QString open = ticket()->key();
    QVERIFY(!open.isEmpty());
    QCOMPARE(m_window->findChild<TicketListPane*>()->currentKey(), open);

    // A refresh never makes the list shorter on the way.
    counts.clear();
    action(u"Refresh"_s)->trigger();
    QTRY_VERIFY(!counts.isEmpty());
    QCOMPARE(counts, QList<int>({60}));

    // A ticket that is not among the first ones is selected once the rest are here.
    m_window->openPage({.kind = Page::Kind::MyIssues, .name = u"My issues"_s});
    m_window->openTicket(u"PAY-55"_s);
    QVERIFY(waitForRows(60));
    QTRY_COMPARE(m_window->findChild<TicketListPane*>()->currentKey(), u"PAY-55"_s);
    QCOMPARE(ticket()->key(), u"PAY-55"_s);
}

void MainScreenTest::keepsTheFirstTicketsWhenTheRestFail()
{
    useManyTickets(60);
    m_jira->failNext("POST", {.status = 503, .after = 1});
    openWindow();
    QVERIFY(waitForRows(20));
    QVERIFY(waitFor(u"Not updated."_s));
    QCOMPARE(list()->model()->rowCount(), 20);
    QVERIFY(isShown(u"20+"_s));
}

void MainScreenTest::startsWithOnboarding()
{
    m_window = std::make_unique<MainWindow>();
    m_window->show();
    QVERIFY(button(u"Connect Jira"_s));
    QVERIFY(button(u"Try with sample tickets"_s));
    QVERIFY(!action(u"Create"_s)->isEnabled());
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
    QVERIFY(waitForTicket(u"PAY-2418"_s));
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

// About 400 blocks of text, lists and tables.
void MainScreenTest::useLongTicket()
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
}

void MainScreenTest::showsLongTextInFull()
{
    useLongTicket();
    openWindow();
    QVERIFY(waitForTicket(u"PAY-2418"_s));
    QTRY_COMPARE(wholeTexts(), 4);
    m_window->setTheme(MainWindow::Theme::Dark);
    QCOMPARE(wholeTexts(), 4);
    m_window->resize(m_window->minimumSize());
    QTRY_COMPARE(wholeTexts(), 4);
}

void MainScreenTest::scrollsLongTextWithoutGaps()
{
    useLongTicket();
    openWindow();
    QVERIFY(waitForTicket(u"PAY-2418"_s));
    const auto* page = ticket()->findChild<QScrollArea*>();
    QScrollBar* bar = page->verticalScrollBar();
    QCOMPARE_GT(bar->maximum(), 5000);
    for (const RichTextEditor* text : ticket()->findChildren<RichTextEditor*>()) {
        // The page scrolls. A text that scrolled inside it would hide its own first lines.
        QCOMPARE(text->verticalScrollBar()->maximum(), 0);
    }
    // Every part of the page has something on it, so nothing is left undrawn on the way down.
    for (int y = 0; y < bar->maximum(); y += page->viewport()->height()) {
        bar->setValue(y);
        const QImage picture = page->viewport()->grab().toImage();
        const QRgb paper = picture.pixel(0, 0);
        bool hasInk = false;
        for (int row = 0; row < picture.height() && !hasInk; ++row) {
            for (int column = 0; column < picture.width() && !hasInk; ++column)
                hasInk = picture.pixel(column, row) != paper;
        }
        QVERIFY2(hasInk, qPrintable(u"Nothing at %1"_s.arg(y)));
    }
}

void MainScreenTest::changesThemeWithin100Milliseconds()
{
    useLongTicket();
    openWindow();
    QVERIFY(waitForTicket(u"PAY-2418"_s));
    // The first change of a window is the slowest one, and the one people notice. Three windows,
    // because other programs can slow down any one of them.
    qint64 fastest = std::numeric_limits<qint64>::max();
    for (int i = 0; i < 3; ++i) {
        m_window.reset();
        openWindow();
        QVERIFY(waitForTicket(u"PAY-2418"_s));
        QCoreApplication::processEvents();
        QVERIFY(!theme::isDark());
        QElapsedTimer time;
        time.start();
        m_window->setTheme(MainWindow::Theme::Dark);
        QVERIFY(theme::isDark());
        m_window->repaint();
        const qint64 took = time.elapsed();
        qInfo("First theme change: %lld ms", took);
        fastest = std::min(fastest, took);
    }
    QCOMPARE_LT(fastest, 100);
}

void MainScreenTest::remembersTheLayout()
{
    openWindow();
    m_window->setTheme(MainWindow::Theme::Dark);
    QVERIFY(m_window->findChild<NavigationPane*>()->isVisible());
    action(u"Show or hide navigation"_s)->trigger();
    QVERIFY(!m_window->findChild<NavigationPane*>()->isVisible());
    m_window->close();
    m_window = std::make_unique<MainWindow>(m_client.get(), m_jira->address());
    m_window->show();
    QVERIFY(!m_window->findChild<NavigationPane*>()->isVisible());
    QVERIFY(theme::isDark());
}

void MainScreenTest::dragsTheEdgeOfTheList()
{
    openWindow();
    m_window->resize(1440, 960);
    QTRY_COMPARE(m_window->width(), 1440);
    QVERIFY(waitForTicket(u"PAY-2418"_s));
    const auto pane = [this] { return m_window->findChild<TicketListPane*>(); };
    const auto edge = [this] { return m_window->findChild<Edge*>(); };
    QCOMPARE(pane()->width(), theme::list::largestWidth);
    QCOMPARE(edge()->cursor().shape(), Qt::SplitHCursor);
    const auto drag = [&](int by) {
        const QPoint from = edge()->rect().center();
        const QPoint start = edge()->mapToParent(from);
        QTest::mousePress(edge(), Qt::LeftButton, {}, from);
        // The edge moves with the pointer, so places inside it change on the way.
        for (int step = 1; step <= 10; ++step)
            QTest::mouseMove(edge(), edge()->mapFromParent(start + QPoint(by * step / 10, 0)));
        QTest::mouseRelease(edge(), Qt::LeftButton);
    };
    drag(-100);
    QCOMPARE(pane()->width(), 325);
    QCOMPARE(ticket()->geometry().left(), pane()->geometry().right() + 1);
    drag(160);
    QCOMPARE(pane()->width(), 485);

    // It is still there after a restart.
    m_window.reset();
    openWindow();
    m_window->resize(1440, 960);
    QTRY_COMPARE(m_window->width(), 1440);
    QCOMPARE(pane()->width(), 485);

    // Neither side can be dragged away.
    drag(-2000);
    QCOMPARE(pane()->width(), theme::list::narrowestDragged);
    drag(2000);
    QCOMPARE(ticket()->width(), theme::page::smallestWidth);

    // A small window only borrows the space.
    const int wide = pane()->width();
    m_window->resize(m_window->minimumSize());
    QTRY_COMPARE(m_window->width(), theme::smallestWidth);
    QCOMPARE_LT(pane()->width(), wide);
    m_window->resize(1440, 960);
    QTRY_COMPARE(pane()->width(), wide);

    // The keyboard can do the same, and a double click brings the first width back.
    action(u"Make ticket list narrower"_s)->trigger();
    QCOMPARE(pane()->width(), wide - theme::list::widthStep);
    QTest::mouseDClick(edge(), Qt::LeftButton);
    QCOMPARE(pane()->width(), theme::list::largestWidth);
}

// Starting a browser can take a second, and until then nothing would answer the click.
void MainScreenTest::saysThatJiraOpensBeforeItDoes()
{
    openWindow();
    QVERIFY(waitForTicket(u"PAY-2418"_s));
    DrawnWatch watch;
    m_notice = &watch;
    m_window->findChild<Notice*>()->installEventFilter(&watch);
    QDesktopServices::setUrlHandler(u"http"_s, this, "openLink");
    QTest::mouseClick(button(u"Create"_s), Qt::LeftButton);
    QTRY_VERIFY(!m_opened.isEmpty());
    QDesktopServices::unsetUrlHandler(u"http"_s);
    m_notice = nullptr;
    QCOMPARE(m_opened.path(), u"/secure/CreateIssue.jspa"_s);
    QVERIFY(m_wasNoticeDrawn);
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
    QCOMPARE(paint::initials(u"Mara van Roth"_s), u"MR"_s);
    QCOMPARE(paint::initials({}), QString());
}

void MainScreenTest::everyControlHasAName()
{
    openWindow();
    QVERIFY(waitForTicket(u"PAY-2418"_s));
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

void MainScreenTest::starsStayOnThisComputer()
{
    openWindow();
    QVERIFY(waitForTicket(u"PAY-2418"_s));
    QVERIFY(click(u"Star issue"_s));
    QVERIFY(click(u"Starred"_s));
    QVERIFY(waitForRows(1));
    for (const FakeJira::Request& request : m_jira->requests())
        QVERIFY(request.method == "GET" || request.path.endsWith("/search/jql") ||
                request.path.endsWith("/bulkfetch"));

    // It is still there after a restart, and a second click takes it away.
    m_window.reset();
    openWindow();
    QVERIFY(click(u"Starred"_s));
    QVERIFY(waitForRows(1));
    action(u"Star or unstar ticket"_s)->trigger();
    QVERIFY(waitFor(u"No starred tickets"_s));
}

void MainScreenTest::opensASavedFilter()
{
    openWindow();
    QVERIFY(click(u"High priority"_s));
    QTRY_VERIFY(std::ranges::any_of(m_jira->requests(), [](const FakeJira::Request& request) {
        return request.body["jql"_L1].toString() == u"priority = High";
    }));
}

void MainScreenTest::showsTheBoard()
{
    openWindow();
    QVERIFY(click(u"Board"_s));
    const auto* board = m_window->findChild<BoardView*>();
    QTRY_COMPARE(board->board().columns.size(), 4);
    QCOMPARE(board->board().sprint, u"Payments 31"_s);
    QCOMPARE(board->board().start, QDate(2026, 12, 14));
    QCOMPARE(board->board().columns[2].group, StatusGroup::InProgress);
    const QMap<QString, int> expected{
        {u"To do"_s, 9}, {u"In progress"_s, 6}, {u"In review"_s, 3}, {u"Done"_s, 4}};
    int found = 0;
    for (const QListView* lane : board->findChildren<QListView*>()) {
        QCOMPARE(lane->model()->rowCount(), expected.value(lane->accessibleName(), -1));
        // Cards of a real site cannot be moved here yet, so they must not look as if they could.
        QVERIFY(!lane->dragEnabled());
        ++found;
    }
    QCOMPARE(found, 4);
}

void MainScreenTest::aBoardWithoutSprintsShowsItsTickets()
{
    m_sample["boards"_L1] =
        QJsonArray{QJsonObject{{u"id"_s, 7}, {u"name"_s, u"Support"_s}, {u"type"_s, u"kanban"_s}}};
    m_jira->setTickets(m_sample);
    m_sample.remove("boards"_L1);
    openWindow();
    QVERIFY(click(u"Board"_s));
    const auto* board = m_window->findChild<BoardView*>();
    QTRY_COMPARE(board->board().tickets.size(), 22);
    QVERIFY(board->board().sprint.isEmpty());
}

void MainScreenTest::explainsAMissingBoard_data()
{
    QTest::addColumn<QString>("part");
    QTest::addColumn<QString>("words");
    QTest::newRow("no board") << u"boards"_s << u"No board yet"_s;
    QTest::newRow("no sprint") << u"sprints"_s << u"No sprint is running"_s;
}

void MainScreenTest::explainsAMissingBoard()
{
    QFETCH(QString, part);
    QFETCH(QString, words);
    QJsonObject sample = m_sample;
    sample[part] = QJsonArray();
    m_jira->setTickets(sample);
    openWindow();
    QVERIFY(click(u"Board"_s));
    QVERIFY(waitFor(words));
    QVERIFY(button(u"Open Jira"_s));
}

void MainScreenTest::scrollsAWideBoardSideways()
{
    QJsonObject sample = m_sample;
    QJsonArray columns;
    for (int i = 1; i <= 6; ++i)
        columns.append(
            QJsonObject{{u"name"_s, u"Column %1"_s.arg(i)},
                        {u"statuses"_s, QJsonArray{QJsonObject{{u"id"_s, QString::number(i)}}}}});
    sample["columns"_L1] = columns;
    m_jira->setTickets(sample);
    openWindow();
    // The size of the design, also on a computer with a smaller screen.
    m_window->resize(1440, 960);
    QTRY_COMPARE(m_window->width(), 1440);
    QVERIFY(click(u"Board"_s));
    const auto* board = m_window->findChild<BoardView*>();
    QTRY_COMPARE(board->board().columns.size(), 6);
    const auto* area = board->findChild<QScrollArea*>();
    QTRY_VERIFY(area->horizontalScrollBar()->maximum() > 0);
    // Four columns fill the window. The others are reached by scrolling.
    int whole = 0;
    for (const QListView* lane : board->findChildren<QListView*>()) {
        const int right = lane->mapTo(area->viewport(), QPoint(lane->width(), 0)).x();
        whole += right <= area->viewport()->width();
    }
    QCOMPARE(whole, 4);
}

void MainScreenTest::makesJiraAddresses()
{
    Page page{.kind = Page::Kind::Backlog, .name = {}, .space = {u"PAY"_s, u"Payments"_s}};
    QCOMPARE(MainWindow::jiraPath(page, 3), u"/jira/software/c/projects/PAY/boards/3/backlog"_s);
    page.kind = Page::Kind::Reports;
    QCOMPARE(MainWindow::jiraPath(page, 3), u"/jira/software/c/projects/PAY/boards/3/reports"_s);
    page.space.isTeamManaged = true;
    QCOMPARE(MainWindow::jiraPath(page, 3), u"/jira/software/projects/PAY/boards/3/reports"_s);
    // Without a board the space itself is the closest page.
    QCOMPARE(MainWindow::jiraPath(page, 0), u"/browse/PAY"_s);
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
    QVERIFY(waitForTicket(u"PAY-2418"_s));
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
