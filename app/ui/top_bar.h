#pragma once

#include <QWidget>

class QAction;
class QLineEdit;
class QMenu;

// Search and Create, always at the top of the window.
class TopBar : public QWidget
{
    Q_OBJECT

public:
    TopBar(QAction* create, QAction* notifications, QMenu* settings, QWidget* parent = nullptr);

    QLineEdit* search() const
    {
        return m_search;
    }

private:
    QLineEdit* m_search;
};
