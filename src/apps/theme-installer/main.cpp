// The Theme Installer: makes the Sea Lion themes from the user's own copy of
// installer, with a window that shows each step.
//
//   mavernix-theme-installer [INSTALLER]
//   mavernix-theme-installer --whats-new
//
// INSTALLER (a file dropped on the program's icon) starts the window at that
// step. --whats-new, used at login (src/session/at_login.py), shows instead
// a small window with what a new import would bring the looks the user
// imported, and ends at once if there is nothing. The work is done by
// backend/import_theme.py (ImportJob); the look
// and words come from the theme's and config's [theme_installer] tables,
// through the JSON file named by DESKTOP_SHELL_SETTINGS.

#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlApplicationEngine>
#include <QQmlContext>

#include <cstdio>

#include "import-job.hpp"
#include "qml-settings-watcher.hpp"

int main(int argc, char** argv)
{
    QGuiApplication application(argc, argv);
    // The dock and the panel recognise the window by its desktop entry.
    QGuiApplication::setDesktopFileName(QStringLiteral("mavernix-theme-installer"));

    QmlSettingsWatcher settingsWatcher;
    if (!settingsWatcher.isValid())
    {
        std::fprintf(stderr, "mavernix-theme-installer: DESKTOP_SHELL_SETTINGS is not set or cannot be read.\n");
        return 1;
    }
    const QString first_argument = argc > 1 ? QString::fromLocal8Bit(argv[1]) : QString();
    const bool has_terminator = first_argument == QLatin1String("--");
    const bool whats_new = !has_terminator && first_argument == QLatin1String("--whats-new");
    const QString installer_argument = has_terminator ? (argc > 2 ? QString::fromLocal8Bit(argv[2]) : QString())
                                                      : (whats_new ? QString() : first_argument);
    const QString given =
        installer_argument.isEmpty() ? QString() : QFileInfo(installer_argument).absoluteFilePath();

    // The check runs beside the window; the first page says it is checking.
    ImportJob job;
    job.check();

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("settingsWatcher"), &settingsWatcher);
    engine.rootContext()->setContextProperty(QStringLiteral("job"), &job);
    engine.rootContext()->setContextProperty(QStringLiteral("givenInstaller"), given);
    engine.load(QUrl::fromLocalFile(
        whats_new ? QStringLiteral(QML_DIRECTORY "/WhatsNew.qml") : QStringLiteral(QML_DIRECTORY "/Main.qml")));
    if (engine.rootObjects().isEmpty())
    {
        return 1;
    }
    return application.exec();
}
