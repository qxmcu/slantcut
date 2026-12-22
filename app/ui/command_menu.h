#pragma once

#include <QList>
#include <QWidget>

class QAction;
class QLineEdit;
class QListWidget;

// Every action in one searchable list.
class CommandMenu : public QWidget
{
    Q_OBJECT

public:
    CommandMenu(const QList<QAction*>& actions, QWidget* parent);

    void open();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void filter(const QString& words);
    void runCurrent();

    QList<QAction*> m_actions;
    QLineEdit* m_words;
    QListWidget* m_list;
};
