#include "app-theme.hpp"
#include "calculator-window.hpp"

#include <QApplication>

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    QApplication::setDesktopFileName(QStringLiteral("mavernix-calculator"));
    QApplication::setApplicationName(QStringLiteral("Calculator"));

    AppThemeEngine themeEngine;
    const AppThemeSpec& spec = themeEngine.spec();
    applyFinderIconTheme(spec.iconTheme);
    applyAppInterfaceFont(app, spec);
    applyAppPalette(app, spec);

    CalculatorWindow window(&themeEngine);
    window.show();
    return app.exec();
}
