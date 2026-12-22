#include "ui/main_window.h"

#include "ui/command_menu.h"
#include "ui/navigation_pane.h"
#include "ui/theme.h"
#include "ui/ticket_list_pane.h"
#include "ui/ticket_view.h"
#include "ui/top_bar.h"

#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QDesktopServices>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QSettings>
#include <QSplitter>
#include <QStyleHints>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

MainWindow::MainWindow(JiraClient* client, const QUrl& site, QWidget* parent)
    : QMainWindow(parent), m_client(client), m_site(site)
{
    theme::loadFonts();
    setWindowTitle(u"Slantcut"_s);
    setAccessibleName(u"Slantcut"_s);
    resize(theme::windowWidth, theme::windowHeight);

    m_settings = new QMenu(tr("&View"), this);
    addActions();

    auto* content = new QWidget(this);
    m_columns = new QSplitter(content);
    m_navigation = new NavigationPane(m_columns);
    m_list = new TicketListPane(m_columns);
    m_ticket = new TicketView(client, site, m_columns);
    m_columns->setHandleWidth(1);
    m_columns->setChildrenCollapsible(false);
    m_columns->setStretchFactor(2, 1);
    m_columns->setSizes({theme::navigationWidth, theme::listWidth,
                         theme::windowWidth - theme::navigationWidth - theme::listWidth});

    auto* bottom = new QWidget(content);
    bottom->setProperty(theme::look, u"statusBar"_s);
    bottom->setAttribute(Qt::WA_StyledBackground);
    bottom->setFixedHeight(theme::statusBarHeight);
    m_status = new QLabel(bottom);
    m_status->setProperty(theme::look, u"secondary"_s);
    m_status->setFont(theme::numberFont(theme::smallText));
    m_status->setAccessibleName(tr("Status"));
    auto* bottomLayout = new QHBoxLayout(bottom);
    bottomLayout->setContentsMargins(theme::space16, 0, theme::space16, 0);
    bottomLayout->addWidget(m_status);

    auto* layout = new QVBoxLayout(content);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(m_topBar);
    layout->addWidget(m_columns, 1);
    layout->addWidget(bottom);
    setCentralWidget(content);
    m_commandMenu = new CommandMenu(m_commands, this);

    connect(m_navigation, &NavigationPane::listChosen, this, &MainWindow::openList);
    connect(m_navigation, &NavigationPane::pageChosen, this, &MainWindow::openPage);
    connect(m_list, &TicketListPane::ticketChosen, this, [this](const QString& key) {
        if (!m_ticket->isEditing())
            m_ticket->open(key);
        else if (key != m_ticket->key())
            updateStatus(tr("Save or cancel your comment to open another ticket."));
    });
    connect(m_list, &TicketListPane::retryClicked, this, &MainWindow::refresh);
    connect(m_list, &TicketListPane::clearSearchClicked, m_topBar->search(), &QLineEdit::clear);
    connect(m_topBar->search(), &QLineEdit::textChanged, m_list, &TicketListPane::setSearch);
    connect(m_topBar->search(), &QLineEdit::returnPressed, m_list, &TicketListPane::focusList);
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this,
            &MainWindow::applyColors);

    restoreLayout();
    if (m_client) {
        m_client->fetchSpaces(this, [this](const SpacesReply& reply) {
            if (!reply.error)
                m_navigation->setSpaces(reply.spaces);
        });
        m_navigation->openFirst();
        // Not the search box, where J and K would be typed instead of moving.
        m_list->focusList();
    } else {
        m_list->showNotConnected();
    }
}

QAction* MainWindow::addCommand(const QString& name, const QKeySequence& keys,
                                std::function<void()> run)
{
    auto* action = new QAction(name, this);
    action->setShortcut(keys);
    connect(action, &QAction::triggered, this, std::move(run));
    addAction(action);
    m_commands.append(action);
    return action;
}

void MainWindow::addActions()
{
    QMenu* tickets = menuBar()->addMenu(tr("&Ticket"));
    menuBar()->addMenu(m_settings);

    QAction* create =
        addCommand(tr("Create"), Qt::Key_C, [this] { openPage(u"/secure/CreateIssue.jspa"_s); });
    create->setToolTip(tr("Create a ticket in Jira"));
    QAction* notifications = addCommand(tr("Notifications"), {}, [this] { openPage(u"/"_s); });
    notifications->setToolTip(tr("Opens Jira, where notifications are"));
    QAction* search = addCommand(tr("Search"), Qt::Key_Slash, [this] {
        m_topBar->search()->setFocus(Qt::ShortcutFocusReason);
        m_topBar->search()->selectAll();
    });
    QAction* next = addCommand(tr("Next ticket"), Qt::Key_J, [this] { m_list->move(1); });
    QAction* previous = addCommand(tr("Previous ticket"), Qt::Key_K, [this] { m_list->move(-1); });
    QAction* openPageAction = addCommand(tr("Open ticket in Jira"), {}, [this] {
        if (!m_ticket->key().isEmpty())
            QDesktopServices::openUrl(m_ticket->address());
    });
    QAction* copy = addCommand(tr("Copy link to ticket"), {}, [this] {
        if (!m_ticket->key().isEmpty())
            QGuiApplication::clipboard()->setText(m_ticket->address().toString());
    });
    QAction* update = addCommand(tr("Refresh"), QKeySequence::Refresh, [this] { refresh(); });
    QAction* commands = new QAction(tr("Command menu"), this);
    commands->setShortcut(Qt::CTRL | Qt::Key_K);
    connect(commands, &QAction::triggered, this, [this] { m_commandMenu->open(); });
    addAction(commands);
    for (QAction* action :
         {create, search, next, previous, openPageAction, copy, update, notifications})
        action->setEnabled(m_client != nullptr);
    tickets->addActions({create, search, next, previous, openPageAction, copy});

    m_showList = addCommand(tr("Show ticket list"), Qt::CTRL | Qt::Key_L, [] {});
    m_showList->setCheckable(true);
    m_showList->setChecked(true);
    connect(m_showList, &QAction::toggled, this, [this](bool on) { m_list->setVisible(on); });
    m_settings->addAction(m_showList);
    m_settings->addSeparator();
    m_themes = new QActionGroup(this);
    const std::pair<QString, Theme> themes[]{{tr("Use system theme"), Theme::System},
                                             {tr("Light theme"), Theme::Light},
                                             {tr("Dark theme"), Theme::Dark}};
    for (const auto& [name, theme] : themes) {
        QAction* choice = addCommand(name, {}, [this, theme] { setTheme(theme); });
        choice->setCheckable(true);
        choice->setData(int(theme));
        m_themes->addAction(choice);
        m_settings->addAction(choice);
    }
    m_settings->addSeparator();
    m_settings->addActions({update, commands});

    // Where menus are part of the window, the Settings button and command menu hold the same.
    if (!menuBar()->isNativeMenuBar())
        menuBar()->hide();
    m_topBar = new TopBar(create, notifications, m_settings, this);
}

void MainWindow::openList(const QString& title, const QString& jql)
{
    m_jql = jql;
    m_topBar->search()->clear();
    if (!m_ticket->isEditing())
        m_ticket->close();
    m_list->showLoading(title);
    refresh();
}

void MainWindow::refresh()
{
    if (!m_client || m_jql.isEmpty())
        return;
    updateStatus(tr("Updating"));
    if (!m_ticket->isEditing())
        m_ticket->reload();
    m_client->fetchTickets(
        m_jql, this, [this, request = ++m_request](const TicketListReply& reply) {
            if (request != m_request)
                return;
            if (!reply.error) {
                m_list->showTickets(reply.tickets);
                const QString count =
                    reply.hasMore ? tr("First %n ticket(s)", nullptr, int(reply.tickets.size()))
                    : reply.tickets.size() == 1 ? tr("1 ticket")
                                                : tr("%1 tickets").arg(reply.tickets.size());
                updateStatus(
                    count + u"    "_s +
                    tr("Updated at %1")
                        .arg(QLocale().toString(QTime::currentTime(), QLocale::ShortFormat)));
            } else if (m_list->ticketCount() > 0) {
                // Old tickets are more useful than an empty list.
                updateStatus(tr("Not updated. %1").arg(reply.error.message));
            } else {
                m_list->showError(reply.error);
                updateStatus({});
            }
        });
}

void MainWindow::openPage(const QString& path) const
{
    QUrl page = m_site;
    page.setPath(path);
    QDesktopServices::openUrl(page);
}

void MainWindow::updateStatus(const QString& words)
{
    m_status->setText(words);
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
    m_ticket->refreshLooks();
}

void MainWindow::restoreLayout()
{
    const QSettings settings;
    restoreGeometry(settings.value("window"_L1).toByteArray());
    m_columns->restoreState(settings.value("columns"_L1).toByteArray());
    m_ticket->restoreLayout(settings.value("ticketColumns"_L1).toByteArray());
    m_showList->setChecked(settings.value("showList"_L1, true).toBool());
    setTheme(Theme(std::clamp(settings.value("theme"_L1, 0).toInt(), 0, 2)));
}

void MainWindow::closeEvent(QCloseEvent* event)
{
    QSettings settings;
    settings.setValue("window"_L1, saveGeometry());
    settings.setValue("columns"_L1, m_columns->saveState());
    settings.setValue("ticketColumns"_L1, m_ticket->saveLayout());
    settings.setValue("showList"_L1, m_showList->isChecked());
    settings.setValue("theme"_L1, m_themes->checkedAction()->data().toInt());
    QMainWindow::closeEvent(event);
}
