#include "api/jira_client.h"
#include "api/saved_source.h"
#include "core/ticket_store.h"
#include "fake_jira.h"
#include "saved_tickets.h"
#include "ui/board_view.h"
#include "ui/main_window.h"
#include "ui/navigation_pane.h"
#include "ui/popup.h"
#include "ui/ticket_list_model.h"
#include "ui/ticket_list_pane.h"
#include "ui/ticket_view.h"

#include <QAction>
#include <QDesktopServices>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QListView>
#include <QMimeData>
#include <QScrollArea>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <algorithm>
#include <ctime>

using namespace Qt::StringLiterals;

namespace
{
constexpr int ticketCount = 10000;
const QString longTicket = u"LONG-1"_s;

// Times in milliseconds, from the fastest to the slowest.
struct Times {
    QList<double> sorted;

    explicit Times(QList<double> times) : sorted(std::move(times))
    {
        std::ranges::sort(sorted);
    }
    double share(double part) const
    {
        return sorted[std::min(sorted.size() - 1, qsizetype(double(sorted.size()) * part))];
    }
    double underLimit(double limit) const
    {
        const auto over = std::ranges::count_if(sorted, [=](double time) { return time >= limit; });
        return 100.0 * double(sorted.size() - over) / double(sorted.size());
    }
    void report(const char* what) const
    {
        qInfo("%s: median %.1f ms, 99%% within %.1f ms, slowest %.1f ms, %lld measured, "
              "%.1f%% under 8 ms, %.1f%% under 16.7 ms",
              what, share(0.5), share(0.99), sorted.last(), qint64(sorted.size()), underLimit(8),
              underLimit(16.7));
    }
};

double since(const QElapsedTimer& start)
{
    return double(start.nsecsElapsed()) / 1e6;
}

// Times one frame. A slow one is written down with the processor time the app used in it. When that
// is short, the computer was busy with something else.
class Frame
{
public:
    Frame() : m_before(std::clock())
    {
        m_time.start();
    }
    double end(int number) const
    {
        const double took = since(m_time);
        if (took >= 16.7)
            qInfo("Frame %d took %.1f ms, the app worked for %.1f ms", number, took,
                  1000.0 * double(std::clock() - m_before) / CLOCKS_PER_SEC);
        return took;
    }

private:
    std::clock_t m_before;
    QElapsedTimer m_time;
};

// The share of frames, in percent, that has to be within the limit. The Intel Macs of CI are too
// slow for 99, so CI sets a lower one for them. Below 99 the test then only warns.
constexpr double wantedShare = 99;

double lowestShare()
{
    bool isNumber = false;
    const double share = qEnvironmentVariable("SLANTCUT_LOWEST_FRAME_SHARE").toDouble(&isNumber);
    return isNumber ? share : wantedShare;
}

// The computers that run CI pause at random, so one run says little. This is the share of frames
// within the limit in the middle one of five runs.
template <typename Measure> double usualShare(double limit, const char* what, Measure measure)
{
    QList<double> shares;
    for (int run = 0; run < 5; ++run) {
        const Times times = measure();
        times.report(what);
        shares.append(times.underLimit(limit));
    }
    std::ranges::sort(shares);
    if (shares[2] < wantedShare) {
        qWarning(
            "Slow frames. %s: %.1f%% took under %.1f ms, and %.0f%% should. The test fails below "
            "%.0f%%.",
            what, shares[2], limit, wantedShare, lowestShare());
    }
    return shares[2];
}

// Sees every time a widget is drawn.
class PaintWatch : public QObject
{
public:
    PaintWatch()
    {
        qApp->installEventFilter(this);
    }
    int count = 0;

protected:
    bool eventFilter(QObject* object, QEvent* event) override
    {
        count += event->type() == QEvent::Paint && object->isWidgetType();
        return false;
    }
};
} // namespace

// The limits of PLAN.md that need a look inside the app. tools/ci/measure_app.py measures the
// start, the memory and the idle time of the packaged app.
class SpeedTest : public QObject
{
    Q_OBJECT

public slots:
    // Stands in for the web browser.
    void openLink(const QUrl&) {}

private slots:
    void initTestCase();
    void init();
    void cleanup();
    void scrollsTheList();
    void scrollsALongTicket();
    void scrollsABoard();
    void opensASavedTicket();
    void searchesSavedTickets();
    void answersEveryClick();
    void dragsACard();
    void dragsTheEdgeOfTheList();

private:
    void openWindow(TicketSource* source);
    void useBoard();
    template <typename Condition> double timeUntil(const QElapsedTimer& start, Condition isDone);
    // Draws everything that has to be drawn again and hands it to the system, like the end of a
    // normal frame does.
    void drawFrame() const
    {
        m_window->centralWidget()->repaint(0, 0, 1, 1);
    }
    // Scrolls down in steps like those of a wheel and times every frame.
    Times scroll(QScrollBar* bar, int step, int frames) const;
    TicketView* ticket() const
    {
        return m_window->findChild<TicketView*>();
    }
    TicketListPane* list() const
    {
        return m_window->findChild<TicketListPane*>();
    }
    QPushButton* button(const QString& name) const;
    void run(const QString& command) const;

    QTemporaryDir m_folder;
    std::unique_ptr<SavedSource> m_source;
    std::unique_ptr<FakeJira> m_jira;
    std::unique_ptr<JiraClient> m_client;
    std::unique_ptr<MainWindow> m_window;
};

void SpeedTest::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
    QDesktopServices::setUrlHandler(u"https"_s, this, "openLink");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QCoreApplication::setOrganizationName(u"Slantcut"_s);
    QCoreApplication::setApplicationName(u"Test"_s);
    QVERIFY(makeSavedTickets(m_folder.path(), ticketCount));

    // About 400 blocks of text, lists and tables.
    QFile samples(QStringLiteral(SLANTCUT_FIXTURES) + u"/jira/tickets.json"_s);
    QVERIFY(samples.open(QIODevice::ReadOnly));
    const QJsonObject json = QJsonDocument::fromJson(samples.readAll()).object();
    QJsonObject issue = json["issues"_L1][0].toObject();
    issue["names"_L1] = json["names"_L1];
    issue["schema"_L1] = json["schema"_L1];
    issue["key"_L1] = longTicket;
    QJsonObject fields = issue["fields"_L1].toObject();
    QJsonObject description = fields["description"_L1].toObject();
    const QJsonArray blocks = description["content"_L1].toArray();
    QJsonArray many;
    for (int i = 0; i < 400; ++i)
        many.append(blocks[i % blocks.size()]);
    description["content"_L1] = many;
    fields["description"_L1] = description;
    fields["reporter"_L1] = QJsonObject{{u"accountId"_s, u"person-0"_s}};
    issue["fields"_L1] = fields;
    TicketStore store(SavedSource::fileIn(m_folder.path()));
    QVERIFY(store.save({issue}));
}

void SpeedTest::init()
{
    QSettings().clear();
    m_source = std::make_unique<SavedSource>(SavedSource::fileIn(m_folder.path()));
    openWindow(m_source.get());
    QTRY_COMPARE(list()->tickets().size(), ticketCount + 1);
    QTRY_VERIFY(button(u"More details"_s));
}

void SpeedTest::cleanup()
{
    m_window.reset();
    m_source.reset();
    m_client.reset();
    m_jira.reset();
}

void SpeedTest::openWindow(TicketSource* source)
{
    m_window = std::make_unique<MainWindow>(source, QUrl(u"https://example.atlassian.net"_s));
    m_window->setTheme(MainWindow::Theme::Light);
    m_window->show();
    QVERIFY(QTest::qWaitForWindowExposed(m_window.get()));
}

// 500 tickets are the most a board shows.
void SpeedTest::useBoard()
{
    QFile samples(QStringLiteral(SLANTCUT_FIXTURES) + u"/jira/tickets.json"_s);
    QVERIFY(samples.open(QIODevice::ReadOnly));
    QJsonObject json = QJsonDocument::fromJson(samples.readAll()).object();
    const QJsonArray few = json["issues"_L1].toArray();
    QJsonArray many;
    for (int i = 0; i < 500; ++i) {
        QJsonObject issue = few[i % few.size()].toObject();
        issue["key"_L1] = u"PAY-%1"_s.arg(i + 1);
        many.append(issue);
    }
    json["issues"_L1] = many;
    m_jira = std::make_unique<FakeJira>();
    QVERIFY(m_jira->listen(QHostAddress::LocalHost));
    m_jira->setTickets(json);
    m_window.reset();
    m_client = std::make_unique<JiraClient>(m_jira->address(), "Basic dGVzdA==");
    openWindow(m_client.get());
    m_window->openPage(
        {.kind = Page::Kind::Board, .name = u"Board"_s, .space = {u"PAY"_s, u"Payments"_s}});
    QTRY_COMPARE(m_window->findChild<BoardView*>()->board().tickets.size(), 500);
    QTest::qWait(200);
}

QPushButton* SpeedTest::button(const QString& name) const
{
    for (QPushButton* candidate : m_window->findChildren<QPushButton*>()) {
        if (candidate->isVisible() && candidate->accessibleName() == name)
            return candidate;
    }
    return nullptr;
}

void SpeedTest::run(const QString& command) const
{
    for (QAction* action : m_window->actions()) {
        if (action->text() == command)
            action->trigger();
    }
}

template <typename Condition>
double SpeedTest::timeUntil(const QElapsedTimer& start, Condition isDone)
{
    // The waiting of Qt Test looks only every 10 ms, which is too coarse here.
    while (!isDone()) {
        if (start.elapsed() > 5000)
            return 5000;
        QCoreApplication::processEvents();
    }
    return since(start);
}

Times SpeedTest::scroll(QScrollBar* bar, int step, int frames) const
{
    QList<double> times;
    for (int i = 0; i < frames; ++i) {
        if (bar->value() + step > bar->maximum())
            bar->setValue(0);
        QCoreApplication::processEvents();
        const Frame frame;
        bar->setValue(bar->value() + step);
        drawFrame();
        times.append(frame.end(i));
    }
    return Times(times);
}

void SpeedTest::scrollsTheList()
{
    auto* view = list()->findChild<QListView*>();
    QCOMPARE_GT(view->verticalScrollBar()->maximum(), 500000);
    const auto roll = [&] { return scroll(view->verticalScrollBar(), 97, 1000); };
    QCOMPARE_GE(usualShare(SLANTCUT_FRAME_LIMIT, "Scrolling 10,000 tickets", roll), lowestShare());
}

void SpeedTest::scrollsALongTicket()
{
    m_window->openTicket(longTicket);
    auto* area = ticket()->findChild<QScrollArea*>();
    QTRY_COMPARE_GT(area->verticalScrollBar()->maximum(), 5000);
    QTest::qWait(200);
    const auto roll = [&] { return scroll(area->verticalScrollBar(), 97, 1000); };
    QCOMPARE_GE(usualShare(SLANTCUT_FRAME_LIMIT, "Scrolling a long ticket", roll), lowestShare());
}

void SpeedTest::scrollsABoard()
{
    useBoard();
    auto* area = m_window->findChild<BoardView*>()->findChild<QScrollArea*>();
    QCOMPARE_GT(area->verticalScrollBar()->maximum(), 5000);
    const auto roll = [&] { return scroll(area->verticalScrollBar(), 97, 1000); };
    QCOMPARE_GE(usualShare(SLANTCUT_FRAME_LIMIT, "Scrolling a board with 500 tickets", roll),
                lowestShare());
}

void SpeedTest::opensASavedTicket()
{
    auto* view = list()->findChild<QListView*>();
    PaintWatch paints;
    QList<double> times;
    for (int i = 0; i < 100; ++i) {
        // Spread over the whole list, so that nothing is left over from the ticket before.
        const QModelIndex index = view->model()->index(1 + i * 97, 0);
        view->scrollTo(index);
        QCoreApplication::processEvents();
        const QString title = index.data().toString();
        const int before = paints.count;
        QElapsedTimer start;
        start.start();
        QTest::mouseClick(view->viewport(), Qt::LeftButton, {}, view->visualRect(index).center());
        times.append(timeUntil(start, [&] {
            return paints.count > before &&
                   std::ranges::any_of(ticket()->findChildren<Label*>(), [&](Label* label) {
                       return label->isVisible() && label->text() == title;
                   });
        }));
        QCOMPARE(ticket()->key(), index.data(TicketListModel::KeyRole).toString());
    }
    const Times all(times);
    all.report("Opening a saved ticket");
    QCOMPARE_LT(all.share(0.5), 50);
}

void SpeedTest::searchesSavedTickets()
{
    run(u"Search"_s);
    auto* popup = m_window->findChild<Popup*>();
    auto* words = popup->findChild<QLineEdit*>();
    auto* results = popup->findChild<ChoiceList*>();
    PaintWatch paints;
    QList<double> times;
    // One ticket, many tickets, none, and words that are far apart.
    const QStringList searches{
        u"TEAM3-42"_s, u"refunds"_s,  u"nothing like this"_s, u"ireland export"_s,
        u"r"_s,        u"team11-9"_s, u"currency screens"_s,  u"split monthly"_s};
    for (int i = 0; i < 40; ++i) {
        const int before = paints.count;
        QElapsedTimer start;
        start.start();
        words->setText(searches[i % searches.size()]);
        times.append(timeUntil(start, [&] {
            return paints.count > before &&
                   (results->model()->rowCount() > 0 ||
                    std::ranges::any_of(popup->findChildren<Label*>(), [](const Label* label) {
                        return label->text() == u"No results";
                    }));
        }));
    }
    const Times all(times);
    all.report("Searching 10,000 saved tickets");
    QCOMPARE_LT(all.share(0.5), 50);

    // The same search in the file alone, which is where tickets outside the list come from.
    popup->close();
    TicketStore store(SavedSource::fileIn(m_folder.path()));
    QList<double> reads;
    for (int i = 0; i < 40; ++i) {
        QElapsedTimer start;
        start.start();
        store.find(TicketStore::matching(searches[i % searches.size()]), 50);
        reads.append(since(start));
    }
    const Times file(reads);
    file.report("Searching the file");
    QCOMPARE_LT(file.share(0.5), 50);
}

void SpeedTest::answersEveryClick()
{
    const auto closePopup = [this] {
        if (auto* popup = m_window->findChild<Popup*>())
            popup->close();
    };
    const auto press = [this](const QString& name) {
        QPushButton* target = button(name);
        if (target)
            QTest::mouseClick(target, Qt::LeftButton);
        return target != nullptr;
    };
    const QStringList names{u"Search issues"_s, u"Create"_s,     u"Filter by status"_s,
                            u"Reverse order"_s, u"Star issue"_s, u"More details"_s,
                            u"My issues"_s,     u"Inbox"_s,      u"Board"_s};
    for (const QString& name : names) {
        QList<double> times;
        for (int i = 0; i < 5; ++i) {
            QTRY_VERIFY2(button(name), qPrintable(name));
            QTest::qWait(50);
            PaintWatch paints;
            QElapsedTimer start;
            start.start();
            QVERIFY(press(name));
            times.append(timeUntil(start, [&] { return paints.count > 0; }));
            closePopup();
            if (name == u"Board")
                QVERIFY(press(u"Inbox"_s));
            else if (name == u"More details")
                QVERIFY(press(u"Hide details"_s));
            QCoreApplication::processEvents();
            QTRY_VERIFY(!m_window->findChild<Popup*>());
        }
        const Times all(times);
        all.report(qPrintable(u"Click on "_s + name));
        QVERIFY2(all.share(0.5) < 50, qPrintable(name));
    }
}

void SpeedTest::dragsACard()
{
    useBoard();
    auto* board = m_window->findChild<BoardView*>();
    QMimeData card;
    card.setData(u"application/x-slantcut-ticket"_s, "PAY-1");
    QList<QWidget*> lanes;
    for (QWidget* widget : board->findChildren<QWidget*>()) {
        if (widget->isVisible() && widget->accessibleName().endsWith(u" issues"))
            lanes.append(widget);
    }
    QCOMPARE(lanes.size(), 4);
    QList<double> times;
    for (int i = 0; i < 200; ++i) {
        QWidget* lane = lanes[i % 4];
        QElapsedTimer start;
        start.start();
        QDragEnterEvent enter(QPointF(5, 5), Qt::MoveAction, &card, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(lane, &enter);
        drawFrame();
        QDragLeaveEvent leave;
        QCoreApplication::sendEvent(lane, &leave);
        drawFrame();
        times.append(since(start) / 2);
    }
    const Times all(times);
    all.report("Dragging a card over the columns");
    QCOMPARE_GE(all.underLimit(8), 99);
}

void SpeedTest::dragsTheEdgeOfTheList()
{
    auto* edge = m_window->findChild<Edge*>();
    const auto drag = [&] {
        QList<double> times;
        const QPoint middle = edge->mapToParent(edge->rect().center());
        QTest::mousePress(edge, Qt::LeftButton, {}, edge->rect().center());
        for (int i = 0; i < 200; ++i) {
            const QPoint place = middle + QPoint(-(i < 100 ? i : 200 - i), 0);
            const Frame frame;
            QMouseEvent move(QEvent::MouseMove, edge->mapFromParent(place),
                             edge->parentWidget()->mapToGlobal(place), Qt::NoButton, Qt::LeftButton,
                             Qt::NoModifier);
            QCoreApplication::sendEvent(edge, &move);
            drawFrame();
            times.append(frame.end(i));
        }
        QTest::mouseRelease(edge, Qt::LeftButton);
        return Times(times);
    };
    // A screen that draws 60 pictures a second has 16.7 ms for each.
    QCOMPARE_GE(usualShare(16.7, "Dragging the edge of the list", drag), lowestShare());
    m_window->openTicket(longTicket);
    QTRY_COMPARE_GT(ticket()->findChild<QScrollArea*>()->verticalScrollBar()->maximum(), 5000);
    QTest::qWait(200);
    QCOMPARE_GE(usualShare(16.7, "Dragging the edge beside a long ticket", drag), lowestShare());
    // The words of a long ticket follow when the edge rests.
    const auto* area = ticket()->findChild<QScrollArea*>();
    QTRY_COMPARE(area->widget()->width(), area->width());
}

QTEST_MAIN(SpeedTest)
#include "speed_test.moc"
