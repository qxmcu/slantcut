#pragma once

#include <QColor>
#include <QFont>

class QApplication;

// The only place that sets colours, fonts, sizes and spacing.
namespace theme
{

struct Colors {
    QColor pane;
    QColor navigation;
    QColor raised;
    QColor hover;
    QColor pressed;
    QColor selection;
    QColor text;
    QColor secondaryText;
    QColor line;
    QColor controlLine;
    QColor accent;
    QColor accentHover;
    QColor accentPressed;
    QColor onAccent;
    QColor link;
    QColor danger;
    QColor statusGrey;
    QColor statusBlue;
    QColor statusGreen;
    QColor statusYellow;
    QColor statusRed;
    QColor statusPurple;
};

// Call before making any window, so that the first text does not search for a missing font.
void loadFonts();
// Sets the look of every standard control.
void apply(QApplication& app);

const Colors& colors();
void setDark(bool dark);
bool isDark();

// Text on Jira's own highlight colours, which are light in both themes.
QColor highlightedText();

// Inter, for lists, fields, descriptions and comments.
QFont textFont(int size, QFont::Weight weight = QFont::Normal);
// The same with digits of equal width, for ticket keys, dates and times.
QFont numberFont(int size);
// Geist, for ticket titles, section headings, navigation and buttons.
QFont headingFont(int size, QFont::Weight weight = QFont::DemiBold);
QFont bodyFont();
QFont codeFont();

// Values of the "look" property, which picks the style of a control.
inline constexpr char look[] = "look";

inline constexpr int smallText = 12;
inline constexpr int normalText = 13;
inline constexpr int bodyText = 14;
inline constexpr int titleText = 21;

inline constexpr int space4 = 4;
inline constexpr int space8 = 8;
inline constexpr int space12 = 12;
inline constexpr int space16 = 16;
inline constexpr int space24 = 24;
inline constexpr int space32 = 32;

inline constexpr int corner = 4;
inline constexpr int selectionBar = 3;

inline constexpr int controlHeight = 32;
inline constexpr int topBarHeight = 56;
inline constexpr int statusBarHeight = 32;
inline constexpr int listRowHeight = 56;
inline constexpr int logoSize = 24;
inline constexpr int searchWidth = 520;
inline constexpr int navigationWidth = 196;
inline constexpr int listWidth = 392;
inline constexpr int ticketWidth = 556;
inline constexpr int detailsWidth = 216;
inline constexpr int smallestPane = 160;
inline constexpr int editorHeight = 240;
inline constexpr int commandMenuWidth = 520;
inline constexpr int commandMenuHeight = 360;
inline constexpr int windowWidth = 1360;
inline constexpr int windowHeight = 860;

} // namespace theme
