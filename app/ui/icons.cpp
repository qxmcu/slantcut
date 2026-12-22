#include "ui/icons.h"

#include <QFile>
#include <QHash>
#include <QPixmap>
#include <QSvgRenderer>

using namespace Qt::StringLiterals;

namespace icons
{

namespace
{
QByteArray shape(const QString& name)
{
    QFile file(u":/icons/%1.svg"_s.arg(name));
    if (!file.open(QIODevice::ReadOnly))
        qWarning("The icon %s is missing", qPrintable(name));
    return file.readAll();
}

// Pictures are kept, because drawing the shapes again for every row would slow scrolling down.
const QPixmap& picture(const QString& name, qreal size, qreal scale, const QColor& color)
{
    static QHash<QString, QPixmap> made;
    const QString key = u"%1 %2 %3 %4"_s.arg(name).arg(size).arg(scale).arg(color.rgba());
    auto found = made.find(key);
    if (found != made.end())
        return *found;
    QByteArray svg = shape(name);
    svg.replace("#000", color.name().toLatin1());
    QSvgRenderer renderer(svg);
    QPixmap pixmap(qRound(size * scale), qRound(size * scale));
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    renderer.render(&painter);
    painter.end();
    pixmap.setDevicePixelRatio(scale);
    return *made.insert(key, pixmap);
}

void drawPicture(QPainter& painter, const QString& name, const QRectF& place, const QColor& color)
{
    const qreal scale = painter.device()->devicePixelRatio();
    // Whole screen pixels keep thin lines sharp.
    const QPointF corner(qRound(place.x() * scale) / scale, qRound(place.y() * scale) / scale);
    painter.drawPixmap(corner, picture(name, place.width(), scale, color));
}
} // namespace

void draw(QPainter& painter, const QString& name, const QRectF& place, const QColor& color)
{
    drawPicture(painter, name, place, color);
}

void drawLogo(QPainter& painter, const QRectF& place)
{
    drawPicture(painter, u"logo"_s, place, Qt::white);
}

} // namespace icons
