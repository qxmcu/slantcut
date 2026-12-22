#include "ui/painting.h"

#include "ui/icons.h"

#include <QCache>
#include <QFontMetricsF>
#include <QPainterPath>
#include <QStaticText>
#include <algorithm>

using namespace Qt::StringLiterals;

namespace paint
{

namespace
{
struct Metrics {
    qreal ascent;
    qreal descent;
};

// Whole numbers, so that lines are equally high on every system.
Metrics metrics(const theme::TextStyle& style)
{
    const QFontMetricsF font(theme::font(style));
    const qreal scale = theme::fontScale(style);
    return {qreal(qRound(font.ascent() * scale)), qreal(qRound(font.descent() * scale))};
}

struct Words {
    QStaticText text;
    qreal width = 0;
};

// Working out the shapes of the letters is most of the work of drawing a screen, and the same
// words are drawn again and again. Colours are not part of it, so a change of theme is quick.
const Words& prepared(const QString& words, const theme::TextStyle& style)
{
    constexpr qsizetype most = 4000;
    static QCache<std::pair<quint64, QString>, Words> known(most);
    const std::pair key(theme::id(style), words);
    if (const Words* found = known.object(key))
        return *found;
    const QFont& font = theme::font(style);
    auto* made = new Words{QStaticText(words),
                           QFontMetricsF(font).horizontalAdvance(words) * theme::fontScale(style)};
    made->text.setTextFormat(Qt::PlainText);
    made->text.prepare({}, font);
    known.insert(key, made);
    return *made;
}

qreal onPixel(const QPainter& painter, qreal y)
{
    const qreal scale = painter.device()->devicePixelRatio();
    return qRound(y * scale) / scale;
}
} // namespace

qreal width(const QString& words, const theme::TextStyle& style)
{
    return prepared(words, style).width;
}

QString elided(const QString& words, const theme::TextStyle& style, qreal width)
{
    return QFontMetricsF(theme::font(style))
        .elidedText(words, Qt::ElideRight, (width + 0.5) / theme::fontScale(style));
}

qreal lineHeight(const theme::TextStyle& style)
{
    const Metrics size = metrics(style);
    return size.ascent + size.descent;
}

void text(QPainter& painter, qreal x, qreal top, qreal height, const QString& words,
          const theme::TextStyle& style, const QColor& color)
{
    const Metrics size = metrics(style);
    const qreal baseline = top + (height - size.ascent - size.descent) / 2 + size.ascent;
    painter.setFont(theme::font(style));
    painter.setPen(color);
    const QPointF start(x, onPixel(painter, baseline));
    const qreal scale = theme::fontScale(style);
    painter.save();
    painter.translate(start);
    painter.scale(scale, scale);
    // Prepared words start at the top of the line instead of its base line.
    painter.drawStaticText(QPointF(0, -QFontMetricsF(theme::font(style)).ascent()),
                           prepared(words, style).text);
    painter.restore();
}

void box(QPainter& painter, const QRectF& place, qreal radius, const QColor& fill,
         const QColor& line)
{
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(line.isValid() ? QPen(line, 1) : QPen(Qt::NoPen));
    painter.setBrush(fill.isValid() ? QBrush(fill) : QBrush());
    const qreal inset = line.isValid() ? 0.5 : 0;
    painter.drawRoundedRect(place.adjusted(inset, inset, -inset, -inset), radius - inset,
                            radius - inset);
}

void focusRing(QPainter& painter, const QRectF& place, qreal radius)
{
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(theme::colors().accent, theme::focusLine));
    const qreal inset = theme::focusLine / 2;
    painter.drawRoundedRect(place.adjusted(inset, inset, -inset, -inset), radius - inset,
                            radius - inset);
}

void avatar(QPainter& painter, const QRectF& place, const QString& name)
{
    if (name.isEmpty())
        return;
    const theme::PersonColors colors = theme::personColors(name);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(colors.background);
    painter.drawEllipse(place);
    const theme::TextStyle& style =
        place.width() > theme::avatar ? theme::text::largeInitials : theme::text::initials;
    const QString letters = initials(name);
    text(painter, place.center().x() - width(letters, style) / 2, place.top(), place.height(),
         letters, style, colors.text);
}

void status(QPainter& painter, const QPointF& corner, StatusGroup group)
{
    const theme::Colors& colors = theme::colors();
    const QRectF place(corner, QSizeF(theme::statusDot, theme::statusDot));
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    if (group == StatusGroup::Done) {
        painter.setBrush(colors.accent);
        painter.drawEllipse(place);
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(colors.side, 1.35));
        painter.drawPolyline(QPolygonF{place.topLeft() + QPointF(3.4, 6.6),
                                       place.topLeft() + QPointF(5.6, 8.7),
                                       place.topLeft() + QPointF(9.9, 4.4)});
        painter.restore();
        return;
    }
    const QColor color = group == StatusGroup::ToDo         ? colors.muted
                         : group == StatusGroup::InProgress ? colors.blue
                                                            : colors.purple;
    if (group != StatusGroup::ToDo) {
        const QRectF inside = place.adjusted(3, 3, -3, -3);
        QPainterPath ring;
        ring.addEllipse(place);
        ring.addEllipse(inside);
        painter.fillPath(ring, colors.background);
        painter.setBrush(color);
        // Half full while someone works on it, full while it waits for a review.
        if (group == StatusGroup::InProgress)
            painter.drawPie(inside, 90 * 16, 180 * 16);
        else
            painter.drawEllipse(inside);
    }
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(color, 1));
    painter.drawEllipse(place.adjusted(0.5, 0.5, -0.5, -0.5));
    painter.restore();
}

void progress(QPainter& painter, const QRectF& place, qreal share)
{
    const theme::Colors& colors = theme::colors();
    const qreal height = 4;
    const QRectF bar(place.left(), onPixel(painter, place.center().y() - height / 2), place.width(),
                     height);
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    const auto fill = [&](const QColor& color) {
        painter.setBrush(color);
        painter.drawRoundedRect(bar.adjusted(0.25, 0.25, -0.25, -0.25), height / 2, height / 2);
    };
    fill(colors.progress);
    painter.save();
    painter.setClipRect(QRectF(bar.left(), bar.top(), bar.width() * share, bar.height()));
    fill(colors.accent);
    painter.restore();
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(colors.progressLine, 1));
    painter.drawRoundedRect(bar.adjusted(0.65, 0.65, -0.65, -0.65), 1.5, 1.5);
    painter.restore();
}

void spaceBadge(QPainter& painter, const QRectF& place, const Space& space)
{
    box(painter, place, theme::smallRadius, theme::spaceBadge());
    if (!space.icon.isEmpty()) {
        const qreal inset = (place.width() - theme::nav::badgeIcon) / 2;
        icons::draw(painter, space.icon, place.adjusted(inset, inset, -inset, -inset),
                    theme::onSpaceBadge());
        return;
    }
    // Names can start with a bracket or a quote.
    const auto first =
        std::ranges::find_if(space.name, [](QChar letter) { return letter.isLetterOrNumber(); });
    const QString letter = first == space.name.end() ? QString() : QString(first->toUpper());
    text(painter, place.center().x() - width(letter, theme::text::initials) / 2, place.top(),
         place.height(), letter, theme::text::initials, theme::onSpaceBadge());
}

Symbol typeSymbol(const TicketSummary& ticket)
{
    if (ticket.type.compare(u"bug", Qt::CaseInsensitive) == 0)
        return {u"bug"_s, &theme::Colors::red};
    return {u"square-check"_s, &theme::Colors::blue};
}

Symbol prioritySymbol(const QString& priority)
{
    const QString name = priority.toLower();
    if (name == u"highest" || name == u"high" || name == u"critical" || name == u"blocker" ||
        name == u"major")
        return {u"chevrons-up"_s, &theme::Colors::red};
    if (name == u"low" || name == u"lowest" || name == u"minor" || name == u"trivial")
        return {u"chevrons-down"_s, &theme::Colors::blue};
    // A site can have priorities of its own. Their order is not known here.
    return {u"equal"_s, name == u"medium" ? &theme::Colors::amber : &theme::Colors::muted};
}

QString initials(const QString& name)
{
    const QStringList parts = name.split(u' ', Qt::SkipEmptyParts);
    if (parts.isEmpty())
        return {};
    const QString first = parts.first().first(1);
    return (parts.size() == 1 ? first : first + parts.last().first(1)).toUpper();
}

Lines::Lines(const QString& words, const theme::TextStyle& style, qreal lineHeight, qreal width,
             bool balanced)
    : m_style(style), m_lineHeight(lineHeight * style.size)
{
    breakAt(words, width);
    const qsizetype wanted = m_lines.size();
    if (!balanced || wanted < 2)
        return;
    // The narrowest width with the same number of lines gives lines of about equal length.
    qreal narrow = 0;
    qreal wide = width;
    while (wide - narrow > 1) {
        const qreal middle = (narrow + wide) / 2;
        breakAt(words, middle);
        (m_lines.size() > wanted ? narrow : wide) = middle;
    }
    breakAt(words, wide);
}

void Lines::breakAt(const QString& words, qreal width)
{
    m_lines.clear();
    QTextLayout layout(words, theme::font(m_style));
    QTextOption option;
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    layout.setTextOption(option);
    layout.beginLayout();
    for (QTextLine line = layout.createLine(); line.isValid(); line = layout.createLine()) {
        line.setLineWidth(width / theme::fontScale(m_style));
        m_lines.append(words.sliced(line.textStart(), line.textLength()).trimmed());
    }
    layout.endLayout();
}

void Lines::draw(QPainter& painter, const QPointF& corner, const QColor& color,
                 Qt::Alignment alignment, qreal width) const
{
    qreal top = corner.y();
    for (const QString& line : m_lines) {
        const qreal inset =
            alignment & Qt::AlignHCenter ? (width - paint::width(line, m_style)) / 2 : 0;
        text(painter, corner.x() + inset, top, m_lineHeight, line, m_style, color);
        top += m_lineHeight;
    }
}

Row::Row(QPainter* painter, const QRectF& area, qreal gap)
    : m_painter(painter), m_area(area), m_gap(gap), m_left(area.left()), m_right(area.right())
{
}

QRectF Row::take(qreal width, qreal height)
{
    const QRectF place(m_left, m_area.top() + (m_area.height() - height) / 2, width, height);
    m_left += width + m_gap;
    return place;
}

QRectF Row::takeRight(qreal width, qreal height)
{
    const QRectF place(m_right - width, m_area.top() + (m_area.height() - height) / 2, width,
                       height);
    m_right -= width + m_gap;
    return place;
}

void Row::icon(const QString& name, qreal size, const QColor& color)
{
    const QRectF place = take(size, size);
    if (m_painter)
        icons::draw(*m_painter, name, place, color);
}

void Row::rightIcon(const QString& name, qreal size, const QColor& color)
{
    const QRectF place = takeRight(size, size);
    if (m_painter)
        icons::draw(*m_painter, name, place, color);
}

void Row::text(const QString& words, const theme::TextStyle& style, const QColor& color)
{
    qreal needed = width(words, style);
    QString shown = words;
    if (m_painter && needed > m_right - m_left + 0.5) {
        shown = elided(words, style, m_right - m_left);
        needed = width(shown, style);
    }
    const QRectF place = take(needed, m_area.height());
    if (m_painter)
        paint::text(*m_painter, place.left(), place.top(), place.height(), shown, style, color);
}

void Row::rightText(const QString& words, const theme::TextStyle& style, const QColor& color)
{
    const QRectF place = takeRight(width(words, style), m_area.height());
    if (m_painter)
        paint::text(*m_painter, place.left(), place.top(), place.height(), words, style, color);
}

void Row::avatar(const QString& name, qreal size)
{
    const QRectF place = take(size, size);
    if (m_painter)
        paint::avatar(*m_painter, place, name);
}

void Row::rightAvatar(const QString& name, qreal size)
{
    const QRectF place = takeRight(size, size);
    if (m_painter)
        paint::avatar(*m_painter, place, name);
}

void Row::status(StatusGroup group)
{
    const QRectF place = take(theme::statusDot, theme::statusDot);
    if (m_painter)
        paint::status(*m_painter, place.topLeft(), group);
}

void Row::count(const QString& number)
{
    const qreal words = width(number, theme::text::count);
    const QRectF place = take(words + 2 * theme::countPaddingX, theme::countHeight);
    if (!m_painter)
        return;
    box(*m_painter, place, theme::smallRadius, theme::colors().hover);
    paint::text(*m_painter, place.left() + theme::countPaddingX, place.top(), place.height(),
                number, theme::text::count, theme::colors().muted);
}

void Row::tag(const QString& words, const theme::TextStyle& style, const QColor& fill,
              const QColor& color)
{
    const qreal padding = theme::board::tagPaddingX;
    const qreal room = m_right - m_left - 2 * padding;
    const QString shown = m_painter ? elided(words, style, room) : words;
    const QRectF place =
        take(width(shown, style) + 2 * padding, lineHeight(style) + 2 * theme::board::tagPaddingY);
    if (!m_painter)
        return;
    box(*m_painter, place, theme::smallRadius, fill);
    paint::text(*m_painter, place.left() + padding, place.top(), place.height(), shown, style,
                color);
}

void Row::separator()
{
    space(theme::separatorMargin - m_gap);
    const QRectF place = take(1, theme::separatorHeight);
    space(theme::separatorMargin - m_gap);
    if (!m_painter)
        return;
    QColor color = theme::colors().muted;
    color.setAlphaF(float(theme::separatorOpacity));
    m_painter->fillRect(place, color);
}

void Row::picture(qreal size, const std::function<void(QPainter&, const QRectF&)>& draw)
{
    const QRectF place = take(size, size);
    if (m_painter)
        draw(*m_painter, place);
}

void Row::space(qreal width)
{
    m_left += width + m_gap;
}

qreal Row::used() const
{
    const qreal left = m_left - m_area.left();
    const qreal right = m_area.right() - m_right;
    return left + right - (left > 0 || right > 0 ? m_gap : 0);
}

} // namespace paint
