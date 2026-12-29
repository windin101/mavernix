// Native macOS Contacts-style desktop app backed by Google People API.

#include <QApplication>

#include "contacts-window.hpp"
#include "google-token.hpp"

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    QApplication::setDesktopFileName(QStringLiteral("mavernix-contacts"));
    QApplication::setApplicationName(QStringLiteral("Contacts"));

    applyMavernixInterfaceFont(app);

    ContactsWindow window;
    window.show();
    return app.exec();
}
