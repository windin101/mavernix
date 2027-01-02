// The desktop's settings window.
//
//   mavernix-settings [PANE]
//
// Shows the overview of all panes, or the pane named ("dock", "desktop").
// The session's settings are found through DESKTOP_SHELL_SETTINGS.

#include <QApplication>
#include <QTimer>
#include <QFont>

#include "app-theme.hpp"
#include "choices.hpp"
#include "network-pane.hpp"
#include "settings-controls.hpp"
#include "settings-window.hpp"

int main(int argc, char** argv)
{
    QApplication application(argc, argv);
    // The dock and the panel recognise the windows by their desktop entry.
    QApplication::setDesktopFileName(QStringLiteral("mavernix-settings"));

    AppThemeEngine themeEngine;
    Choices choices;
    applyFinderIconTheme(themeEngine.spec().iconTheme);
    applyAppPalette(application, themeEngine.spec());
    application.setStyleSheet(SettingsUI::eraScrollBarStyleSheet(application.palette(), choices.runningDesktop()));
    applyAppInterfaceFont(application, themeEngine.spec());
    SettingsWindow window(choices);
    window.applyLiveTheme(themeEngine.spec());
    QObject::connect(&themeEngine, &AppThemeEngine::themeChanged, &window,
        [&application, &window](const AppThemeSpec& spec) {
            applyFinderIconTheme(spec.iconTheme);
            applyAppInterfaceFont(application, spec);
            applyAppPalette(application, spec);
            application.setStyleSheet(SettingsUI::eraScrollBarStyleSheet(application.palette(), spec.desktopName));
            window.applyLiveTheme(spec);
        });
    const QStringList arguments = application.arguments();
    if (arguments.size() > 1)
    {
        window.showPane(arguments[1]);
    }
    window.show();
    // "network join-hidden": straight to joining a hidden network.
    if (arguments.size() > 2 && arguments[2] == QLatin1String("join-hidden"))
    {
        if (auto* network = window.findChild<NetworkPane*>())
        {
            QTimer::singleShot(0, network, &NetworkPane::joinHidden);
        }
    }

    return application.exec();
}
