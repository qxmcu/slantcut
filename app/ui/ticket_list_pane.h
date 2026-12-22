#pragma once

#include "api/jira_client.h"

#include <QListView>
#include <QWidget>

class QLabel;
class QPushButton;
class QStackedWidget;
class TicketListFilter;
class TicketListModel;

// Says why there is nothing to show, and what to do about it.
class StatePane : public QWidget
{
    Q_OBJECT

public:
    explicit StatePane(QWidget* parent = nullptr);

    // An empty button name hides the button.
    void show(const QString& title, const QString& text = {}, const QString& button = {});
    void showError(const JiraError& error, const QString& title);

signals:
    void buttonClicked();

private:
    QLabel* m_title;
    QLabel* m_text;
    QPushButton* m_button;
};

class TicketListPane : public QWidget
{
    Q_OBJECT

public:
    explicit TicketListPane(QWidget* parent = nullptr);

    void showLoading(const QString& title);
    void showTickets(const QList<TicketSummary>& tickets);
    void showError(const JiraError& error);
    void showNotConnected();
    void setSearch(const QString& words);

    void move(int rows);
    QString currentKey() const;
    int ticketCount() const;
    void focusList();

signals:
    void ticketChosen(const QString& key);
    void retryClicked();
    void clearSearchClicked();

private:
    void updateState();
    void addFilterMenu(QPushButton* button);
    void addSortMenu(QPushButton* button);

    enum class Problem { None, Loading, Failed, NotConnected };

    TicketListModel* m_model;
    TicketListFilter* m_filter;
    QLabel* m_title;
    QPushButton* m_filterButton;
    QPushButton* m_sortButton;
    QStackedWidget* m_stack;
    QListView* m_list;
    StatePane* m_state;
    Problem m_problem = Problem::Loading;
};
