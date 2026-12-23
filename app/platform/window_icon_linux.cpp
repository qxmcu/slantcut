#include "platform/window_icon.h"

#include <QGuiApplication>
#include <QIcon>
#include <QPainter>
#include <QPixmap>
#include <QSvgRenderer>

using namespace Qt::StringLiterals;

// An AppImage does not install its menu entry, so desktops cannot find the icon by its name.
void setWindowIcon()
{
    QSvgRenderer logo(u":/icons/logo.svg"_s);
    QIcon icon;
    for (const int size : {16, 32, 48, 128}) {
        QPixmap picture(size, size);
        picture.fill(Qt::transparent);
        QPainter painter(&picture);
        logo.render(&painter);
        painter.end();
        icon.addPixmap(picture);
    }
    QGuiApplication::setWindowIcon(icon);
}
