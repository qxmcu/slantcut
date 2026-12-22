#pragma once

#include <QColor>
#include <QFont>

// The only place that sets colours, fonts, sizes and spacing.
namespace theme
{

struct Colors {
    QColor pane;
    QColor raised;
    QColor text;
    QColor secondaryText;
    QColor line;
    QColor accent;
    QColor link;
    QColor danger;
    QColor statusGrey;
    QColor statusBlue;
    QColor statusGreen;
    QColor statusYellow;
    QColor statusRed;
    QColor statusPurple;
};

const Colors& colors();
void setDark(bool dark);
bool isDark();

// Text on Jira's own highlight colours, which are light in both themes.
QColor highlightedText();

QFont bodyFont();
QFont codeFont();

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

} // namespace theme
