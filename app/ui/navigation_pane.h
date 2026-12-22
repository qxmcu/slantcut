#pragma once

#include "core/ticket.h"

#include <QListWidget>

// Lists of tickets on the left. Places the app does not have yet open in Jira.
class NavigationPane : public QListWidget
{
    Q_OBJECT

public:
    explicit NavigationPane(QWidget* parent = nullptr);

    void setSpaces(const QList<Space>& spaces);
    void openFirst();

signals:
    void listChosen(const QString& title, const QString& jql);
    void pageChosen(const QString& path);

protected:
    void keyPressEvent(QKeyEvent* event) override;

private:
    void addHeading(const QString& title);
    void addList(const QString& title, const QString& jql, int row = -1);
    void addPage(const QString& title, const QString& path);
    void open(QListWidgetItem* item);

    QListWidgetItem* m_spacesHeading = nullptr;
    QListWidgetItem* m_open = nullptr;
};
