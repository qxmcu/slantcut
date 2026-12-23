#pragma once

#include "api/session.h"
#include "api/ticket_source.h"
#include "ui/navigation_pane.h"

#include <QMainWindow>
#include <QPointer>
#include <QUrl>
#include <memory>

class BoardView;
class Edge;
class JiraClient;
class Notice;
class OnboardingView;
class Popup;
class QActionGroup;
class TicketListPane;
class TicketView;
class TopBar;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    // Without a source the window starts with the first screen. The source must outlive it.
    explicit MainWindow(TicketSource* source = nullptr, const QUrl& site = {},
                        QWidget* parent = nullptr);
    // For a window that can sign in. The session must outlive it. It goes on with the account from
    // the last time, or else shows the saved tickets, if there are any.
    MainWindow(Session& session, std::unique_ptr<TicketSource> saved, const QUrl& savedSite);
    ~MainWindow() override;

    // How large the window is when it opens for the first time.
    static QSize firstSize(const QSize& screen);
    // Someone is signed in, or a sign-out has to be finished.
    static bool startsWithAccount();

    enum class Theme { System, Light, Dark };
    void setTheme(Theme theme);
    void openPage(const Page& page);
    void openTicket(const QString& key);

    // The Jira page of a board, its backlog or its reports.
    static QString jiraPath(const Page& page, int board);

protected:
    void closeEvent(QCloseEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    MainWindow(Session* session, TicketSource* source, const QUrl& site, QWidget* parent);
    void addActions();
    QAction* addCommand(const QString& name, const QKeySequence& keys, std::function<void()> run,
                        bool needsTickets = true);
    void connectSession();
    void showOnboarding();
    void connectOnboarding();
    void startSignIn();
    void showSignInProblem(SignInProblem problem);
    void openSignInPage();
    void comeToFront();
    void showAccount(const Account& account);
    void finishSignIn(const Account& account, Session::Kept kept);
    void askToSignOut();
    void signOut();
    void endSession();
    void showMessage(const QString& title, const QString& text);
    void startSamples();
    void showTickets(TicketSource* source, const QUrl& site);
    void connectTickets();
    void leaveTickets();

    void refresh();
    void loadList();
    void openInJira(const QString& path) const;
    void openJiraPage(const Page& page);
    void toggleStar();
    void toggleSidebar();
    void setFocusMode(bool on);

    void openSearchOrLink();
    void showSearch();
    void showLink();
    void showCreate(const QString& status = {});
    void openCreated(const QString& key);
    void showFilter();
    void showSettings();
    void showField(TicketEditing::Field field, const QString& current);
    void showEntries(const QString& title, const QList<std::pair<QString, QString>>& entries,
                     bool hasMore);
    void showNeedsJira(const QString& name, const QString& text);
    // Single keys must not reach the window while a popup is open.
    void open(Popup* popup, QWidget* focus);

    bool isCompact() const;
    // A width of 0 means the one of the design.
    void setListWidth(int width);
    void saveListWidth();
    int listWidth(int room) const;
    void arrange();
    void updatePlace();
    void applyColors();
    void restoreLayout();

    TicketSource* m_source;
    std::unique_ptr<TicketSource> m_samples;
    std::unique_ptr<TicketSource> m_saved;
    // Receives the replies for the tickets on screen, and goes away with them.
    std::unique_ptr<QObject> m_replies;
    Session* m_session;
    std::unique_ptr<JiraClient> m_jira;
    // Also set after Atlassian ended the sign-in while a comment was open.
    bool m_needsSignIn = false;
    QUrl m_signInPage;
    // Where the stars are saved. Each site has its own, because sites can use the same keys.
    QString m_starsKey;
    QUrl m_site;
    Page m_page;
    QString m_wantedTicket;
    QStringList m_starred;
    int m_request = 0;
    int m_listWidth = 0;
    bool m_hasColors = false;
    bool m_isSidebarHidden = false;
    bool m_isSidebarOpen = false;
    bool m_isFocusMode = false;

    struct Command {
        QAction* action;
        bool needsTickets;
    };
    QList<Command> m_commands;
    QActionGroup* m_themes = nullptr;
    QWidget* m_content = nullptr;
    OnboardingView* m_onboarding = nullptr;
    NavigationPane* m_navigation = nullptr;
    TopBar* m_topBar = nullptr;
    TicketListPane* m_list = nullptr;
    TicketView* m_ticket = nullptr;
    Edge* m_listEdge = nullptr;
    BoardView* m_board = nullptr;
    Notice* m_notice = nullptr;
    QPointer<Popup> m_popup;
};
