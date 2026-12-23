#include "ui/navigation_pane.h"

#include "ui/controls.h"
#include "ui/icons.h"

#include <QScrollArea>

using namespace Qt::StringLiterals;

namespace
{
constexpr qreal top = theme::nav::logoHeight + theme::nav::logoGap;
constexpr qreal footerHeight =
    1 + theme::nav::footerPadding + theme::nav::footerRow + theme::nav::bottomPadding;

// The scrolling part, with its headings and the lines beside the pages of a space.
class NavigationList : public QWidget
{
public:
    using QWidget::QWidget;

    struct Heading {
        qreal top;
        QString name;
    };
    QList<Heading> headings;
    QList<QRectF> lines;

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        for (const Heading& heading : headings)
            paint::text(painter, theme::nav::padding + theme::nav::rowPadding, heading.top,
                        theme::nav::headingHeight, heading.name, theme::text::count,
                        theme::colors().muted);
        for (const QRectF& line : lines)
            painter.fillRect(line, theme::colors().line);
    }
};
} // namespace

NavigationPane::NavigationPane(QWidget* parent)
    : QWidget(parent), m_current(inbox()), m_scroll(new QScrollArea(this)),
      m_list(new NavigationList), m_profile(nullptr), m_theme(nullptr)
{
    setAccessibleName(tr("Navigation"));
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->setFocusPolicy(Qt::NoFocus);
    m_scroll->viewport()->setAutoFillBackground(false);
    m_scroll->setWidget(m_list);
    m_list->setAutoFillBackground(false);
    new ScrollThumb(m_scroll);

    m_profile = new Button(
        tr("Settings"), {.padding = theme::nav::footerSide},
        [this](paint::Row& row, bool) {
            row.avatar(m_person, theme::largeAvatar);
            row.text(m_person, theme::text::strong, theme::colors().text);
        },
        this);
    m_profile->setToolTip(tr("Settings"));
    connect(m_profile, &Button::clicked, this, &NavigationPane::profileClicked);
    m_theme = Button::iconButton(tr("Change theme"), u"moon"_s, this);
    connect(m_theme, &Button::clicked, this, &NavigationPane::themeClicked);
    updateThemeButton();
    rebuild();
}

Page NavigationPane::inbox()
{
    return {.kind = Page::Kind::Inbox, .name = tr("Inbox")};
}

void NavigationPane::updateThemeButton()
{
    const QString icon = theme::isDark() ? u"sun"_s : u"moon"_s;
    m_theme->look().padding = (theme::nav::footerButton - theme::icon) / 2;
    m_theme->setContent([icon](paint::Row& row, bool isLit) {
        row.icon(icon, theme::icon, isLit ? theme::colors().text : theme::colors().muted);
    });
}

void NavigationPane::setCurrent(const Page& page)
{
    m_current = page;
    updateCurrent();
}

void NavigationPane::updateCurrent()
{
    for (const Entry& entry : std::as_const(m_entries)) {
        const bool isCurrent = m_current.isSame(entry.page);
        entry.button->look().fill = isCurrent ? &theme::Colors::select : nullptr;
        entry.button->look().hoverFill = isCurrent ? &theme::Colors::select : &theme::Colors::hover;
        entry.button->update();
    }
}

void NavigationPane::setInboxCount(const QString& count)
{
    m_count = count;
    m_list->update();
}

void NavigationPane::setSpaces(const QList<Space>& spaces)
{
    m_spaces = spaces;
    // Only the space with the latest activity starts open.
    m_folded.clear();
    for (const Space& space : spaces.sliced(std::min<qsizetype>(1, spaces.size())))
        m_folded.append(space.key);
    rebuild();
}

void NavigationPane::setFilters(const QList<SavedFilter>& filters)
{
    m_filters = filters;
    rebuild();
}

void NavigationPane::setPerson(const QString& name)
{
    m_person = name;
    m_profile->setAccessibleName(name.isEmpty() ? tr("Settings") : tr("%1, settings").arg(name));
    m_profile->update();
}

QList<Page> NavigationPane::pages() const
{
    QList<Page> pages;
    for (const Entry& entry : m_entries)
        pages.append(entry.page);
    return pages;
}

void NavigationPane::addEntry(const Page& page, const QString& icon, bool isInSpace)
{
    auto* button = new Button(
        page.name, {.padding = theme::nav::rowPadding, .gap = theme::nav::rowPadding},
        [this, page, icon](paint::Row& row, bool isLit) {
            const theme::Colors& colors = theme::colors();
            const bool isCurrent = m_current.isSame(page);
            const QColor words = isCurrent ? colors.accent : isLit ? colors.text : colors.body;
            if (page.kind == Page::Kind::Inbox && !m_count.isEmpty())
                row.rightText(m_count, theme::text::count, words);
            row.icon(icon, theme::icon, isCurrent ? colors.accent : colors.muted);
            row.text(page.name, theme::text::button, words);
        },
        m_list);
    connect(button, &Button::clicked, this, [this, page] { emit pageChosen(page); });
    m_entries.append({page, button, nullptr, isInSpace});
}

void NavigationPane::addSpace(const Space& space)
{
    const Page page{.kind = Page::Kind::Space, .name = space.name, .space = space};
    auto* button = new Button(
        space.name, {.padding = theme::nav::rowPadding, .gap = theme::nav::rowPadding},
        [this, page](paint::Row& row, bool isLit) {
            const theme::Colors& colors = theme::colors();
            row.picture(theme::nav::badge, [&](QPainter& painter, const QRectF& place) {
                paint::spaceBadge(painter, place, page.space);
            });
            const bool isCurrent = m_current.isSame(page);
            row.text(page.name, theme::text::workspace,
                     isCurrent ? colors.accent
                     : isLit   ? colors.text
                               : colors.body);
        },
        m_list);
    connect(button, &Button::clicked, this, [this, page] { emit pageChosen(page); });

    const bool isFolded = m_folded.contains(space.key);
    auto* fold = Button::iconButton(isFolded ? tr("Show pages of %1").arg(space.name)
                                             : tr("Hide pages of %1").arg(space.name),
                                    isFolded ? u"chevron-right"_s : u"chevron-down"_s, m_list);
    connect(fold, &Button::clicked, this, [this, key = space.key] {
        if (!m_folded.removeOne(key))
            m_folded.append(key);
        rebuild();
        for (const Entry& entry : std::as_const(m_entries)) {
            if (entry.fold && entry.page.space.key == key)
                entry.fold->setFocus();
        }
    });
    m_entries.append({page, button, fold, false});
    if (isFolded)
        return;
    addEntry({.kind = Page::Kind::Board, .name = tr("Board"), .space = space}, u"columns-3"_s,
             true);
    addEntry({.kind = Page::Kind::Backlog, .name = tr("Backlog"), .space = space}, u"list"_s, true);
    addEntry({.kind = Page::Kind::Reports, .name = tr("Reports"), .space = space},
             u"chart-no-axes-column"_s, true);
}

void NavigationPane::rebuild()
{
    for (const Entry& entry : std::exchange(m_entries, {})) {
        for (Button* button : {entry.button, entry.fold}) {
            if (!button)
                continue;
            button->hide();
            button->deleteLater();
        }
    }
    addEntry(inbox(), u"inbox"_s);
    addEntry({.kind = Page::Kind::Starred, .name = tr("Starred")}, u"star"_s);
    addEntry({.kind = Page::Kind::MyIssues, .name = tr("My issues")}, u"circle-user-round"_s);
    for (const Space& space : std::as_const(m_spaces))
        addSpace(space);
    for (const SavedFilter& filter : std::as_const(m_filters)) {
        const bool isReview = filter.name.contains(u"review", Qt::CaseInsensitive);
        addEntry({.kind = Page::Kind::Filter, .name = filter.name, .jql = filter.jql},
                 isReview ? u"scan-eye"_s : u"flag"_s);
    }
    arrange();
    updateCurrent();
    for (const Entry& entry : std::as_const(m_entries)) {
        entry.button->show();
        if (entry.fold)
            entry.fold->show();
    }
}

void NavigationPane::arrange()
{
    auto* list = static_cast<NavigationList*>(m_list);
    list->headings.clear();
    list->lines.clear();
    // One pixel on the right is the line beside the page.
    const qreal right = width() - 1 - theme::nav::padding;
    const qreal left = theme::nav::padding;
    qreal y = 0;
    bool hasSpace = false;
    bool hasFilter = false;
    const auto heading = [&](const QString& name) {
        y += theme::nav::headingTop;
        list->headings.append({y, name});
        y += theme::nav::headingHeight + theme::nav::headingBottom;
    };
    for (const Entry& entry : std::as_const(m_entries)) {
        if (entry.page.kind == Page::Kind::Space && !std::exchange(hasSpace, true))
            heading(tr("Workspace"));
        if (entry.page.kind == Page::Kind::Filter && !std::exchange(hasFilter, true))
            heading(tr("Saved filters"));
        qreal start = left;
        qreal end = right;
        if (entry.isInSpace) {
            const qreal line = left + theme::nav::indentLine;
            list->lines.append({line, y, 1, theme::nav::rowHeight + theme::nav::rowGap});
            start = line + 1 + theme::nav::indentPadding;
        }
        if (entry.fold) {
            const qreal size = theme::iconButton;
            const qreal edge = right - theme::nav::rowPadding + theme::buttonPadding;
            entry.fold->place({edge - size, y + (theme::nav::rowHeight - size) / 2, size, size});
            end = edge - size;
        }
        entry.button->place({start, y, end - start, theme::nav::rowHeight});
        y += theme::nav::rowHeight + theme::nav::rowGap;
    }
    m_list->resize(width() - 1, qCeil(y));
    m_list->update();
    const qreal footer = height() - footerHeight;
    m_scroll->setGeometry(0, qRound(top), width() - 1, std::max(0, qFloor(footer - top)));
    const qreal middle = footer + 1 + theme::nav::footerPadding + theme::nav::footerRow / 2;
    const qreal themeSize = theme::nav::footerButton;
    const qreal themeLeft = right - theme::nav::footerSide - themeSize;
    m_theme->place(
        {themeLeft, middle - themeSize / 2 - theme::nav::rowGap / 2, themeSize, themeSize});
    const qreal profile = theme::largeAvatar + theme::buttonPadding;
    m_profile->place({left, middle - profile / 2, themeLeft - left, profile});
}

void NavigationPane::resizeEvent(QResizeEvent*)
{
    arrange();
}

void NavigationPane::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    const theme::Colors& colors = theme::colors();
    painter.fillRect(rect(), colors.side);
    painter.fillRect(width() - 1, 0, 1, height(), colors.line);
    painter.fillRect(QRectF(theme::nav::padding, height() - footerHeight,
                            width() - 1 - 2 * theme::nav::padding, 1),
                     colors.line);
    const qreal left = theme::nav::padding + theme::nav::logoPadding;
    icons::drawLogo(painter, QRectF(left, (theme::nav::logoHeight - theme::nav::logoSize) / 2,
                                    theme::nav::logoSize, theme::nav::logoSize));
    paint::text(painter, left + theme::nav::logoSize + theme::gap, 0, theme::nav::logoHeight,
                u"Slantcut"_s, theme::text::appName, colors.text);
}
