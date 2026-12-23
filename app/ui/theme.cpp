#include "ui/theme.h"

#include <QApplication>
#include <QFontDatabase>
#include <QHash>
#include <QPalette>
#include <QToolTip>

using namespace Qt::StringLiterals;

namespace theme
{

namespace
{
bool dark = false;

const Colors darkColors{
    .background = QColor(0x151619),
    .side = QColor(0x101114),
    .line = QColor(0x292b30),
    .hover = QColor(0x212327),
    .card = QColor(0x1c1e22),
    .text = QColor(0xf0f1f4),
    .muted = QColor(0xa0a5b0),
    .body = QColor(0xcdd0d8),
    .accent = QColor(0x66dabb),
    .select = QColor(0x19312e),
    .red = QColor(0xff9284),
    .blue = QColor(0x80b5ff),
    .purple = QColor(0xb79afa),
    .amber = QColor(0xedbb65),
    .progress = QColor(0x3b3b3b),
    .progressLine = QColor(0x858585),
};

const Colors lightColors{
    .background = QColor(0xffffff),
    .side = QColor(0xf8f9fa),
    .line = QColor(0xe7e8ec),
    .hover = QColor(0xeff0f3),
    .card = QColor(0xffffff),
    .text = QColor(0x191b21),
    .muted = QColor(0x656b77),
    .body = QColor(0x393e49),
    .accent = QColor(0x087968),
    .select = QColor(0xe5f5f0),
    .red = QColor(0xc03e32),
    .blue = QColor(0x286bc1),
    .purple = QColor(0x7953c8),
    .amber = QColor(0x975d00),
    .progress = QColor(0xefefef),
    .progressLine = QColor(0x76, 0x76, 0x76, 0x80),
};

const PersonColors people[]{
    {QColor(0xd3c3fa), QColor(0x53388e)}, {QColor(0xffcfb2), QColor(0x914123)},
    {QColor(0xb4dafa), QColor(0x215580)}, {QColor(0xb4e4db), QColor(0x216154)},
    {QColor(0xf2c2d8), QColor(0x8a3653)},
};

QFont makeFont(const TextStyle& style)
{
    QFont font(style.family == Family::Inter ? u"Inter Variable"_s : u"Geist"_s);
    const qreal scale = fontScale(style);
    font.setPixelSize(qRound(style.size / scale));
    font.setVariableAxis("wght", float(style.weight));
    font.setLetterSpacing(QFont::AbsoluteSpacing, style.spacing / scale);
    // Text keeps the same width on every system and at every scale.
    font.setHintingPreference(QFont::PreferNoHinting);
    if (style.tabular)
        font.setFeature("tnum", 1);
    return font;
}
} // namespace

qreal fontScale(const TextStyle& style)
{
    return style.size == qRound(style.size) ? 1 : 0.5;
}

const Colors& colors()
{
    return colors(dark);
}

const Colors& colors(bool isDarkTheme)
{
    return isDarkTheme ? darkColors : lightColors;
}

void setDark(bool useDark)
{
    dark = useDark;
}

bool isDark()
{
    return dark;
}

PersonColors personColors(const QString& name)
{
    // These numbers give the people in the sample tickets the colours they have in the design.
    quint32 sum = 40;
    for (const QChar c : name)
        sum = sum * 51 + c.unicode();
    return people[sum % std::size(people)];
}

QColor closest(const QColor& chosen)
{
    const Colors& now = colors();
    if (!chosen.isValid() || chosen.hsvSaturationF() < 0.25F)
        return now.muted;
    const int hue = chosen.hsvHue();
    if (hue < 20 || hue >= 320)
        return now.red;
    if (hue < 70)
        return now.amber;
    if (hue < 185)
        return now.accent;
    return hue < 245 ? now.blue : now.purple;
}

QColor highlightedText()
{
    return lightColors.text;
}

QColor spaceBadge()
{
    return QColor(0x3179db);
}

QColor onSpaceBadge()
{
    return QColor(0xffffff);
}

QColor backdrop()
{
    return QColor(0, 0, 0, 0x77);
}

QColor cardShadow()
{
    return QColor(0, 0, 0, 3);
}

void loadFonts()
{
    static bool loaded = false;
    if (loaded)
        return;
    loaded = true;
    for (const QStringView font : {u"Inter", u"Geist"})
        QFontDatabase::addApplicationFont(u":/fonts/%1.ttf"_s.arg(font));
    QApplication::setFont(theme::font(text::normal));
}

quint64 id(const TextStyle& style)
{
    return quint64(style.size * 10) << 32 | quint64(style.weight) << 16 |
           quint64(-style.spacing * 1000) << 2 | quint64(style.family == Family::Geist) << 1 |
           quint64(style.tabular);
}

const QFont& font(const TextStyle& style)
{
    static QHash<quint64, QFont> made;
    const quint64 key = id(style);
    auto found = made.find(key);
    if (found == made.end())
        found = made.insert(key, makeFont(style));
    return *found;
}

QFont codeFont()
{
    QFont font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    font.setPixelSize(qRound(text::normal.size));
    return font;
}

void apply(QApplication& app)
{
    loadFonts();
    const Colors& c = colors();
    QPalette palette;
    palette.setColor(QPalette::Window, c.background);
    palette.setColor(QPalette::Base, c.background);
    palette.setColor(QPalette::Button, c.background);
    palette.setColor(QPalette::WindowText, c.text);
    palette.setColor(QPalette::Text, c.text);
    palette.setColor(QPalette::ButtonText, c.text);
    palette.setColor(QPalette::PlaceholderText, c.muted);
    palette.setColor(QPalette::Highlight, c.accent);
    palette.setColor(QPalette::HighlightedText, c.side);
    palette.setColor(QPalette::ToolTipBase, c.card);
    palette.setColor(QPalette::ToolTipText, c.text);
    app.setPalette(palette);
    QToolTip::setPalette(palette);
    QToolTip::setFont(font(text::meta));
}

} // namespace theme
