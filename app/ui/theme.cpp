#include "ui/theme.h"

#include <QApplication>
#include <QFontDatabase>
#include <QPalette>

using namespace Qt::StringLiterals;

namespace theme
{

namespace
{
bool dark = false;

const Colors lightColors{
    .pane = QColor(0xffffff),
    .navigation = QColor(0xf1f3f4),
    .raised = QColor(0xf1f3f4),
    .hover = QColor(0xeceff1),
    .pressed = QColor(0xdfe3e6),
    .selection = QColor(0xe5f0ee),
    .text = QColor(0x1b1f23),
    .secondaryText = QColor(0x646c75),
    .line = QColor(0xdfe2e5),
    .controlLine = QColor(0xc3c8cd),
    .accent = QColor(0x0f6b5c),
    .accentHover = QColor(0x0c5a4d),
    .accentPressed = QColor(0x094a3f),
    .onAccent = QColor(0xffffff),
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
    .navigation = QColor(0x1c2023),
    .raised = QColor(0x22272b),
    .hover = QColor(0x262b30),
    .pressed = QColor(0x31373d),
    .selection = QColor(0x1d302d),
    .text = QColor(0xe4e7ea),
    .secondaryText = QColor(0xa0a8b0),
    .line = QColor(0x343a40),
    .controlLine = QColor(0x4a5259),
    .accent = QColor(0x4fb8a5),
    .accentHover = QColor(0x63c6b4),
    .accentPressed = QColor(0x3fa593),
    .onAccent = QColor(0x0d1f1b),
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

QFont textFont(int size, QFont::Weight weight)
{
    QFont font(u"Inter"_s);
    font.setPixelSize(size);
    font.setWeight(weight);
    return font;
}

QFont numberFont(int size)
{
    QFont font = textFont(size);
    font.setFeature("tnum", 1);
    return font;
}

QFont headingFont(int size, QFont::Weight weight)
{
    QFont font(u"Geist"_s);
    font.setPixelSize(size);
    font.setWeight(weight);
    return font;
}

QFont bodyFont()
{
    return textFont(bodyText);
}

QFont codeFont()
{
    QFont font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    font.setPixelSize(normalText);
    return font;
}

namespace
{
// Written once with names in place of values, so light and dark cannot drift apart.
constexpr QStringView controls = uR"(
QToolTip { background: @raised; color: @text; border: 1px solid @line; padding: 4px; }
QMainWindow, QWidget[look="pane"] { background: @pane; }
QWidget[look="navigation"], QListWidget[look="navigation"] { background: @navigation; }
QWidget[look="topBar"] { background: @pane; border-bottom: 1px solid @line; }
QWidget[look="statusBar"] { background: @pane; border-top: 1px solid @line; }
QSplitter::handle { background: @line; }
QScrollArea { border: none; background: @pane; }

QLabel { color: @text; }
QLabel[look="secondary"] { color: @secondaryText; }
QLabel[look="error"] { color: @danger; }

QPushButton {
    color: @text; background: transparent; border: 1px solid transparent;
    border-radius: 4px; padding: 0 12px; min-height: 30px; max-height: 30px;
}
QPushButton:hover { background: @hover; border-color: @line; }
QPushButton:pressed { background: @pressed; }
QPushButton:focus { border-color: @accent; }
QPushButton:disabled { color: @secondaryText; background: transparent; border-color: transparent; }
QPushButton::menu-indicator { image: none; width: 0; }
QPushButton[look="main"] { background: @accent; color: @onAccent; border-color: @accent; }
QPushButton[look="main"]:hover { background: @accentHover; border-color: @accentHover; }
QPushButton[look="main"]:pressed { background: @accentPressed; }
QPushButton[look="main"]:focus { border-color: @text; }
QPushButton[look="main"]:disabled { background: @pressed; color: @secondaryText; border-color: @pressed; }
QPushButton[look="tab"] { color: @secondaryText; border-radius: 0; padding: 0 0; border: none; border-bottom: 2px solid transparent; }
QPushButton[look="tab"]:hover { color: @text; background: transparent; }
QPushButton[look="tab"]:checked { color: @accent; border-bottom-color: @accent; }
QPushButton[look="tab"]:focus { background: @hover; }
QPushButton[look="field"] { text-align: left; padding: 0 7px; }
QPushButton[look="field"][isEmpty="true"] { color: @secondaryText; }
QPushButton[look="outline"] { border-color: @controlLine; }
QPushButton[look="outline"]:focus { border-color: @accent; }
QPushButton[look="flush"] { padding: 0; border: none; }
QPushButton[look="flush"]:hover { background: transparent; color: @accent; }
QPushButton[look="flush"]:focus { color: @accent; }
QPushButton[look="input"] { text-align: left; color: @secondaryText; border-color: @controlLine; }
QPushButton[look="input"]:hover { background: @hover; }
QPushButton[look="input"]:focus { border-color: @accent; }
QPushButton[group="0"] { color: @statusGrey; }
QPushButton[group="1"] { color: @statusBlue; }
QPushButton[group="2"] { color: @statusGreen; }

QLineEdit {
    color: @text; background: @pane; border: 1px solid @controlLine; border-radius: 4px;
    padding: 0 12px; min-height: 30px; max-height: 30px;
    selection-background-color: @accent; selection-color: @onAccent;
}
QLineEdit:hover { border-color: @secondaryText; }
QLineEdit:focus { border-color: @accent; }

QListView { border: none; background: @pane; outline: none; }
QListWidget::item { color: @text; border: 1px solid transparent; border-radius: 4px; padding: 0 12px; }
QListWidget::item:hover { background: @hover; }
QListWidget::item:disabled { color: @secondaryText; background: transparent; }
QListWidget::item:selected { background: @selection; color: @text; }
QListWidget::item:selected:active:focus { border-color: @accent; }
QListWidget[look="navigation"]::item:hover:!disabled { background: @pressed; }
QListWidget[look="navigation"]::item:selected { background: @pressed; }

QWidget[look="commandMenu"] { background: @pane; border: 1px solid @controlLine; border-radius: 4px; }
QMenu { background: @pane; color: @text; border: 1px solid @controlLine; padding: 4px; }
QMenu::item { padding: 4px 24px; border-radius: 4px; }
QMenu::item:selected { background: @hover; }
QMenu::item:disabled { color: @secondaryText; }
QMenu::separator { height: 1px; background: @line; margin: 4px; }
)";

QString styleSheet()
{
    const Colors& c = colors();
    // Longer names first, so that "@accent" does not replace part of "@accentHover".
    const std::pair<QStringView, QColor> names[]{
        {u"@accentHover", c.accentHover},
        {u"@accentPressed", c.accentPressed},
        {u"@accent", c.accent},
        {u"@secondaryText", c.secondaryText},
        {u"@text", c.text},
        {u"@navigation", c.navigation},
        {u"@raised", c.raised},
        {u"@hover", c.hover},
        {u"@pressed", c.pressed},
        {u"@selection", c.selection},
        {u"@pane", c.pane},
        {u"@line", c.line},
        {u"@controlLine", c.controlLine},
        {u"@onAccent", c.onAccent},
        {u"@danger", c.danger},
        {u"@statusGrey", c.statusGrey},
        {u"@statusBlue", c.statusBlue},
        {u"@statusGreen", c.statusGreen},
    };
    QString sheet = controls.toString();
    for (const auto& [name, color] : names)
        sheet.replace(name.toString(), color.name());
    return sheet;
}
} // namespace

void loadFonts()
{
    static bool loaded = false;
    if (loaded)
        return;
    loaded = true;
    for (const QStringView font : {u"Inter-Regular", u"Inter-Medium", u"Inter-SemiBold",
                                   u"Geist-Regular", u"Geist-Medium", u"Geist-SemiBold"})
        QFontDatabase::addApplicationFont(u":/fonts/%1.ttf"_s.arg(font));
}

void apply(QApplication& app)
{
    loadFonts();
    app.setFont(textFont(normalText));
    app.setFont(headingFont(normalText, QFont::Medium), "QPushButton");
    app.setFont(textFont(normalText), "QMenu");

    QPalette palette = app.palette();
    const Colors& c = colors();
    palette.setColor(QPalette::Window, c.pane);
    palette.setColor(QPalette::Base, c.pane);
    palette.setColor(QPalette::WindowText, c.text);
    palette.setColor(QPalette::Text, c.text);
    palette.setColor(QPalette::ButtonText, c.text);
    palette.setColor(QPalette::PlaceholderText, c.secondaryText);
    palette.setColor(QPalette::Highlight, c.accent);
    palette.setColor(QPalette::HighlightedText, c.onAccent);
    app.setPalette(palette);
    app.setStyleSheet(styleSheet());
}

} // namespace theme
