#include "ui/theme.h"

#include <QFontDatabase>

namespace theme
{

namespace
{
bool dark = false;

const Colors lightColors{
    .pane = QColor(0xffffff),
    .raised = QColor(0xf1f3f4),
    .text = QColor(0x1b1f23),
    .secondaryText = QColor(0x646c75),
    .line = QColor(0xdfe2e5),
    .accent = QColor(0x0f6b5c),
    .link = QColor(0x0f6b5c),
    .danger = QColor(0xb3261e),
    .statusGrey = QColor(0x59616a),
    .statusBlue = QColor(0x1f5fa8),
    .statusGreen = QColor(0x24703a),
    .statusYellow = QColor(0x855600),
    .statusRed = QColor(0xb3261e),
    .statusPurple = QColor(0x6b46b0),
};

const Colors darkColors{
    .pane = QColor(0x16191c),
    .raised = QColor(0x22272b),
    .text = QColor(0xe4e7ea),
    .secondaryText = QColor(0xa0a8b0),
    .line = QColor(0x343a40),
    .accent = QColor(0x4fb8a5),
    .link = QColor(0x5cc4b1),
    .danger = QColor(0xf28b82),
    .statusGrey = QColor(0xaab2ba),
    .statusBlue = QColor(0x82b4f0),
    .statusGreen = QColor(0x7cc98f),
    .statusYellow = QColor(0xe0b050),
    .statusRed = QColor(0xf28b82),
    .statusPurple = QColor(0xb89cf0),
};
} // namespace

const Colors& colors()
{
    return dark ? darkColors : lightColors;
}

void setDark(bool useDark)
{
    dark = useDark;
}

bool isDark()
{
    return dark;
}

QColor highlightedText()
{
    return lightColors.text;
}

QFont bodyFont()
{
    QFont font;
    font.setPixelSize(bodyText);
    return font;
}

QFont codeFont()
{
    QFont font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    font.setPixelSize(normalText);
    return font;
}

} // namespace theme
