#pragma once

#include <QWidget>

class Button;
class Label;

class TopBar : public QWidget
{
    Q_OBJECT

public:
    explicit TopBar(QWidget* parent = nullptr);

    // Where the user is. The space may be empty.
    void setPlace(const QString& space, const QString& page);

signals:
    void sidebarClicked();
    void searchClicked();
    void createClicked();

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    void arrange();

    Button* m_sidebar;
    Label* m_space;
    Label* m_slash;
    Label* m_page;
    Button* m_search;
    Button* m_create;
};
