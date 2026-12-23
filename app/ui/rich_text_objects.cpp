#include "ui/rich_text_objects.h"

#include "core/adf_document.h"
#include "ui/rich_text_converter.h"
#include "ui/theme.h"

#include <QDateTime>
#include <QFontMetricsF>
#include <QLocale>
#include <QPainter>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextTable>
#include <QTimeZone>

using namespace Qt::StringLiterals;

namespace
{
QString words(const QJsonObject& node)
{
    const QString kind = adf::type(node);
    if (kind == u"date") {
        const qint64 moment = node["attrs"_L1].toObject()["timestamp"_L1].toString().toLongLong();
        // Jira stores a day as midnight UTC, so a local time zone could show the wrong day.
        return QLocale().toString(QDateTime::fromMSecsSinceEpoch(moment, QTimeZone::UTC).date(),
                                  QLocale::ShortFormat);
    }
    const QString text = adf::plainText(node);
    if (text.isEmpty())
        return adf::describe(node);
    return kind == u"status" ? text.toUpper() : text;
}

// The words around it decide the size.
QFont fontFor(const QJsonObject& node, const QTextFormat& format)
{
    return adf::type(node) == u"status" ? theme::font(theme::text::time)
                                        : format.toCharFormat().font();
}

QColor colorFor(const QJsonObject& node)
{
    const theme::Colors& colors = theme::colors();
    const QString kind = adf::type(node);
    if (kind == u"mention")
        return colors.accent;
    if (kind == u"inlineCard")
        return colors.blue;
    if (kind != u"status")
        return kind == u"emoji" || kind == u"date" ? colors.body : colors.muted;
    const QString name = node["attrs"_L1].toObject()["color"_L1].toString();
    return name == u"blue"     ? colors.blue
           : name == u"green"  ? colors.accent
           : name == u"yellow" ? colors.amber
           : name == u"red"    ? colors.red
           : name == u"purple" ? colors.purple
                               : colors.muted;
}

bool hasBackground(const QJsonObject& node)
{
    const QString kind = adf::type(node);
    return kind != u"emoji" && kind != u"inlineCard";
}

} // namespace

QSizeF RichTextObjects::intrinsicSize(QTextDocument* document, int position,
                                      const QTextFormat& format)
{
    const QJsonObject node = format.property(NodeProperty).toJsonObject();
    if (format.objectType() == RichTextDocument::LockedObject) {
        const QTextBlock block = document->findBlock(position);
        const QTextBlockFormat look = block.blockFormat();
        qreal width = document->textWidth() - look.leftMargin() - look.rightMargin() -
                      look.indent() * document->indentWidth();
        if (QTextTable* table = QTextCursor(block).currentTable()) {
            const QList<QTextLength> shares = table->format().columnWidthConstraints();
            const int column = table->cellAt(position).column();
            width = width * shares.value(column).rawValue() / 100 - 2 * theme::page::cellPaddingX;
        }
        return {std::max<qreal>(width, theme::page::lockedHeight),
                adf::type(node) == u"rule" ? theme::page::boxPadding : theme::page::lockedHeight};
    }
    const QFontMetricsF metrics(fontFor(node, format));
    const qreal padding = hasBackground(node) ? theme::board::tagPaddingX : 0;
    return {metrics.horizontalAdvance(words(node)) + padding, metrics.height()};
}

void RichTextObjects::drawObject(QPainter* painter, const QRectF& rect, QTextDocument*, int,
                                 const QTextFormat& format)
{
    const theme::Colors& colors = theme::colors();
    const QJsonObject node = format.property(NodeProperty).toJsonObject();
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);

    if (format.objectType() == RichTextDocument::LockedObject) {
        if (adf::type(node) == u"rule") {
            painter->fillRect(QRectF(rect.left(), rect.center().y(), rect.width(), 1), colors.line);
            painter->restore();
            return;
        }
        painter->setPen(Qt::NoPen);
        painter->setBrush(colors.hover);
        painter->drawRoundedRect(rect, theme::boxRadius, theme::boxRadius);
        const QFont font = theme::font(theme::text::normal);
        painter->setFont(font);
        const QFontMetricsF metrics(font);
        const QRectF inside =
            rect.adjusted(theme::bar::controlPadding, 0, -theme::bar::controlPadding, 0);
        const QString action = tr("Open in Jira");
        const qreal actionWidth = metrics.horizontalAdvance(action) + theme::bar::controlPadding;
        const bool roomForBoth = inside.width() > actionWidth * 2;
        if (roomForBoth) {
            painter->setPen(colors.accent);
            painter->drawText(inside, Qt::AlignRight | Qt::AlignVCenter, action);
        }
        painter->setPen(colors.muted);
        const qreal room = inside.width() - (roomForBoth ? actionWidth : 0);
        painter->drawText(inside, Qt::AlignLeft | Qt::AlignVCenter,
                          metrics.elidedText(adf::describe(node), Qt::ElideRight, room));
        painter->restore();
        return;
    }

    if (hasBackground(node)) {
        painter->setPen(Qt::NoPen);
        painter->setBrush(colors.hover);
        painter->drawRoundedRect(rect, theme::smallRadius, theme::smallRadius);
    }
    painter->setPen(colorFor(node));
    painter->setFont(fontFor(node, format));
    painter->drawText(rect, Qt::AlignCenter, words(node));
    painter->restore();
}
