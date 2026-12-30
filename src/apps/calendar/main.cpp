// Native macOS Calendar-style desktop app backed by Google Calendar API v3.

#include <QApplication>

#include "calendar-window.hpp"
#include "google-token.hpp"

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    QApplication::setDesktopFileName(QStringLiteral("mavernix-calendar"));
    QApplication::setApplicationName(QStringLiteral("Calendar"));

    applyMavernixInterfaceFont(app);

    CalendarWindow window;
    window.show();
    return app.exec();
}
