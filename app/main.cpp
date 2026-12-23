#include "api/saved_source.h"
#include "api/session.h"
#include "platform/window_icon.h"
#include "ui/main_window.h"
#include "ui/ticket_list_pane.h"
#include "ui/ticket_view.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QLoggingCategory>
#include <QScrollArea>
#include <QSettings>
#include <QStandardPaths>

using namespace Qt::StringLiterals;

namespace
{
// Off unless someone measures how long a start takes: QT_LOGGING_RULES=slantcut.start.debug=true
Q_LOGGING_CATEGORY(startLog, "slantcut.start", QtInfoMsg)

// Writes the time at which a part of the window is on the screen for the first time.
class FirstPaint : public QObject
{
public:
    FirstPaint(const char* name, QWidget* part) : QObject(part), m_name(name)
    {
        part->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject* part, QEvent* event) override
    {
        if (event->type() == QEvent::Paint) {
            part->removeEventFilter(this);
            // Runs after Qt has handed the picture to the system.
            QMetaObject::invokeMethod(
                this,
                [this] {
                    qCDebug(startLog, "%s %lld", m_name, QDateTime::currentMSecsSinceEpoch());
                },
                Qt::QueuedConnection);
        }
        return false;
    }

private:
    const char* m_name;
};

void measureStart(const MainWindow& window)
{
    new FirstPaint("window", window.centralWidget());
    // These stay hidden until they have something to show.
    if (auto* list = window.findChild<TicketListPane*>())
        new FirstPaint("tickets", list->findChild<QAbstractItemView*>()->viewport());
    if (auto* ticket = window.findChild<TicketView*>())
        new FirstPaint("ticket", ticket->findChild<QScrollArea*>()->widget());
}
} // namespace

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(u"Slantcut"_s);
    QApplication::setOrganizationName(u"Slantcut"_s);
    QApplication::setOrganizationDomain(u"io.github.qxmcu"_s);
    QApplication::setApplicationVersion(QStringLiteral(SLANTCUT_VERSION));
    // Wayland uses this to match the window with its menu entry and icon.
    QGuiApplication::setDesktopFileName(u"io.github.qxmcu.slantcut"_s);

    setWindowIcon();

    QCommandLineParser parser;
    const QCommandLineOption folderOption(
        u"data-folder"_s,
        QCoreApplication::translate("main", "Keep tickets and settings in this folder."),
        QCoreApplication::translate("main", "folder"));
    parser.addOption(folderOption);
    // Unknown options are left alone, because some systems add their own.
    parser.parse(QCoreApplication::arguments());
    QString folder = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (parser.isSet(folderOption)) {
        folder = QDir(parser.value(folderOption)).absolutePath();
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, folder);
    }

    std::unique_ptr<TicketSource> saved;
    if (const QString file = SavedSource::fileIn(folder);
        !MainWindow::startsWithAccount() && QFile::exists(file))
        saved = std::make_unique<SavedSource>(file);
    Session session({
        .openStore = [] { return TokenStore::open(u"Jira sign-in"_s); },
        .folder = folder,
        .savedFiles = SavedSource::filesIn(folder),
    });
    MainWindow window(session, std::move(saved), QSettings().value("site"_L1).toUrl());
    if (startLog().isDebugEnabled())
        measureStart(window);
    if (!QSettings().contains("window"_L1))
        window.resize(MainWindow::firstSize(window.screen()->availableSize()));
    window.show();
    return QApplication::exec();
}
