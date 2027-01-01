// Native macOS Notes-style Markdown editor synced via Google Drive.

#include <QApplication>
#include <QStringList>

#include "google-token.hpp"
#include "notes-window.hpp"

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    QApplication::setDesktopFileName(QStringLiteral("mavernix-notes"));
    QApplication::setApplicationName(QStringLiteral("Notes"));

    applyMavernixInterfaceFont(app);

    if (app.arguments().contains(QStringLiteral("--quick-note")))
    {
        NotePopoutWindow* quick = NotesWindow::createStandaloneQuickNoteWindow();
        quick->show();
        return app.exec();
    }

    NotesWindow window;
    window.show();
    return app.exec();
}
