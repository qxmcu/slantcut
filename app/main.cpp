#include "ui/main_window.h"

#include <QApplication>

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("Slantcut"));
    QApplication::setOrganizationName(QStringLiteral("Slantcut"));
    QApplication::setOrganizationDomain(QStringLiteral("io.github.qxmcu"));
    QApplication::setApplicationVersion(QStringLiteral(SLANTCUT_VERSION));
    // Wayland uses this to match the window with its menu entry and icon.
    QGuiApplication::setDesktopFileName(QStringLiteral("io.github.qxmcu.slantcut"));

    MainWindow window;
    window.show();
    return QApplication::exec();
}
