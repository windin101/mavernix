// Native era-themed macOS Finder clone for Mavernix (Phase 38A).

#include <QApplication>
#include <QDir>
#include <QFont>
#include <QThreadPool>

#include "finder-ops.hpp"
#include "finder-theme.hpp"
#include "finder-window.hpp"

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    QApplication::setDesktopFileName(QStringLiteral("mavernix-finder"));
    QApplication::setApplicationName(QStringLiteral("Finder"));

    FinderThemeEngine themeEngine;
    const FinderThemeSpec& spec = themeEngine.spec();
    applyFinderIconTheme(spec.iconTheme);
    if (!spec.fontFamily.isEmpty())
    {
        QFont font(spec.fontFamily);
        font.setPixelSize(spec.fontPixelSize);
        QApplication::setFont(font);
    }

    QStringList paths;
    bool afterDoubleDash = false;
    const QStringList args = app.arguments().mid(1);
    for (const QString& arg : args)
    {
        if (!afterDoubleDash && arg == QLatin1String("--"))
        {
            afterDoubleDash = true;
            continue;
        }
        const QString resolved = resolveFinderLaunchPath(arg);
        if (!resolved.isEmpty())
        {
            paths.append(resolved);
        }
    }

    const QString initialPath = paths.isEmpty() ? QString() : paths.first();
    FinderWindow window(&themeEngine, initialPath);
    for (int i = 1; i < paths.size(); ++i)
    {
        if (QDir(paths[i]).exists())
        {
            window.openNewTab(paths[i]);
        }
    }
    window.show();
    const int rc = app.exec();
    QThreadPool::globalInstance()->waitForDone();
    return rc;
}
