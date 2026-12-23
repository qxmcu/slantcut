#pragma once

#include <QColor>
#include <QPainter>
#include <QString>

// Lucide icons, drawn from their own shapes in any colour.
namespace icons
{

void draw(QPainter& painter, const QString& name, const QRectF& place, const QColor& color);
void drawLogo(QPainter& painter, const QRectF& place);

} // namespace icons
