// Native era-themed macOS Finder clone for Mavernix (Phase 38A).

#include <QApplication>
#include <QDir>
#include <QFont>
#include <QThreadPool>

#include "finder-info.hpp"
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
    QString getInfoPath;
    bool afterDoubleDash = false;
    const QStringList args = app.arguments().mid(1);
    for (int i = 0; i < args.size(); ++i)
    {
        const QString& arg = args[i];
        if (!afterDoubleDash && arg == QLatin1String("--"))
        {
            afterDoubleDash = true;
            continue;
        }
        if (!afterDoubleDash && arg == QLatin1String("--get-info") && i + 1 < args.size())
        {
            getInfoPath = resolveFinderLaunchPath(args[++i]);
            continue;
        }
        const QString resolved = resolveFinderLaunchPath(arg);
        if (!resolved.isEmpty())
        {
            paths.append(resolved);
        }
    }

    if (!getInfoPath.isEmpty())
    {
        applyAppPalette(app, spec);
        FinderInfoDialog info(getInfoPath, nullptr);
        info.applyTheme(spec);
        QObject::connect(&themeEngine, &FinderThemeEngine::themeChanged, &info,
                         [&app, &info](const FinderThemeSpec& next) {
                             applyAppPalette(app, next);
                             info.applyTheme(next);
                         });
        info.setAttribute(Qt::WA_DeleteOnClose, false);
        info.show();
        const int rc = app.exec();
        QThreadPool::globalInstance()->waitForDone();
        return rc;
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
