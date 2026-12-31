// Native era-themed macOS Finder clone for Mavernix (Phase 38A).

#include <QApplication>
#include <QFont>
#include <QUrl>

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

    QString initialPath;
    const QStringList args = app.arguments();
    if (args.size() > 1)
    {
        const QUrl url = QUrl::fromUserInput(args[1]);
        initialPath = url.isLocalFile() ? url.toLocalFile() : args[1];
    }

    FinderWindow window(&themeEngine, initialPath);
    window.show();
    return app.exec();
}
