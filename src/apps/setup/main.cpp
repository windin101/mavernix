// First-login Setup Assistant for Mavernix.

#include <QApplication>

#include "google-token.hpp"
#include "setup-window.hpp"

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    QApplication::setDesktopFileName(QStringLiteral("mavernix-setup"));
    QApplication::setApplicationName(QStringLiteral("Setup Assistant"));

    applyMavernixInterfaceFont(app);

    SetupWindow window;
    window.show();
    return app.exec();
}
