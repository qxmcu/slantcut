#pragma once

#include "api/jira_client.h"

#include <QMainWindow>
#include <QUrl>

class CommandMenu;
class NavigationPane;
class QActionGroup;
class QLabel;
class QMenu;
class QSplitter;
class TicketListPane;
class TicketView;
class TopBar;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    // Without a client the window says that it is not connected. The client must outlive it.
    explicit MainWindow(JiraClient* client = nullptr, const QUrl& site = {},
                        QWidget* parent = nullptr);

    enum class Theme { System, Light, Dark };
    void setTheme(Theme theme);

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void addActions();
    QAction* addCommand(const QString& name, const QKeySequence& keys, std::function<void()> run);
    void openList(const QString& title, const QString& jql);
    void refresh();
    void openPage(const QString& path) const;
    void updateStatus(const QString& words);
    void restoreLayout();
    void applyColors();

    JiraClient* m_client;
    QUrl m_site;
    QString m_jql;
    int m_request = 0;
    bool m_hasColors = false;

    QList<QAction*> m_commands;
    QAction* m_showList = nullptr;
    QActionGroup* m_themes = nullptr;
    QMenu* m_settings = nullptr;
    TopBar* m_topBar = nullptr;
    QSplitter* m_columns = nullptr;
    NavigationPane* m_navigation = nullptr;
    TicketListPane* m_list = nullptr;
    TicketView* m_ticket = nullptr;
    QLabel* m_status = nullptr;
    CommandMenu* m_commandMenu = nullptr;
};
