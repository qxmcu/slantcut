#include "ui/main_window.h"

#include "api/jira_client.h"
#include "api/sample_source.h"
#include "ui/board_view.h"
#include "ui/browser_page.h"
#include "ui/onboarding_view.h"
#include "ui/popup.h"
#include "ui/rich_text_editor.h"
#include "ui/ticket_list_model.h"
#include "ui/ticket_list_pane.h"
#include "ui/ticket_view.h"
#include "ui/top_bar.h"

#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QDesktopServices>
#include <QMenu>
#include <QMenuBar>
#include <QSettings>
#include <QStyleHints>
#include <QTimer>

using namespace Qt::StringLiterals;

namespace
{
constexpr std::chrono::milliseconds searchPause(200);
// More than anyone reads. Typing another letter finds a ticket sooner than scrolling does.
constexpr qsizetype mostResults = 100;

// Other kinds of address could start programs on this computer.
bool isSafe(const QUrl& link)
{
    static const QStringList safe{u"https"_s, u"http"_s, u"mailto"_s};
    return link.isValid() && safe.contains(link.scheme());
}

// What the app remembers about the account. None of it is secret.
std::optional<Account> lastAccount()
{
    const QSettings settings;
    if (!settings.value("account/isSignedIn"_L1).toBool())
        return {};
    const Account account{settings.value("account/person"_L1).toString(),
                          settings.value("account/name"_L1).toString(),
                          settings.value("account/siteId"_L1).toString(),
                          settings.value("account/site"_L1).toUrl()};
    return account.siteId.isEmpty() ? std::nullopt : std::optional(account);
}

void remember(const Account& account, bool isSignedIn)
{
    QSettings settings;
    settings.setValue("account/isSignedIn"_L1, isSignedIn);
    settings.setValue("account/person"_L1, account.personId);
    settings.setValue("account/name"_L1, account.personName);
    settings.setValue("account/siteId"_L1, account.siteId);
    settings.setValue("account/site"_L1, account.site);
}

void removeStars()
{
    QSettings settings;
    settings.remove("starred"_L1);
    settings.remove("stars"_L1);
}
} // namespace

MainWindow::MainWindow(Session& session, std::unique_ptr<TicketSource> saved, const QUrl& savedSite)
    : MainWindow(&session, saved.get(), savedSite, nullptr)
{
    m_saved = std::move(saved);
    connectSession();
    // A sign-out that could not delete everything goes on until it did.
    if (QSettings().value("account/isLeaving"_L1).toBool()) {
        m_session->signOut();
    } else if (const std::optional<Account> account = lastAccount()) {
        m_session->restore(*account);
        showAccount(*account);
    }
}

MainWindow::MainWindow(TicketSource* source, const QUrl& site, QWidget* parent)
    : MainWindow(nullptr, source, site, parent)
{
}

MainWindow::MainWindow(Session* session, TicketSource* source, const QUrl& site, QWidget* parent)
    : QMainWindow(parent), m_source(nullptr), m_session(session), m_starsKey(u"starred"_s)
{
    theme::loadFonts();
    setWindowTitle(u"Slantcut"_s);
    setAccessibleName(u"Slantcut"_s);
    setMinimumSize(theme::smallestWidth, theme::smallestHeight);
    resize(theme::windowWidth, theme::windowHeight);
    m_content = new QWidget(this);
    m_content->installEventFilter(this);
    setCentralWidget(m_content);
    m_notice = new Notice(m_content);
    addActions();
    restoreLayout();
    if (source)
        showTickets(source, site);
    else
        showOnboarding();
}

MainWindow::~MainWindow()
{
    // The views use the source, so they go first.
    leaveTickets();
}

QAction* MainWindow::addCommand(const QString& name, const QKeySequence& keys,
                                std::function<void()> run, bool needsTickets)
{
    auto* action = new QAction(name, this);
    action->setShortcut(keys);
    connect(action, &QAction::triggered, this, std::move(run));
    addAction(action);
    m_commands.append({action, needsTickets});
    return action;
}

void MainWindow::addActions()
{
    QMenu* tickets = menuBar()->addMenu(tr("&Ticket"));
    QMenu* view = menuBar()->addMenu(tr("&View"));

    QAction* create = addCommand(tr("Create"), Qt::Key_C, [this] { showCreate(); });
    QAction* search =
        addCommand(tr("Search"), Qt::CTRL | Qt::Key_K, [this] { openSearchOrLink(); });
    search->setShortcuts({Qt::CTRL | Qt::Key_K, Qt::Key_Slash});
    QAction* next = addCommand(tr("Next ticket"), Qt::Key_J, [this] { m_list->move(1); });
    QAction* previous = addCommand(tr("Previous ticket"), Qt::Key_K, [this] { m_list->move(-1); });
    QAction* star = addCommand(tr("Star or unstar ticket"), Qt::Key_S, [this] { toggleStar(); });
    QAction* page = addCommand(tr("Open ticket in Jira"), {}, [this] {
        if (const QUrl address = m_ticket->address();
            !m_ticket->key().isEmpty() && !address.isEmpty())
            QDesktopServices::openUrl(address);
        else
            showNeedsJira(tr("Open ticket in Jira"), tr("Connect Jira to open this ticket."));
    });
    QAction* copy = addCommand(tr("Copy link to ticket"), {}, [this] {
        const QUrl address = m_ticket->address();
        if (m_ticket->key().isEmpty() || address.isEmpty()) {
            showNeedsJira(tr("Copy link to ticket"), tr("Connect Jira to copy a link to it."));
            return;
        }
        QGuiApplication::clipboard()->setText(address.toString());
        m_notice->show(tr("Link copied"));
    });
    tickets->addActions({create, search, next, previous, star, page, copy});

    QAction* sidebar = addCommand(tr("Show or hide navigation"), Qt::CTRL | Qt::Key_L,
                                  [this] { toggleSidebar(); });
    QAction* focus =
        addCommand(tr("Focus mode"), Qt::Key_F, [this] { setFocusMode(!m_isFocusMode); });
    QAction* update = addCommand(tr("Refresh"), QKeySequence::Refresh, [this] { refresh(); });
    view->addActions({sidebar, focus, update});
    // For people who do not drag with a mouse.
    view->addAction(addCommand(tr("Make ticket list wider"), {}, [this] {
        setListWidth(m_list->width() + theme::list::widthStep);
        saveListWidth();
    }));
    view->addAction(addCommand(tr("Make ticket list narrower"), {}, [this] {
        setListWidth(m_list->width() - theme::list::widthStep);
        saveListWidth();
    }));
    view->addAction(addCommand(tr("Reset ticket list width"), {}, [this] {
        setListWidth(0);
        saveListWidth();
    }));
    view->addSeparator();
    addCommand(tr("Sort by last update"), {},
               [this] { m_list->setSort(TicketListModel::UpdatedRole); });
    addCommand(tr("Sort by creation date"), {},
               [this] { m_list->setSort(TicketListModel::CreatedRole); });
    addCommand(tr("Sort by key"), {}, [this] { m_list->setSort(TicketListModel::NumberRole); });
    addCommand(tr("Settings"), {}, [this] { showSettings(); });

    m_themes = new QActionGroup(this);
    const std::pair<QString, Theme> themes[]{{tr("Use system theme"), Theme::System},
                                             {tr("Light theme"), Theme::Light},
                                             {tr("Dark theme"), Theme::Dark}};
    for (const auto& [name, theme] : themes) {
        QAction* choice = addCommand(name, {}, [this, theme] { setTheme(theme); }, false);
        choice->setCheckable(true);
        choice->setData(int(theme));
        m_themes->addAction(choice);
        view->addAction(choice);
    }
    // Leaves focus mode. Only while it is on, so that Escape keeps its meaning elsewhere.
    auto* leave = new QAction(this);
    leave->setShortcut(Qt::Key_Escape);
    leave->setObjectName(u"leaveFocusMode"_s);
    leave->setEnabled(false);
    connect(leave, &QAction::triggered, this, [this] { setFocusMode(false); });
    addAction(leave);

    // Where menus are part of the window, search holds the same commands.
    if (!menuBar()->isNativeMenuBar())
        menuBar()->hide();
}

void MainWindow::showOnboarding()
{
    leaveTickets();
    delete m_onboarding;
    for (const Command& command : std::as_const(m_commands))
        command.action->setEnabled(!command.needsTickets);
    m_onboarding = new OnboardingView(m_content);
    connect(m_onboarding, &OnboardingView::sampleClicked, this, &MainWindow::startSamples);
    if (m_session)
        connectOnboarding();
    m_onboarding->QWidget::show();
    arrange();
}

// Signing in and out

void MainWindow::connectOnboarding()
{
    connect(m_onboarding, &OnboardingView::connectClicked, this, &MainWindow::startSignIn);
    connect(m_onboarding, &OnboardingView::cancelClicked, this, [this] {
        m_session->cancelSignIn();
        m_onboarding->show(OnboardingView::State::Cancelled);
    });
    connect(m_onboarding, &OnboardingView::siteChosen, this, [this](int index) {
        m_onboarding->show(OnboardingView::State::Finishing);
        m_session->chooseSite(index);
    });
    connect(m_onboarding, &OnboardingView::openPageClicked, this, &MainWindow::openSignInPage);
    connect(m_onboarding, &OnboardingView::copyPageClicked, this, [this] {
        QGuiApplication::clipboard()->setText(m_signInPage.toString(QUrl::FullyEncoded));
        m_onboarding->show(OnboardingView::State::WaitingForBrowser);
        m_notice->show(tr("Address copied"));
    });
    connect(m_onboarding, &OnboardingView::approvalClicked, this,
            [this] { m_onboarding->show(OnboardingView::State::NeedsApproval); });
    connect(m_onboarding, &OnboardingView::copied, this,
            [this] { m_notice->show(tr("Message copied")); });
}

void MainWindow::connectSession()
{
    connect(m_session, &Session::browserNeeded, this, [this](const QUrl& page) {
        m_signInPage = page;
        openSignInPage();
    });
    connect(m_session, &Session::browserReturned, this, [this] {
        if (m_onboarding)
            m_onboarding->show(OnboardingView::State::Finishing);
    });
    connect(m_session, &Session::sitesFound, this, [this](const QStringList& sites) {
        if (!m_onboarding)
            return;
        m_onboarding->showSites(sites);
        comeToFront();
    });
    connect(m_session, &Session::signInFailed, this, &MainWindow::showSignInProblem);
    connect(m_session, &Session::signedIn, this, &MainWindow::finishSignIn);
    connect(m_session, &Session::notKept, this, [this] {
        showMessage(tr("Your sign-in could not be saved"),
                    tr("You can go on working. Your system did not let Slantcut save the renewed "
                       "sign-in, so you may have to sign in again after you close the app."));
    });
    connect(m_session, &Session::ended, this, &MainWindow::endSession);
    connect(m_session, &Session::signedOut, this, [this](bool isClean) {
        QSettings().setValue("account/isLeaving"_L1, !isClean);
        if (!isClean)
            showMessage(tr("Something is still on this computer"),
                        tr("You are signed out, but Slantcut could not delete all of its saved "
                           "data. It tries again the next time you open the app."));
    });
}

void MainWindow::startSignIn()
{
    m_signInPage.clear();
    m_onboarding->show(OnboardingView::State::WaitingForBrowser);
    m_session->signIn(browserPages());
}

void MainWindow::openSignInPage()
{
    if (m_onboarding && !m_signInPage.isEmpty() && !QDesktopServices::openUrl(m_signInPage))
        m_onboarding->show(OnboardingView::State::NoBrowser);
}

void MainWindow::showSignInProblem(SignInProblem problem)
{
    using State = OnboardingView::State;
    if (!m_onboarding)
        return;
    const auto stateFor = [](SignInProblem found) {
        switch (found) {
        case SignInProblem::Cancelled:
            return State::Cancelled;
        case SignInProblem::PortBusy:
            return State::PortBusy;
        case SignInProblem::Offline:
            return State::Offline;
        case SignInProblem::TookTooLong:
            return State::TookTooLong;
        case SignInProblem::NoAccess:
            return State::NoAccess;
        case SignInProblem::NeedsApproval:
            return State::NeedsApproval;
        case SignInProblem::WrongClock:
            return State::WrongClock;
        case SignInProblem::ServerDown:
            return State::ServerDown;
        case SignInProblem::Failed:
            break;
        }
        return State::Failed;
    };
    // Someone who is reading how to ask an admin has not stopped needing that.
    if (problem == SignInProblem::TookTooLong && m_onboarding->state() == State::NeedsApproval)
        return;
    m_onboarding->show(stateFor(problem));
    comeToFront();
}

void MainWindow::comeToFront()
{
    if (isMinimized())
        showNormal();
    raise();
    activateWindow();
    // Some systems do not let an app come forward by itself. This makes its icon ask for it.
    QApplication::alert(this);
}

void MainWindow::finishSignIn(const Account& account, Session::Kept kept)
{
    const QString before = QSettings().value("account/person"_L1).toString();
    if (!before.isEmpty() && before != account.personId)
        removeStars();
    remember(account, kept == Session::Kept::Yes);
    // The new sign-in took the place of the one that could not be deleted. Finishing that sign-out
    // at the next start would end this one.
    if (kept == Session::Kept::Yes)
        QSettings().remove("account/isLeaving"_L1);
    showAccount(account);
    comeToFront();
    if (kept == Session::Kept::NoStore)
        showMessage(tr("You stay signed in until you close Slantcut"),
                    tr("This computer has no safe place for your sign-in, so Slantcut does not "
                       "save it. To stay signed in, install GNOME Keyring or KWallet, then sign "
                       "in again."));
    else if (kept == Session::Kept::Refused)
        showMessage(tr("You stay signed in until you close Slantcut"),
                    tr("Your system did not let Slantcut save your sign-in. To stay signed in, "
                       "sign out, sign in again and allow it when the system asks."));
}

void MainWindow::showAccount(const Account& account)
{
    leaveTickets();
    m_needsSignIn = false;
    m_starsKey = u"stars/"_s + account.siteId;
    m_jira = std::make_unique<JiraClient>(
        m_session->api(account), [session = m_session](const QByteArray& refused, QObject* receiver,
                                                       const JiraClient::Permit& done) {
            session->authorize(refused, receiver, [done](const Session::Permit& permit) {
                done(permit.error, permit.authorization);
            });
        });
    showTickets(m_jira.get(), account.site);
}

void MainWindow::endSession()
{
    // The account stays known, so that its stars are still here after signing in again.
    QSettings().setValue("account/isSignedIn"_L1, false);
    m_needsSignIn = true;
    comeToFront();
    if (m_ticket && m_ticket->isEditing()) {
        showMessage(tr("Sign in again"),
                    tr("Jira ended your sign-in. Your comment is still here. Copy it first, then "
                       "open Settings and choose Sign in again."));
        return;
    }
    showOnboarding();
    m_onboarding->show(OnboardingView::State::SignInAgain);
}

void MainWindow::askToSignOut()
{
    if (m_ticket->isEditing()) {
        m_notice->show(tr("Save or cancel your comment before you sign out."));
        return;
    }
    auto* popup = new Popup(tr("Sign out"), m_content);
    popup->addTitle(tr("Sign out of %1?").arg(m_site.host()));
    popup->addText(tr("This removes your sign-in, saved tickets and stars from this computer. "
                      "Nothing changes in Jira, but your stars cannot be brought back."));
    Button* leave = Button::primary(tr("Sign out"), {}, popup);
    Button* cancel = Button::plain(tr("Cancel"), popup);
    popup->addButtons({leave, cancel});
    connect(cancel, &Button::clicked, popup, &Popup::close);
    connect(leave, &Button::clicked, popup, [this, popup] {
        popup->close();
        // Not from inside a view that is about to be deleted.
        QTimer::singleShot(0, this, &MainWindow::signOut);
    });
    open(popup, cancel);
}

void MainWindow::signOut()
{
    showOnboarding();
    removeStars();
    QSettings settings;
    settings.remove("account"_L1);
    // Stays set until everything is gone, also when the app closes before that.
    settings.setValue("account/isLeaving"_L1, true);
    m_session->signOut();
}

void MainWindow::showMessage(const QString& title, const QString& text)
{
    auto* popup = new Popup(title, m_content);
    popup->addTitle(title);
    popup->addText(text);
    Button* close = Button::primary(tr("OK"), {}, popup);
    popup->addButtons({close});
    connect(close, &Button::clicked, popup, &Popup::close);
    open(popup, close);
}

void MainWindow::startSamples()
{
    // An answer from the browser must not replace the samples.
    if (m_session)
        m_session->cancelSignIn();
    m_samples = std::make_unique<SampleSource>();
    showTickets(m_samples.get(), {});
}

void MainWindow::leaveTickets()
{
    m_replies.reset();
    delete m_popup;
    for (QWidget* view : std::initializer_list<QWidget*>{m_navigation, m_topBar, m_list, m_ticket,
                                                         m_listEdge, m_board})
        delete view;
    m_navigation = nullptr;
    m_topBar = nullptr;
    m_list = nullptr;
    m_ticket = nullptr;
    m_listEdge = nullptr;
    m_board = nullptr;
    m_source = nullptr;
    m_samples.reset();
    m_saved.reset();
    m_jira.reset();
    m_starsKey = u"starred"_s;
}

void MainWindow::showTickets(TicketSource* source, const QUrl& site)
{
    if (m_onboarding) {
        m_onboarding->hide();
        std::exchange(m_onboarding, nullptr)->deleteLater();
    }
    m_source = source;
    m_replies = std::make_unique<QObject>();
    m_site = site;
    // Sample keys could be the same as real ones, so their stars are not kept.
    m_starred = m_samples ? QStringList() : QSettings().value(m_starsKey).toStringList();
    m_navigation = new NavigationPane(m_content);
    m_topBar = new TopBar(m_content);
    m_list = new TicketListPane(m_content);
    m_ticket = new TicketView(*source, site, m_content);
    m_listEdge = new Edge(m_content);
    m_board = new BoardView(*source, m_content);
    for (const Command& command : std::as_const(m_commands))
        command.action->setEnabled(true);
    connectTickets();

    // Asked for first, because the tickets are what the user waits for.
    openPage(NavigationPane::inbox());
    m_list->focusList();
    m_source->fetchSpaces(m_replies.get(), [this](const SpacesReply& reply) {
        if (reply.error)
            return;
        m_navigation->setSpaces(reply.spaces);
        updatePlace();
    });
    m_source->fetchFilters(m_replies.get(), [this](const FiltersReply& reply) {
        if (!reply.error)
            m_navigation->setFilters(reply.filters);
    });
    m_source->fetchPerson(m_replies.get(), [this](const PersonReply& reply) {
        if (!reply.error)
            m_navigation->setPerson(reply.name);
    });
}

void MainWindow::connectTickets()
{
    connect(m_navigation, &NavigationPane::pageChosen, this, &MainWindow::openPage);
    connect(m_navigation, &NavigationPane::profileClicked, this, &MainWindow::showSettings);
    connect(m_navigation, &NavigationPane::themeClicked, this,
            [this] { setTheme(theme::isDark() ? Theme::Light : Theme::Dark); });
    connect(m_topBar, &TopBar::sidebarClicked, this, &MainWindow::toggleSidebar);
    connect(m_topBar, &TopBar::searchClicked, this, &MainWindow::showSearch);
    connect(m_topBar, &TopBar::createClicked, this, [this] { showCreate(); });
    connect(m_list, &TicketListPane::ticketChosen, this, [this](const QString& key) {
        if (m_ticket->isEditing() && key != m_ticket->key()) {
            m_notice->show(tr("Save or cancel your comment to open another ticket."));
            return;
        }
        m_ticket->setStarred(m_starred.contains(key));
        m_ticket->open(key);
    });
    connect(m_listEdge, &Edge::dragged, this,
            [this](int x) { setListWidth(x - m_list->geometry().left() + 1); });
    connect(m_listEdge, &Edge::released, this, &MainWindow::saveListWidth);
    connect(m_listEdge, &Edge::doubleClicked, this, [this] {
        setListWidth(0);
        saveListWidth();
    });
    connect(m_list, &TicketListPane::retryClicked, this, &MainWindow::refresh);
    connect(m_list, &TicketListPane::filterClicked, this, &MainWindow::showFilter);
    connect(m_ticket, &TicketView::starClicked, this, &MainWindow::toggleStar);
    connect(m_ticket, &TicketView::focusModeClicked, this,
            [this] { setFocusMode(!m_isFocusMode); });
    connect(m_ticket, &TicketView::fieldClicked, this, &MainWindow::showField);
    connect(m_ticket, &TicketView::entriesRequested, this, &MainWindow::showEntries);
    connect(m_ticket, &TicketView::changed, this, &MainWindow::refresh);
    connect(m_ticket, &TicketView::linkActivated, this, [](const QUrl& link) {
        if (isSafe(link))
            QDesktopServices::openUrl(link);
    });
    connect(m_board, &BoardView::ticketChosen, this, &MainWindow::openTicket);
    connect(m_board, &BoardView::createClicked, this, &MainWindow::showCreate);
    connect(m_board, &BoardView::changed, this, &MainWindow::refresh);
    connect(m_board, &BoardView::openInJiraClicked, this, [this] { openJiraPage(m_page); });
    connect(m_board, &BoardView::failed, this, [this](const JiraError& error) {
        m_notice->show(tr("Not updated. %1").arg(error.message));
    });
}

void MainWindow::openPage(const Page& page)
{
    if (page.kind == Page::Kind::Backlog || page.kind == Page::Kind::Reports) {
        openJiraPage(page);
        return;
    }
    if (m_ticket->isEditing()) {
        m_notice->show(tr("Save or cancel your comment to open another ticket."));
        return;
    }
    m_page = page;
    m_isSidebarOpen = false;
    if (m_isFocusMode)
        setFocusMode(false);
    m_navigation->setCurrent(page);
    const bool isBoard = page.kind == Page::Kind::Board;
    const QWidget* focused = focusWidget();
    // Otherwise hiding the list would move the focus to whatever comes next.
    const bool losesFocus =
        focused && (m_list->isAncestorOf(focused) || m_ticket->isAncestorOf(focused));
    m_board->setVisible(isBoard);
    if (isBoard && losesFocus)
        m_board->setFocus(Qt::OtherFocusReason);
    m_list->setVisible(!isBoard);
    m_ticket->setVisible(!isBoard);
    arrange();
    if (isBoard) {
        ++m_request;
        updatePlace();
        m_board->open(page.space);
        return;
    }
    if (page.kind == Page::Kind::Starred)
        m_list->setEmptyText(
            tr("No starred tickets"),
            tr("Star a ticket to keep it here. Stars are saved on this computer."));
    else
        m_list->setEmptyText(tr("No tickets here"),
                             tr("Tickets show up here when they match this list in Jira."));
    m_ticket->close();
    m_list->showLoading(page.name);
    updatePlace();
    loadList();
}

void MainWindow::openTicket(const QString& key)
{
    if (m_ticket->isEditing()) {
        m_notice->show(tr("Save or cancel your comment to open another ticket."));
        return;
    }
    if (m_page.kind != Page::Kind::Board && m_list->select(key))
        return;
    m_wantedTicket = key;
    openPage(NavigationPane::inbox());
}

void MainWindow::refresh()
{
    if (!m_source)
        return;
    if (!m_ticket->isEditing())
        m_ticket->reload();
    if (m_page.kind == Page::Kind::Board)
        m_board->refresh();
    else
        loadList();
}

void MainWindow::loadList()
{
    TicketQuery query;
    switch (m_page.kind) {
    case Page::Kind::Starred:
        query = {.kind = TicketQuery::Kind::Starred, .starred = m_starred};
        break;
    case Page::Kind::MyIssues:
        query.kind = TicketQuery::Kind::MyIssues;
        break;
    case Page::Kind::Space:
        query = {.kind = TicketQuery::Kind::Space, .value = m_page.space.key};
        break;
    case Page::Kind::Filter:
        query = {.kind = TicketQuery::Kind::Filter, .value = m_page.jql};
        break;
    default:
        break;
    }
    const bool isInbox = m_page.kind == Page::Kind::Inbox;
    m_source->fetchTickets(query, m_replies.get(),
                           [this, isInbox, request = ++m_request](const TicketListReply& reply) {
                               if (request != m_request)
                                   return;
                               // A refresh must not make the list shorter for a moment.
                               if (reply.isPartial && !m_list->tickets().isEmpty())
                                   return;
                               const QString wanted = std::exchange(m_wantedTicket, {});
                               if (!reply.error) {
                                   const QSignalBlocker quiet(wanted.isEmpty() ? nullptr : m_list);
                                   m_list->showTickets(reply.tickets, reply.hasMore);
                                   // The open ticket can be further down than the tickets that came
                                   // first.
                                   if (wanted.isEmpty() && m_list->currentKey().isEmpty()) {
                                       const QSignalBlocker isOpenAlready(m_list);
                                       m_list->select(m_ticket->key());
                                   }
                                   if (isInbox)
                                       m_navigation->setInboxCount(
                                           QString::number(reply.tickets.size()) +
                                           (reply.hasMore ? u"+"_s : QString()));
                               } else if (!m_list->tickets().isEmpty()) {
                                   // Old tickets are more useful than an empty list.
                                   m_notice->show(tr("Not updated. %1").arg(reply.error.message));
                               } else {
                                   m_list->showError(reply.error);
                               }
                               if (!wanted.isEmpty()) {
                                   // A ticket from the board or search may not be in the list.
                                   if (!m_list->select(wanted))
                                       m_list->selectNone();
                                   m_ticket->setStarred(m_starred.contains(wanted));
                                   m_ticket->open(wanted);
                               }
                               updatePlace();
                           });
}

QString MainWindow::jiraPath(const Page& page, int board)
{
    // Spaces managed by their team have other addresses.
    const QString start = (page.space.isTeamManaged ? u"/jira/software/projects/%1"_s
                                                    : u"/jira/software/c/projects/%1"_s)
                              .arg(page.space.key);
    if (board == 0)
        return u"/browse/"_s + page.space.key;
    const QString end = page.kind == Page::Kind::Backlog   ? u"/backlog"_s
                        : page.kind == Page::Kind::Reports ? u"/reports"_s
                                                           : QString();
    return start + u"/boards/%1"_s.arg(board) + end;
}

void MainWindow::openJiraPage(const Page& page)
{
    if (m_site.isEmpty()) {
        showNeedsJira(page.name, tr("Connect Jira to open %1.").arg(page.name));
        return;
    }
    m_notice->show(tr("Opening %1 in Jira").arg(page.name));
    // The address holds the number of the board.
    m_source->fetchBoardId(page.space.key, m_replies.get(),
                           [this, page](int id) { openInJira(jiraPath(page, id)); });
}

void MainWindow::openInJira(const QString& path) const
{
    QUrl page = m_site;
    page.setPath(path);
    // Starting a browser holds the app up, so the answer to the click is drawn first.
    m_notice->repaint();
    QDesktopServices::openUrl(page);
}

void MainWindow::toggleStar()
{
    const QString key = m_ticket->key();
    if (key.isEmpty())
        return;
    if (!m_starred.removeOne(key))
        m_starred.prepend(key);
    if (!m_samples)
        QSettings().setValue(m_starsKey, m_starred);
    m_ticket->setStarred(m_starred.contains(key));
    if (m_page.kind == Page::Kind::Starred)
        loadList();
}

void MainWindow::toggleSidebar()
{
    if (isCompact())
        m_isSidebarOpen = !m_isSidebarOpen;
    else
        m_isSidebarHidden = !m_isSidebarHidden;
    arrange();
}

void MainWindow::setFocusMode(bool on)
{
    if (m_page.kind == Page::Kind::Board && on)
        return;
    m_isFocusMode = on;
    findChild<QAction*>(u"leaveFocusMode"_s)->setEnabled(on);
    arrange();
    // The list held the focus and is gone now.
    if (on)
        m_ticket->focusPage();
    else
        m_list->focusList();
}

// Popups

void MainWindow::open(Popup* popup, QWidget* focus)
{
    if (m_popup)
        m_popup->close();
    m_popup = popup;
    for (const Command& command : std::as_const(m_commands))
        command.action->setEnabled(false);
    connect(popup, &Popup::closed, this, [this] {
        for (const Command& command : std::as_const(m_commands))
            command.action->setEnabled(m_source || !command.needsTickets);
    });
    popup->open(focus);
}

void MainWindow::openSearchOrLink()
{
    const auto* editor = qobject_cast<RichTextEditor*>(focusWidget());
    if (editor && !editor->isReadOnly() && editor->textCursor().hasSelection())
        showLink();
    else
        showSearch();
}

void MainWindow::showLink()
{
    auto* editor = static_cast<RichTextEditor*>(focusWidget());
    const QString now = editor->linkAtSelection();
    auto* popup = new Popup(tr("Add link"), m_content);
    popup->addTitle(now.isEmpty() ? tr("Add link") : tr("Change link"));
    TextInput* input = popup->addInput(tr("Web address"));
    input->setText(now);
    Label* problem = popup->addText({});
    problem->setColor(&theme::Colors::red);
    Button* add = Button::primary(now.isEmpty() ? tr("Add link") : tr("Save"), {}, popup);
    QList<Button*> buttons{add};
    if (!now.isEmpty()) {
        Button* remove = Button::plain(tr("Remove link"), popup);
        connect(remove, &Button::clicked, popup, [popup, editor] {
            editor->setLink({});
            popup->close();
        });
        buttons.append(remove);
    }
    popup->addButtons(buttons);
    const auto save = [=] {
        QString address = input->text().trimmed();
        if (!address.isEmpty() && !address.contains(u':'))
            address = u"https://"_s + address;
        const QUrl link(address, QUrl::StrictMode);
        const bool hasPlace = !link.host().isEmpty() || link.scheme() == u"mailto";
        if (!isSafe(link) || !hasPlace) {
            problem->setText(tr("This is not a web address. It should look like example.com."));
            popup->arrange();
            input->setFocus();
            return;
        }
        editor->setLink(link.toString(QUrl::FullyEncoded));
        popup->close();
    };
    connect(add, &Button::clicked, popup, save);
    connect(input, &QLineEdit::returnPressed, popup, save);
    open(popup, input);
}

void MainWindow::showSearch()
{
    auto* popup = new Popup(tr("Search"), m_content);
    TextInput* input = popup->addInput(tr("Search by title or issue ID\u2026"));
    input->setAccessibleName(tr("Search"));
    Label* message = popup->addText({});
    ChoiceList* results = popup->addChoices(tr("Results"));

    struct Results {
        QList<TicketSummary> tickets;
        QList<QAction*> commands;
        int request = 0;
        bool isSearching = false;
        QString problem;
    };
    auto found = std::make_shared<Results>();
    const auto show = [=] {
        QStringList rows;
        for (const TicketSummary& ticket : std::as_const(found->tickets))
            rows.append(ticket.key + u" \u00b7 "_s + ticket.title);
        for (const QAction* command : std::as_const(found->commands))
            rows.append(command->text());
        results->setChoices(rows);
        message->setText(!found->problem.isEmpty()              ? found->problem
                         : rows.isEmpty() && found->isSearching ? tr("Searching")
                         : rows.isEmpty()                       ? tr("No results")
                                                                : QString());
        popup->arrange();
    };
    const auto search = [=, this] {
        const QString words = input->text().trimmed();
        found->commands.clear();
        // One or two letters would match almost every command.
        for (const Command& command : std::as_const(m_commands)) {
            if (words.size() > 2 && command.action->text().contains(words, Qt::CaseInsensitive))
                found->commands.append(command.action);
        }
        // Tickets that are already here show at once. The rest follow from Jira.
        found->tickets.clear();
        for (const TicketSummary& ticket : m_list->tickets()) {
            if (found->tickets.size() == mostResults)
                break;
            if ((ticket.key + u' ' + ticket.title).contains(words, Qt::CaseInsensitive))
                found->tickets.append(ticket);
        }
        found->isSearching = !words.isEmpty();
        found->problem.clear();
        ++found->request;
        show();
    };
    auto* pause = new QTimer(popup);
    pause->setSingleShot(true);
    pause->setInterval(m_source->isOnThisComputer() ? std::chrono::milliseconds(0) : searchPause);
    connect(input, &QLineEdit::textChanged, popup, [=] {
        search();
        pause->start();
    });
    connect(pause, &QTimer::timeout, popup, [=, this] {
        const QString words = input->text().trimmed();
        if (words.isEmpty())
            return;
        m_source->fetchTickets({.kind = TicketQuery::Kind::Search, .value = words}, popup,
                               [=, request = found->request](const TicketListReply& reply) {
                                   if (request != found->request)
                                       return;
                                   found->isSearching = reply.isPartial;
                                   if (reply.error)
                                       found->problem = reply.error.message;
                                   for (const TicketSummary& ticket : reply.tickets) {
                                       if (found->tickets.size() == mostResults)
                                           break;
                                       if (std::ranges::none_of(found->tickets, [&](const auto& t) {
                                               return t.key == ticket.key;
                                           }))
                                           found->tickets.append(ticket);
                                   }
                                   show();
                               });
    });
    const auto choose = [=, this](int row) {
        const QList<TicketSummary> tickets = found->tickets;
        const QList<QAction*> commands = found->commands;
        popup->close();
        if (row < 0)
            return;
        if (row < tickets.size())
            openTicket(tickets[row].key);
        else if (row - tickets.size() < commands.size())
            commands[row - tickets.size()]->trigger();
    };
    connect(results, &ChoiceList::chosen, popup, choose);
    connect(input, &QLineEdit::returnPressed, popup, [=] {
        if (results->currentIndex().isValid())
            choose(results->currentIndex().row());
    });
    // The arrow keys move through the results while the words keep the focus.
    for (const auto& [key, step] : {std::pair(Qt::Key_Down, 1), std::pair(Qt::Key_Up, -1)}) {
        auto* move = new QAction(popup);
        move->setShortcut(key);
        move->setShortcutContext(Qt::WidgetShortcut);
        connect(move, &QAction::triggered, results, [results, step] { results->move(step); });
        input->addAction(move);
    }
    search();
    open(popup, input);
}

void MainWindow::showCreate(const QString& status)
{
    if (!m_source->editing()) {
        m_notice->show(tr("Opening Jira to create an issue"));
        openInJira(u"/secure/CreateIssue.jspa"_s);
        return;
    }
    auto* popup = new Popup(tr("Create issue"), m_content);
    popup->addTitle(tr("Create issue"));
    TextInput* input = popup->addInput(tr("Issue title"));
    Button* create = Button::primary(tr("Create"), {}, popup);
    popup->addButtons({create});
    const auto save = [=, this] {
        const QString title = input->text().trimmed();
        if (title.isEmpty()) {
            input->setFocus();
            return;
        }
        const QString key = m_source->editing()->create(title, status);
        popup->close();
        if (m_page.kind == Page::Kind::Board)
            refresh();
        else
            openCreated(key);
    };
    connect(create, &Button::clicked, popup, save);
    connect(input, &QLineEdit::returnPressed, popup, save);
    open(popup, input);
}

void MainWindow::openCreated(const QString& key)
{
    m_wantedTicket = key;
    openPage(NavigationPane::inbox());
}

void MainWindow::showFilter()
{
    const QStringList statuses = m_list->statuses();
    auto* popup = new Popup(tr("Filter by status"), m_content);
    ChoiceList* choices = popup->addChoices(tr("Filter by status"));
    const qsizetype now = statuses.indexOf(m_list->status());
    choices->setChoices(statuses + QStringList{tr("All statuses")},
                        int(now < 0 ? statuses.size() : now));
    connect(choices, &ChoiceList::chosen, popup, [=, this](int row) {
        popup->close();
        m_list->setStatus(statuses.value(row));
    });
    open(popup, choices);
}

void MainWindow::showField(TicketEditing::Field field, const QString& current)
{
    TicketEditing* editing = m_source->editing();
    const QStringList values = editing->choices(field);
    const QString name = field == TicketEditing::Field::Status     ? tr("Status")
                         : field == TicketEditing::Field::Assignee ? tr("Assignee")
                                                                   : tr("Priority");
    auto* popup = new Popup(name, m_content);
    ChoiceList* choices = popup->addChoices(name);
    choices->setChoices(values, int(values.indexOf(current)));
    connect(choices, &ChoiceList::chosen, popup, [=, this, key = m_ticket->key()](int row) {
        popup->close();
        editing->change(key, field, values.value(row));
        refresh();
    });
    open(popup, choices);
}

void MainWindow::showSettings()
{
    auto* popup = new Popup(tr("Settings"), m_content);
    popup->addTitle(tr("Settings"));
    popup->addText(m_site.isEmpty()
                       ? tr("You are looking at sample tickets. Changes are gone when you "
                            "close the app.")
                       : tr("Connected to %1").arg(m_site.host()));
    ChoiceList* choices = popup->addChoices(tr("Settings"));
    QStringList rows;
    for (const QAction* theme : m_themes->actions())
        rows.append(theme->text());
    const int themes = int(rows.size());
    if (m_needsSignIn)
        rows.append(tr("Sign in again"));
    else if (m_jira)
        rows.append(tr("Sign out"));
    else
        rows.append(tr("Connect Jira"));
    choices->setChoices(rows, int(m_themes->actions().indexOf(m_themes->checkedAction())));
    connect(choices, &ChoiceList::chosen, popup, [=, this](int row) {
        popup->close();
        if (row < themes)
            setTheme(Theme(row));
        else if (m_jira && !m_needsSignIn)
            askToSignOut();
        else
            // Not from inside a view that is about to be deleted.
            QTimer::singleShot(0, this, &MainWindow::showOnboarding);
    });
    open(popup, choices);
}

void MainWindow::showEntries(const QString& title,
                             const QList<std::pair<QString, QString>>& entries, bool hasMore)
{
    auto* popup = new Popup(title, m_content);
    popup->addTitle(title);
    if (entries.isEmpty())
        popup->addText(tr("Nothing here yet"));
    auto* rows = new QWidget;
    QList<Label*> labels;
    for (const auto& [who, what] : entries) {
        auto* head = new Label(theme::text::meta, &theme::Colors::muted, rows);
        head->setText(who);
        auto* words = new Label(theme::text::normal, &theme::Colors::text, rows);
        words->setWrapped(theme::paragraphLine);
        words->setText(what);
        labels.append({head, words});
    }
    popup->addScroll(rows, [labels](qreal width) {
        qreal y = 0;
        for (qsizetype i = 0; i < labels.size(); ++i) {
            const qreal high = labels[i]->naturalHeight(width);
            labels[i]->place({0, y, width, high});
            y += high + (i % 2 ? theme::page::commentBottom : theme::page::commentTextMargin);
        }
        return y;
    });
    Button* close = Button::plain(tr("Close"), popup);
    close->look().line = &theme::Colors::line;
    connect(close, &Button::clicked, popup, &Popup::close);
    QList<Button*> buttons{close};
    if (hasMore) {
        Button* more = Button::plain(tr("See all in Jira"), popup);
        connect(more, &Button::clicked, this,
                [address = m_ticket->address()] { QDesktopServices::openUrl(address); });
        buttons.append(more);
    }
    popup->addButtons(buttons);
    open(popup, close);
}

void MainWindow::showNeedsJira(const QString& name, const QString& text)
{
    auto* popup = new Popup(name, m_content);
    popup->addTitle(name);
    popup->addText(text);
    Button* connectJira = Button::primary(tr("Connect Jira"), {}, popup);
    Button* close = Button::plain(tr("Close"), popup);
    popup->addButtons({connectJira, close});
    connect(close, &Button::clicked, popup, &Popup::close);
    connect(connectJira, &Button::clicked, popup, [this, popup] {
        popup->close();
        QTimer::singleShot(0, this, &MainWindow::showOnboarding);
    });
    open(popup, connectJira);
}

// Layout and theme

bool MainWindow::isCompact() const
{
    return width() <= theme::compactWidth;
}

int MainWindow::listWidth(int room) const
{
    if (m_listWidth == 0)
        return std::clamp(qRound(m_content->width() * theme::list::widthShare),
                          theme::list::smallestWidth, theme::list::largestWidth);
    // A small window makes the list narrower for now. The width the user chose is kept.
    return std::clamp(m_listWidth, theme::list::narrowestDragged,
                      std::max(theme::list::narrowestDragged, room - theme::page::smallestWidth));
}

void MainWindow::setListWidth(int width)
{
    // The list does not hold a page that is hidden.
    if (m_list->isHidden())
        return;
    m_listWidth = width;
    if (width != 0)
        m_listWidth = listWidth(m_topBar->width());
    arrange();
}

void MainWindow::saveListWidth()
{
    QSettings().setValue("listWidth"_L1, m_listWidth);
}

void MainWindow::arrange()
{
    const QSize room = m_content->size();
    if (m_onboarding)
        m_onboarding->setGeometry(QRect(QPoint(), room));
    if (!m_navigation)
        return;
    const int narrow = width() <= theme::narrowWidth ? theme::nav::narrowWidth : theme::nav::width;
    const bool showsSidebar = isCompact() ? m_isSidebarOpen : !m_isSidebarHidden && !m_isFocusMode;
    m_navigation->setVisible(showsSidebar);
    m_navigation->setGeometry(0, 0, narrow, room.height());
    // On a small window it lies over the page instead of pushing it aside.
    const int left = showsSidebar && !isCompact() ? narrow : 0;
    const int top = theme::bar::height;
    m_topBar->setGeometry(left, 0, room.width() - left, top);
    const QRect page(left, top, room.width() - left, room.height() - top);
    m_board->setGeometry(page);
    const bool isBoard = m_page.kind == Page::Kind::Board;
    m_list->setVisible(!isBoard && !m_isFocusMode);
    const int list = m_isFocusMode ? 0 : listWidth(page.width());
    m_list->setGeometry(left, top, list, page.height());
    m_ticket->setGeometry(left + list, top, page.width() - list, page.height());
    m_listEdge->setVisible(!isBoard && !m_isFocusMode);
    m_listEdge->setGeometry(left + list - theme::list::edgeWidth / 2 - 1, top,
                            theme::list::edgeWidth, page.height());
    m_listEdge->raise();
    if (isCompact())
        m_navigation->raise();
    if (m_popup)
        m_popup->raise();
    m_notice->raise();
}

void MainWindow::updatePlace()
{
    QString space = m_page.space.name;
    if (space.isEmpty() && !m_list->tickets().isEmpty()) {
        // A list can hold tickets of many spaces. The name shows when it is always the same.
        const QList<TicketSummary>& tickets = m_list->tickets();
        space = tickets.first().space;
        if (std::ranges::any_of(tickets, [&](const auto& ticket) { return ticket.space != space; }))
            space.clear();
    }
    m_topBar->setPlace(m_page.kind == Page::Kind::Space ? QString() : space, m_page.name);
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_content && event->type() == QEvent::Resize)
        arrange();
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::setTheme(Theme theme)
{
    m_themes->actions().at(int(theme))->setChecked(true);
    QGuiApplication::styleHints()->setColorScheme(theme == Theme::Light ? Qt::ColorScheme::Light
                                                  : theme == Theme::Dark
                                                      ? Qt::ColorScheme::Dark
                                                      : Qt::ColorScheme::Unknown);
    applyColors();
}

void MainWindow::applyColors()
{
    // A manual choice wins, because some systems report no colour scheme of their own.
    const int choice = m_themes->checkedAction() ? m_themes->checkedAction()->data().toInt() : 0;
    const bool dark = Theme(choice) == Theme::Dark ||
                      (Theme(choice) == Theme::System &&
                       QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark);
    // The system reports back every change made here. Drawing everything again would flicker.
    if (m_hasColors && dark == theme::isDark())
        return;
    m_hasColors = true;
    theme::setDark(dark);
    theme::apply(*qApp);
    if (m_ticket) {
        m_ticket->updateColors();
        m_navigation->updateThemeButton();
    }
}

bool MainWindow::startsWithAccount()
{
    return lastAccount() || QSettings().value("account/isLeaving"_L1).toBool();
}

QSize MainWindow::firstSize(const QSize& screen)
{
    return QSize(theme::windowWidth, theme::windowHeight).boundedTo(screen * theme::screenShare);
}

void MainWindow::restoreLayout()
{
    const QSettings settings;
    restoreGeometry(settings.value("window"_L1).toByteArray());
    m_isSidebarHidden = settings.value("sidebarHidden"_L1, false).toBool();
    m_listWidth = std::max(0, settings.value("listWidth"_L1, 0).toInt());
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this,
            &MainWindow::applyColors);
    setTheme(Theme(std::clamp(settings.value("theme"_L1, 0).toInt(), 0, 2)));
}

void MainWindow::closeEvent(QCloseEvent* event)
{
    QSettings settings;
    settings.setValue("window"_L1, saveGeometry());
    settings.setValue("sidebarHidden"_L1, m_isSidebarHidden);
    settings.setValue("theme"_L1, m_themes->checkedAction()->data().toInt());
    QMainWindow::closeEvent(event);
}
