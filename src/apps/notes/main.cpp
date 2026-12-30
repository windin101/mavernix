// Native macOS Notes-style Markdown editor synced via Google Drive.

#include <QApplication>

#include "google-token.hpp"
#include "notes-window.hpp"

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    QApplication::setDesktopFileName(QStringLiteral("mavernix-notes"));
    QApplication::setApplicationName(QStringLiteral("Notes"));

    applyMavernixInterfaceFont(app);

    NotesWindow window;
    window.show();
    return app.exec();
}
