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

QFont fontFor(const QJsonObject& node)
{
    QFont font = theme::bodyFont();
    if (adf::type(node) == u"status") {
        font.setPixelSize(theme::smallText);
        font.setWeight(QFont::DemiBold);
    } else if (adf::type(node) == u"mention") {
        font.setWeight(QFont::Medium);
    }
    return font;
}

QColor colorFor(const QJsonObject& node)
{
    const theme::Colors& colors = theme::colors();
    const QString kind = adf::type(node);
    if (kind == u"mention")
        return colors.accent;
    if (kind == u"inlineCard")
        return colors.link;
    if (kind != u"status")
        return kind == u"emoji" || kind == u"date" ? colors.text : colors.secondaryText;
    const QString name = node["attrs"_L1].toObject()["color"_L1].toString();
    return name == u"blue"     ? colors.statusBlue
           : name == u"green"  ? colors.statusGreen
           : name == u"yellow" ? colors.statusYellow
           : name == u"red"    ? colors.statusRed
           : name == u"purple" ? colors.statusPurple
                               : colors.statusGrey;
}

bool hasBackground(const QJsonObject& node)
{
    const QString kind = adf::type(node);
    return kind != u"emoji" && kind != u"inlineCard";
}

constexpr int lockedHeight = theme::space32 + theme::space4;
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
        if (QTextTable* table = QTextCursor(block).currentTable())
            width = width / table->columns() - 2 * theme::space8 - 2;
        return {std::max<qreal>(width, theme::space32),
                qreal(adf::type(node) == u"rule" ? theme::space16 : lockedHeight)};
    }
    const QFontMetricsF metrics(fontFor(node));
    const qreal padding = hasBackground(node) ? theme::space8 : 0;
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
        painter->setBrush(colors.raised);
        painter->drawRoundedRect(rect, theme::corner, theme::corner);
        QFont font = theme::bodyFont();
        font.setPixelSize(theme::normalText);
        painter->setFont(font);
        const QFontMetricsF metrics(font);
        const QRectF inside = rect.adjusted(theme::space12, 0, -theme::space12, 0);
        const QString action = tr("Open in Jira");
        const qreal actionWidth = metrics.horizontalAdvance(action) + theme::space12;
        const bool roomForBoth = inside.width() > actionWidth * 2;
        if (roomForBoth) {
            painter->setPen(colors.accent);
            painter->drawText(inside, Qt::AlignRight | Qt::AlignVCenter, action);
        }
        painter->setPen(colors.secondaryText);
        const qreal room = inside.width() - (roomForBoth ? actionWidth : 0);
        painter->drawText(inside, Qt::AlignLeft | Qt::AlignVCenter,
                          metrics.elidedText(adf::describe(node), Qt::ElideRight, room));
        painter->restore();
        return;
    }

    if (hasBackground(node)) {
        painter->setPen(Qt::NoPen);
        painter->setBrush(colors.raised);
        painter->drawRoundedRect(rect, theme::corner, theme::corner);
    }
    painter->setPen(colorFor(node));
    painter->setFont(fontFor(node));
    painter->drawText(rect, Qt::AlignCenter, words(node));
    painter->restore();
}
