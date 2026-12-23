#pragma once

#include "core/ticket.h"

#include <QListView>
#include <QPointer>
#include <QWidget>

class Button;
class Label;
class StatePane;
class TicketListFilter;
class TicketListModel;
struct JiraError;

class TicketListPane : public QWidget
{
    Q_OBJECT

public:
    explicit TicketListPane(QWidget* parent = nullptr);

    void showLoading(const QString& title);
    // Opens the first ticket, or stays on the same one after a refresh.
    void showTickets(const QList<TicketSummary>& tickets, bool hasMore);
    void showError(const JiraError& error);
    // What an empty list means.
    void setEmptyText(const QString& title, const QString& text);

    void move(int rows);
    // False when the ticket is not in the list.
    bool select(const QString& key);
    void selectNone();
    QString currentKey() const;
    const QList<TicketSummary>& tickets() const;
    QStringList statuses() const;
    QString status() const;
    void setStatus(const QString& name);
    void setSort(int role);
    void focusList();

signals:
    void ticketChosen(const QString& key);
    void retryClicked();
    void filterClicked();

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    void updateState();
    void arrange();

    enum class Problem { None, Loading, Failed };

    TicketListModel* m_model;
    TicketListFilter* m_filter;
    Label* m_title;
    Label* m_count;
    Button* m_filterButton;
    Button* m_orderButton;
    QListView* m_list;
    StatePane* m_state;
    Problem m_problem = Problem::Loading;
    bool m_hasMore = false;
    bool m_wantsFocus = false;
    QPointer<QWidget> m_holdsFocus;
    QString m_emptyTitle;
    QString m_emptyText;
};
