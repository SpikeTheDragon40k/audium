#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QStandardPaths>
#include <QWindow>
#include <QtQml>
#include <QtQml/QQmlExtensionPlugin>

#include <KAboutData>
#include <KLocalizedQmlContext>
#include <KLocalizedString>

#include "audium_bridge/src/library_controller.cxxqt.h"
#include "audium_bridge/src/playback_session.cxxqt.h"
#include "integration/notifier.h"
#include "integration/tray.h"
#include "sessionwiring.h"
#include "theme.h"
#ifdef AUDIUM_HAVE_MPRIS
#include "integration/mpris.h"
#endif
#include "playback/mpvplaybackbackend.h"

Q_IMPORT_QML_PLUGIN(org_audium_appPlugin)

namespace
{
// The log file (~/.local/state/audium/audium.log): a log from an earlier run
// that grew past 1 MiB is kept as audium.log.1, replacing the older one.
QString prepareLogFile()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::StateLocation);
    if (dir.isEmpty() || !QDir().mkpath(dir)) {
        return {};
    }
    const QString path = dir + QStringLiteral("/audium.log");
    if (QFileInfo(path).size() > 1024 * 1024) {
        QFile::remove(path + QStringLiteral(".1"));
        QFile::rename(path, path + QStringLiteral(".1"));
    }
    return path;
}

// Qt's message handler is process-wide by design, hence these statics.
QFile *s_logFile = nullptr;
QtMessageHandler s_previousHandler = nullptr;

// Qt and QML messages: to the log file, then on to Qt's usual output.
void logMessage(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
    static QMutex mutex;
    {
        const QMutexLocker lock(&mutex);
        if (s_logFile) {
            static const char *const levels[] = {"DEBUG", "WARN", "ERROR", "FATAL", "INFO"};
            s_logFile->write(QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs).toUtf8() + ' '
                             + levels[type] + " qt: " + message.toUtf8() + '\n');
            s_logFile->flush();
        }
    }
    if (s_previousHandler) {
        s_previousHandler(type, context, message);
    }
}
} // namespace

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);

    KLocalizedString::setApplicationDomain("audium");

    KAboutData about(QStringLiteral("audium"),
                     i18nc("@title", "Audium"),
                     QStringLiteral(AUDIUM_VERSION_STRING),
                     i18n("Offline audiobook player"),
                     KAboutLicense::GPL_V3,
                     QString(),
                     QString(),
                     QStringLiteral("https://github.com/SpikeTheDragon40k/audium"));
    // The application ID (desktop file, icon, Wayland app id) is based on
    // the code host, as Flathub requires. The data directories stay
    // "audium", from the component name above.
    about.setOrganizationDomain("spikethedragon40k.github.io");
    about.setDesktopFileName(QStringLiteral("io.github.SpikeTheDragon40k.Audium"));
    KAboutData::setApplicationData(about);
    QGuiApplication::setWindowIcon(TrayIcon::appIcon());

    // Use the desktop (Breeze) style unless the user chose another one.
    if (qEnvironmentVariableIsEmpty("QT_QUICK_CONTROLS_STYLE")) {
        QQuickStyle::setStyle(QStringLiteral("org.kde.desktop"));
    }

    // Never deleted: Qt may still log while objects are destroyed after main().
    const QString logPath = prepareLogFile();
    if (auto *logFile = new QFile(logPath);
        !logPath.isEmpty() && logFile->open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
        s_logFile = logFile;
        s_previousHandler = qInstallMessageHandler(logMessage);
    }

    // Created before the engine so they outlive every QML binding using them.
    MpvPlaybackBackend player;
    LibraryController library;
    PlaybackSession session;
    SessionWiring wiring(&player, &session);
    // Failure is shown in the UI (library.errorString); playback still works.
    if (library.open(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation),
                     QStandardPaths::writableLocation(QStandardPaths::CacheLocation),
                     logPath)) {
        session.setDatabasePath(library.getDatabasePath());
    }
    // The saved colour theme is applied before the window appears.
    Theme theme(&session);

    // Desktop integrations; each one may fail on its own (it then only logs).
    TrayIcon tray(&player, &session);
    Notifier notifier(&session);
#ifdef AUDIUM_HAVE_MPRIS
    Mpris mpris(&player, &session);
#endif

    QQmlApplicationEngine engine;
    KLocalization::setupLocalizedContext(&engine);
    engine.setInitialProperties({
        {QStringLiteral("player"), QVariant::fromValue(static_cast<PlaybackController *>(&player))},
        {QStringLiteral("library"), QVariant::fromValue(&library)},
        {QStringLiteral("session"), QVariant::fromValue(&session)},
        {QStringLiteral("tray"), QVariant::fromValue(&tray)},
    });
    engine.loadFromModule("org.audium.app", "Main");
    if (engine.rootObjects().isEmpty()) {
        return 1;
    }
    auto *window = qobject_cast<QWindow *>(engine.rootObjects().constFirst());
    tray.setWindow(window);
#ifdef AUDIUM_HAVE_MPRIS
    mpris.setWindow(window);
#endif
    return app.exec();
}
