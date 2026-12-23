#pragma once

#include "core/ticket.h"

#include <QWidget>

class Button;
class QScrollArea;

// One place in the app or in Jira.
struct Page {
    enum class Kind { Inbox, Starred, MyIssues, Space, Filter, Board, Backlog, Reports };
    Kind kind = Kind::Inbox;
    QString name = {};
    // The space it belongs to, if any.
    Space space = {};
    QString jql = {};

    bool isSame(const Page& other) const
    {
        return kind == other.kind && space.key == other.space.key && jql == other.jql;
    }
};

class NavigationPane : public QWidget
{
    Q_OBJECT

public:
    explicit NavigationPane(QWidget* parent = nullptr);

    static Page inbox();
    void setCurrent(const Page& page);
    void setInboxCount(const QString& count);
    void setSpaces(const QList<Space>& spaces);
    void setFilters(const QList<SavedFilter>& filters);
    void setPerson(const QString& name);
    // Shows the picture for the theme a click changes to.
    void updateThemeButton();
    QList<Page> pages() const;

signals:
    void pageChosen(const Page& page);
    void profileClicked();
    void themeClicked();

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    struct Entry {
        Page page;
        Button* button = nullptr;
        // Opens and closes the pages of a space.
        Button* fold = nullptr;
        bool isInSpace = false;
    };
    void addEntry(const Page& page, const QString& icon, bool isInSpace = false);
    void addSpace(const Space& space);
    void rebuild();
    void arrange();
    void updateCurrent();

    QList<Space> m_spaces;
    QList<SavedFilter> m_filters;
    QStringList m_folded;
    QList<Entry> m_entries;
    Page m_current;
    QString m_count;
    QString m_person;

    QScrollArea* m_scroll;
    QWidget* m_list;
    Button* m_profile;
    Button* m_theme;
};
