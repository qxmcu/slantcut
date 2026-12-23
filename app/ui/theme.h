#pragma once

#include <QColor>
#include <QFont>
#include <QMargins>

class QApplication;

// The only place that sets colours, fonts, sizes and spacing. The values come from the design's
// style sheet, so a size here is the size there.
namespace theme
{

struct Colors {
    QColor background;
    QColor side;
    QColor line;
    QColor hover;
    QColor card;
    QColor text;
    QColor muted;
    QColor body;
    QColor accent;
    QColor select;
    QColor red;
    QColor blue;
    QColor purple;
    QColor amber;
    QColor progress;
    QColor progressLine;
};
// Names a colour that follows the theme.
using Role = QColor Colors::*;

struct PersonColors {
    QColor background;
    QColor text;
};

const Colors& colors();
// The colours of one theme, whichever is in use.
const Colors& colors(bool dark);
void setDark(bool dark);
bool isDark();

// The same person always has the same colours.
PersonColors personColors(const QString& name);
// The theme colour closest to a colour someone chose in Jira, so that it can be read on any
// background.
QColor closest(const QColor& chosen);
// Text on Jira's own highlight colours, which are light in both themes.
QColor highlightedText();
QColor spaceBadge();
QColor onSpaceBadge();
// Covers the window behind a popup.
QColor backdrop();
QColor cardShadow();

enum class Family { Inter, Geist };
struct TextStyle {
    Family family = Family::Inter;
    qreal size = 13;
    int weight = 400;
    qreal spacing = -0.195;
    // Digits of equal width.
    bool tabular = false;
};

namespace text
{
inline constexpr TextStyle normal{};
inline constexpr TextStyle button{.weight = 500};
inline constexpr TextStyle strong{.weight = 560};
inline constexpr TextStyle workspace{.weight = 550};
inline constexpr TextStyle laneTitle{.weight = 600};
inline constexpr TextStyle appName{Family::Geist, 18, 670, -0.81};
inline constexpr TextStyle title{Family::Geist, 27, 610, -1.08};
inline constexpr TextStyle listTitle{Family::Geist, 19, 610, -0.57};
inline constexpr TextStyle section{Family::Geist, 16, 610, -0.48};
inline constexpr TextStyle subsection{Family::Geist, 14, 610, -0.42};
inline constexpr TextStyle count{Family::Geist, 12, 500};
inline constexpr TextStyle search{.size = 12.5};
inline constexpr TextStyle shortcut{.size = 11};
inline constexpr TextStyle primary{.size = 12.5, .weight = 620};
inline constexpr TextStyle ticketTitle{.size = 13.5, .weight = 520};
inline constexpr TextStyle time{.size = 12};
inline constexpr TextStyle meta{.size = 12, .weight = 450};
inline constexpr TextStyle more{.size = 12, .weight = 500};
inline constexpr TextStyle paragraph{.size = 14, .spacing = -0.195};
inline constexpr TextStyle comment{};
inline constexpr TextStyle tableHeading{.size = 12, .weight = 500, .tabular = true};
inline constexpr TextStyle tableCell{.tabular = true};
inline constexpr TextStyle cardTitle{.size = 14, .weight = 560};
inline constexpr TextStyle tag{.size = 11.5};
inline constexpr TextStyle cardTag{.size = 11.5, .weight = 450};
inline constexpr TextStyle initials{Family::Geist, 10, 620, 0};
inline constexpr TextStyle largeInitials{Family::Geist, 11, 620, 0};
} // namespace text

inline constexpr int boldWeight = 620;
inline constexpr qreal paragraphLine = 1.65;
inline constexpr qreal titleLine = 1.2;
inline constexpr qreal cardTitleLine = 1.45;

// Call before making any window, so that the first text does not search for a missing font.
void loadFonts();
// Sets the colours of every standard control.
void apply(QApplication& app);
// Different for every style, to remember things by.
quint64 id(const TextStyle& style);
const QFont& font(const TextStyle& style);
// Qt rounds sizes to whole pixels. The font of a size like 13.5 is therefore twice as large and
// has to be drawn at this scale.
qreal fontScale(const TextStyle& style);
QFont codeFont();

inline constexpr int windowWidth = 1440;
inline constexpr int windowHeight = 960;
// The most of a small screen that the first window takes, which leaves room for its title bar.
inline constexpr qreal screenShare = 0.94;
inline constexpr int smallestWidth = 760;
inline constexpr int smallestHeight = 480;
// Below these widths the navigation narrows, then opens over the page.
inline constexpr int narrowWidth = 1120;
inline constexpr int compactWidth = 990;

inline constexpr qreal gap = 9;
inline constexpr qreal radius = 7;
inline constexpr qreal boxRadius = 8;
inline constexpr qreal cardRadius = 9;
inline constexpr qreal smallRadius = 5;
inline constexpr qreal largeRadius = 12;
inline constexpr qreal icon = 16;
inline constexpr qreal smallIcon = 14;
inline constexpr qreal iconButton = 30;
inline constexpr qreal buttonPadding = 7;
inline constexpr qreal focusLine = 2;
inline constexpr qreal avatar = 22;
inline constexpr qreal largeAvatar = 29;
inline constexpr qreal statusDot = 13;
inline constexpr qreal countPaddingX = 6;
inline constexpr qreal countHeight = 18;
inline constexpr qreal separatorHeight = 11;
inline constexpr qreal separatorMargin = 4;
inline constexpr qreal separatorOpacity = 0.35;

namespace nav
{
inline constexpr int width = 212;
inline constexpr int narrowWidth = 180;
inline constexpr qreal padding = 12;
inline constexpr qreal bottomPadding = 14;
inline constexpr qreal logoHeight = 62;
inline constexpr qreal logoSize = 26;
inline constexpr qreal logoGap = 14;
inline constexpr qreal logoPadding = 10;
inline constexpr qreal rowHeight = 36;
inline constexpr qreal rowGap = 2;
inline constexpr qreal rowPadding = 11;
inline constexpr qreal headingTop = 30;
inline constexpr qreal headingHeight = 16;
inline constexpr qreal headingBottom = 9;
inline constexpr qreal badge = 19;
inline constexpr qreal badgeIcon = 13;
inline constexpr qreal indentLine = 20;
inline constexpr qreal indentPadding = 9;
inline constexpr qreal footerPadding = 12;
inline constexpr qreal footerRow = 38;
inline constexpr qreal footerSide = 6;
inline constexpr qreal footerButton = 28;
} // namespace nav

namespace bar
{
inline constexpr int height = 60;
inline constexpr qreal left = 16;
inline constexpr qreal right = 24;
inline constexpr qreal gap = 13;
inline constexpr qreal controlHeight = 33;
inline constexpr qreal controlPadding = 12;
inline constexpr qreal searchWidth = 230;
inline constexpr qreal createGap = 5;
} // namespace bar

namespace list
{
inline constexpr int smallestWidth = 335;
inline constexpr int largestWidth = 425;
inline constexpr qreal widthShare = 0.3;
// How narrow the list can be dragged, how wide its edge is to the pointer, and how far one press
// of a key moves it.
inline constexpr int narrowestDragged = 260;
inline constexpr int edgeWidth = 9;
inline constexpr int widthStep = 40;
inline constexpr int headerHeight = 65;
inline constexpr qreal headerLeft = 23;
inline constexpr qreal headerRight = 16;
inline constexpr qreal headerGap = 7;
inline constexpr int side = 9;
inline constexpr qreal rowPaddingX = 14;
inline constexpr qreal rowPaddingY = 13;
inline constexpr qreal rowGap = 3;
inline constexpr qreal titleHeight = 16;
inline constexpr qreal metaTop = 8;
inline constexpr qreal metaGap = 7;
} // namespace list

namespace page
{
// Dragging the list wider stops here.
inline constexpr int smallestWidth = 400;
inline constexpr qreal toolsTop = 16;
inline constexpr qreal toolsRight = 26;
inline constexpr qreal width = 850;
inline constexpr qreal side = 40;
inline constexpr qreal narrowSide = 24;
inline constexpr qreal top = 19;
inline constexpr qreal bottom = 45;
inline constexpr qreal titleWidth = 635;
inline constexpr qreal fieldsTop = 23;
inline constexpr qreal fieldsBottom = 6;
inline constexpr qreal fieldName = 90;
inline constexpr qreal narrowFieldName = 67;
inline constexpr qreal compactFieldName = 85;
inline constexpr qreal fieldHeight = 33;
inline constexpr qreal fieldGap = 4;
inline constexpr qreal fieldIcon = 15;
inline constexpr qreal moreGap = 5;
inline constexpr qreal lineTop = 15;
inline constexpr qreal lineBottom = 21;
inline constexpr qreal textMargin = 9;
inline constexpr qreal headingMargin = 19;
inline constexpr qreal listIndent = 24;
inline constexpr qreal tableMargin = 20;
inline constexpr qreal cellPaddingX = 14;
inline constexpr qreal cellPaddingY = 9;
inline constexpr qreal boxPadding = 16;
inline constexpr qreal quoteBar = 3;
inline constexpr qreal lockedHeight = 36;
inline constexpr qreal activityTop = 26;
inline constexpr qreal activityBottom = 17;
inline constexpr qreal commentGap = 12;
inline constexpr qreal commentBottom = 13;
inline constexpr qreal commentTextMargin = 4;
inline constexpr qreal timeGap = 6;
inline constexpr qreal writeHeight = 44;
inline constexpr qreal writePadding = 20;
inline constexpr qreal writeButtonRight = 11;
inline constexpr qreal editorHeight = 200;
} // namespace page

namespace board
{
inline constexpr qreal padding = 32;
inline constexpr qreal titleHeight = 32.4;
inline constexpr qreal tagGap = 17;
inline constexpr qreal tagPaddingX = 8;
inline constexpr qreal tagPaddingY = 4;
inline constexpr qreal avatarStep = 24;
inline constexpr qreal avatarOutline = 2;
inline constexpr qreal summaryTop = 14;
inline constexpr qreal summaryBottom = 28;
inline constexpr qreal progressWidth = 110;
inline constexpr qreal progressHeight = 7;
inline constexpr int columns = 4;
inline constexpr qreal laneGap = 16;
inline constexpr qreal smallestLane = 205;
inline constexpr qreal lanePadding = 10;
inline constexpr qreal laneHeight = 260;
inline constexpr qreal headTop = 2;
inline constexpr qreal headRight = 3;
inline constexpr qreal headBottom = 12;
inline constexpr qreal headLeft = 6;
inline constexpr qreal cardPadding = 16;
inline constexpr qreal cardTop = 17;
// The priority sits a little higher than the words beside it.
inline constexpr qreal priorityLift = 1.5;
inline constexpr qreal cardGap = 10;
inline constexpr qreal cardTitleTop = 13;
inline constexpr qreal cardTitleBottom = 21;
} // namespace board

namespace popup
{
inline constexpr qreal width = 420;
inline constexpr qreal padding = 16;
inline constexpr qreal rowPadding = 11;
inline constexpr qreal inputMargin = 10;
inline constexpr qreal inputHeight = 40;
inline constexpr qreal tallest = 0.7;
} // namespace popup

namespace start
{
inline constexpr qreal logoSize = 56;
inline constexpr qreal width = 320;
inline constexpr qreal lineGap = 28;
inline constexpr qreal buttonHeight = 40;
inline constexpr qreal messagePadding = 12;
// On the page in the browser, from the top of the window.
inline constexpr int pageTop = 30;
} // namespace start

} // namespace theme
