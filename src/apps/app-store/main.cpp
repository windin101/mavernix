// The App Store: era-themed Qt6 Widgets frontend for Arch/Manjaro repositories
// (AppStream + pamac/pacman), Flathub Flatpaks, opt-in AUR, Software Updates,
// and Mavernix GitHub apps/extensions (backend/app_store.py).
//
//   mavernix-app-store [updates|installed|extensions|search QUERY]

#include <QApplication>
#include <QFile>
#include <QFont>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>
#include <QVariantMap>

#include "app-store-window.hpp"
#include "store.hpp"

static QVariantMap read_shell_settings()
{
    const QString path = qEnvironmentVariable("DESKTOP_SHELL_SETTINGS");
    if (path.isEmpty())
    {
        return {};
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
        return {};
    }
    return QJsonDocument::fromJson(file.readAll()).object().toVariantMap();
}

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    QApplication::setDesktopFileName(QStringLiteral("mavernix-app-store"));
    QApplication::setApplicationName(QStringLiteral("App Store"));

    const QVariantMap settings = read_shell_settings();
    const QVariantMap face =
        settings.value(QStringLiteral("theme")).toMap().value(QStringLiteral("fonts")).toMap().value(QStringLiteral("interface")).toMap();
    if (face.contains(QStringLiteral("family")))
    {
        QFont font(face.value(QStringLiteral("family")).toString());
        font.setPixelSize(face.value(QStringLiteral("size"), 13).toInt());
        QApplication::setFont(font);
    }

    const QVariantMap wishes =
        settings.value(QStringLiteral("config")).toMap().value(QStringLiteral("app_store")).toMap();
    Store mavernixStore(
        wishes.value(QStringLiteral("organisation"), QStringLiteral("Mavernix")).toString(),
        wishes.value(QStringLiteral("topic"), QStringLiteral("mavernix-app")).toString(),
        wishes.value(QStringLiteral("extensions_repository"), QStringLiteral("mavernix-extensions")).toString(),
        wishes.value(QStringLiteral("apps_repository"), QStringLiteral("mavernix-apps")).toString());

    const QStringList args = app.arguments();
    const QString initialPage = args.size() > 1 ? args[1] : QString();
    const QString initialQuery = args.size() > 2 ? args.mid(2).join(QLatin1Char(' ')) : QString();

    AppStoreWindow window(&mavernixStore, initialPage, initialQuery);
    window.show();
    return app.exec();
}
