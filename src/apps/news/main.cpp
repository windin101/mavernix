// Mavernix News: era-themed Qt6 Widgets open news aggregator with
// multi-country source selection (NZ, AU, CA, UK, IE, International),
// magazine grid layout, Reader Mode, offline saved stories, and local ranking.
//
//   mavernix-news [top|saved|history|search QUERY]

#include <QApplication>
#include <QFile>
#include <QFont>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>
#include <QVariantMap>

#include "news-store.hpp"
#include "news-window.hpp"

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
    QApplication::setDesktopFileName(QStringLiteral("mavernix-news"));
    QApplication::setApplicationName(QStringLiteral("News"));

    const QVariantMap settings = read_shell_settings();
    const QVariantMap face =
        settings.value(QStringLiteral("theme")).toMap().value(QStringLiteral("fonts")).toMap().value(QStringLiteral("interface")).toMap();
    if (face.contains(QStringLiteral("family")))
    {
        QFont font(face.value(QStringLiteral("family")).toString());
        font.setPixelSize(face.value(QStringLiteral("size"), 13).toInt());
        QApplication::setFont(font);
    }

    NewsBackend::NewsStore store;
    const QStringList args = app.arguments();
    const QString initialView = args.size() > 1 ? args[1] : QString();
    const QString initialQuery = args.size() > 2 ? args.mid(2).join(QLatin1Char(' ')) : QString();

    NewsWindow window(&store, initialView, initialQuery);
    window.show();
    return app.exec();
}
