// Native macOS Reminders-style desktop app backed by Google Tasks.

#include <QApplication>

#include "google-token.hpp"
#include "reminders-window.hpp"

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    QApplication::setDesktopFileName(QStringLiteral("mavernix-reminders"));
    QApplication::setApplicationName(QStringLiteral("Reminders"));

    applyMavernixInterfaceFont(app);

    RemindersWindow window;
    window.show();
    return app.exec();
}
