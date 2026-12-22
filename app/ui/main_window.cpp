#include "ui/main_window.h"

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("Slantcut"));
    setAccessibleName(QStringLiteral("Slantcut"));
    resize(1360, 860);
}
