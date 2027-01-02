#include "activity-window.hpp"
#include "app-theme.hpp"

#include <QApplication>

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    QApplication::setDesktopFileName(QStringLiteral("mavernix-activity-monitor"));
    QApplication::setApplicationName(QStringLiteral("Activity Monitor"));

    AppThemeEngine themeEngine;
    const AppThemeSpec& spec = themeEngine.spec();
    applyFinderIconTheme(spec.iconTheme);
    applyAppInterfaceFont(app, spec);
    applyAppPalette(app, spec);

    ActivityWindow window(&themeEngine);
    window.show();
    return app.exec();
}
