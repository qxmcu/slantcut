#include "ui/main_window.h"

#include <QAccessible>
#include <QTest>

class MainWindowTest : public QObject
{
    Q_OBJECT

private slots:
    void usesThePinnedQtVersion();
    void opensWithTitle();
    void hasAccessibleName();
};

void MainWindowTest::usesThePinnedQtVersion()
{
    QCOMPARE(QLatin1StringView(qVersion()), QLatin1StringView("6.12.1"));
}

void MainWindowTest::opensWithTitle()
{
    MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QCOMPARE(window.windowTitle(), QStringLiteral("Slantcut"));
}

void MainWindowTest::hasAccessibleName()
{
    MainWindow window;
    const QAccessibleInterface* accessible = QAccessible::queryAccessibleInterface(&window);
    QVERIFY(accessible);
    QCOMPARE(accessible->text(QAccessible::Name), QStringLiteral("Slantcut"));
}

QTEST_MAIN(MainWindowTest)
#include "main_window_test.moc"
