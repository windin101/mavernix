#include "app-theme.hpp"
#include "preview-window.hpp"

#include <QApplication>

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    QApplication::setDesktopFileName(QStringLiteral("mavernix-preview"));
    QApplication::setApplicationName(QStringLiteral("Preview"));

    AppThemeEngine themeEngine;
    const AppThemeSpec& spec = themeEngine.spec();
    applyFinderIconTheme(spec.iconTheme);
    applyAppInterfaceFont(app, spec);
    applyAppPalette(app, spec);

    const QString initialPath = app.arguments().size() > 1 ? app.arguments().at(1) : QString();
    PreviewWindow window(&themeEngine, initialPath);
    window.show();
    return app.exec();
}
