#include "ui/navigation_pane.h"

#include "ui/theme.h"

#include <QKeyEvent>

using namespace Qt::StringLiterals;

namespace
{
constexpr int jqlRole = Qt::UserRole;
constexpr int pageRole = Qt::UserRole + 1;
constexpr int spaceRole = Qt::UserRole + 2;
} // namespace

NavigationPane::NavigationPane(QWidget* parent) : QListWidget(parent)
{
    setProperty(theme::look, u"navigation"_s);
    setAccessibleName(tr("Navigation"));
    setFont(theme::headingFont(theme::normalText, QFont::Normal));
    setMinimumWidth(theme::smallestPane);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setTextElideMode(Qt::ElideRight);
    setViewportMargins(theme::space8, theme::space8, theme::space8, theme::space8);

    addList(tr("For you"), u"(assignee = currentUser() OR reporter = currentUser()) AND "
                           "statusCategory != Done ORDER BY updated DESC"_s);
    addList(tr("Recent"), u"issuekey in issueHistory() ORDER BY lastViewed DESC"_s);
    addPage(tr("Plans"), u"/jira/plans"_s);
    addPage(tr("Dashboards"), u"/jira/dashboards"_s);
    addHeading(tr("Spaces"));
    m_spacesHeading = item(count() - 1);
    m_spacesHeading->setHidden(true);
    addHeading(tr("Filters"));
    addList(tr("Assigned to me"),
            u"assignee = currentUser() AND statusCategory != Done ORDER BY updated DESC"_s);
    addList(tr("Reported by me"), u"reporter = currentUser() ORDER BY updated DESC"_s);
    addList(tr("Due this week"), u"assignee = currentUser() AND statusCategory != Done AND "
                                 "duedate >= startOfWeek() AND duedate <= endOfWeek() "
                                 "ORDER BY duedate"_s);

    connect(this, &QListWidget::currentItemChanged, this, [this](QListWidgetItem* now) {
        // Moving through the list with the keyboard must not open browser pages.
        if (now && now->data(jqlRole).isValid())
            open(now);
    });
    connect(this, &QListWidget::itemClicked, this, [this](QListWidgetItem* clicked) {
        if (clicked->data(pageRole).isValid())
            open(clicked);
    });
}

void NavigationPane::addHeading(const QString& title)
{
    auto* heading = new QListWidgetItem(title, this);
    heading->setFlags(Qt::NoItemFlags);
    heading->setFont(theme::headingFont(theme::smallText, QFont::Medium));
    heading->setTextAlignment(Qt::AlignLeft | Qt::AlignBottom);
    heading->setSizeHint(QSize(0, theme::space32 + theme::space4));
}

void NavigationPane::addList(const QString& title, const QString& jql, int row)
{
    auto* entry = new QListWidgetItem(title);
    entry->setData(jqlRole, jql);
    entry->setSizeHint(QSize(0, theme::controlHeight));
    insertItem(row < 0 ? count() : row, entry);
}

void NavigationPane::addPage(const QString& title, const QString& path)
{
    auto* entry = new QListWidgetItem(title, this);
    entry->setData(pageRole, path);
    entry->setToolTip(tr("Opens in Jira"));
    entry->setData(Qt::AccessibleDescriptionRole, tr("Opens in Jira"));
    entry->setSizeHint(QSize(0, theme::controlHeight));
}

void NavigationPane::setSpaces(const QList<Space>& spaces)
{
    for (int i = count() - 1; i >= 0; --i) {
        if (item(i)->data(spaceRole).isValid() && item(i) != m_open)
            delete takeItem(i);
    }
    int place = row(m_spacesHeading) + 1;
    for (const Space& space : spaces) {
        if (m_open && m_open->data(spaceRole).toString() == space.key)
            continue;
        addList(space.name, u"project = \"%1\" ORDER BY updated DESC"_s.arg(space.key), place);
        item(place)->setData(spaceRole, space.key);
        ++place;
    }
    m_spacesHeading->setHidden(spaces.isEmpty());
}

void NavigationPane::openFirst()
{
    setCurrentRow(0);
}

void NavigationPane::open(QListWidgetItem* item)
{
    if (const QVariant page = item->data(pageRole); page.isValid()) {
        emit pageChosen(page.toString());
        // Stay on the list that is still on screen.
        setCurrentItem(m_open);
        return;
    }
    if (item == m_open)
        return;
    m_open = item;
    emit listChosen(item->text(), item->data(jqlRole).toString());
}

void NavigationPane::keyPressEvent(QKeyEvent* event)
{
    if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && currentItem()) {
        open(currentItem());
        return;
    }
    QListWidget::keyPressEvent(event);
}
