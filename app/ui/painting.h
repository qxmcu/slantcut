#pragma once

#include "core/ticket.h"
#include "ui/theme.h"

#include <QPainter>
#include <QTextLayout>
#include <functional>

// Drawing shared by every screen, so that a status or a person looks the same everywhere.
namespace paint
{

qreal width(const QString& words, const theme::TextStyle& style);
QString elided(const QString& words, const theme::TextStyle& style, qreal width);
qreal lineHeight(const theme::TextStyle& style);
// Draws one line in the middle of the given height.
void text(QPainter& painter, qreal x, qreal top, qreal height, const QString& words,
          const theme::TextStyle& style, const QColor& color);

void box(QPainter& painter, const QRectF& place, qreal radius, const QColor& fill,
         const QColor& line = {});
// The same without its middle, for a shadow under something that covers the middle anyway.
void shadow(QPainter& painter, const QRectF& place, qreal radius, const QColor& color);
void focusRing(QPainter& painter, const QRectF& place, qreal radius);
void avatar(QPainter& painter, const QRectF& place, const QString& name);
void status(QPainter& painter, const QPointF& corner, StatusGroup group);
void progress(QPainter& painter, const QRectF& place, qreal share);

void spaceBadge(QPainter& painter, const QRectF& place, const Space& space);

struct Symbol {
    QString icon;
    theme::Role color;
};
Symbol typeSymbol(const TicketSummary& ticket);
Symbol prioritySymbol(const QString& priority);

QString initials(const QString& name);

// Words broken into lines, for titles.
class Lines
{
public:
    Lines(const QString& words, const theme::TextStyle& style, qreal lineHeight, qreal width,
          bool balanced = false);

    qreal height() const
    {
        return qreal(m_lines.size()) * m_lineHeight;
    }
    void draw(QPainter& painter, const QPointF& corner, const QColor& color,
              Qt::Alignment alignment = Qt::AlignLeft, qreal width = 0) const;

private:
    void breakEvenly(const QString& words, qreal width, bool balanced);
    void breakAt(const QString& words, qreal width);

    theme::TextStyle m_style;
    qreal m_lineHeight;
    QStringList m_lines;
};

// Places things next to each other with an even gap, all in the middle of the height. Things on
// the right are placed first, so that words on the left can use the room that remains. Without
// a painter it only measures.
class Row
{
public:
    Row(QPainter* painter, const QRectF& area, qreal gap);

    void icon(const QString& name, qreal size, const QColor& color);
    void text(const QString& words, const theme::TextStyle& style, const QColor& color);
    void avatar(const QString& name, qreal size);
    void status(StatusGroup group);
    void count(const QString& number);
    void tag(const QString& words, const theme::TextStyle& style, const QColor& fill,
             const QColor& color);
    void separator();
    void picture(qreal size, const std::function<void(QPainter&, const QRectF&)>& draw);
    void space(qreal width);

    void rightIcon(const QString& name, qreal size, const QColor& color);
    void rightText(const QString& words, const theme::TextStyle& style, const QColor& color);
    void rightAvatar(const QString& name, qreal size);

    // The room taken from both sides, without a gap at the end.
    qreal used() const;

    // Room for something drawn by the caller.
    QRectF takeRight(qreal width, qreal height);

private:
    QRectF take(qreal width, qreal height);

    QPainter* m_painter;
    QRectF m_area;
    qreal m_gap;
    qreal m_left;
    qreal m_right;
};

} // namespace paint
