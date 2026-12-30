// Setup Assistant state management, plain.json merge helpers, and archive
// safety/integrity verification helpers.

#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>

namespace SetupStateUtil
{

struct SetupChoices
{
    QString desktopTheme;
    QString accentName;
    QStringList dockApps;
    bool dockMagnification = true;
    bool dockBadges = true;
    QString widgetPreset; // "keep", "none", "essentials", "productivity"
    bool installMailcraft = false;
};

QString setupMarkerPath();
bool isSetupComplete(const QString& markerPath = QString());
bool markSetupComplete(const QString& markerPath = QString());

QString currentDesktopName();
QStringList availableDesktopThemes();
QString plainJsonPath();
QJsonObject loadJsonObject(const QString& path);
bool writeJsonAtomic(const QString& path, const QJsonObject& obj);

QJsonObject mergeSetupIntoPlainJson(const QJsonObject& existing, const SetupChoices& choices,
                                    const QString& screenName, int screenWidth);

bool verifySha256(const QByteArray& bytes, const QString& expectedHex);
QString parseSha256ForFilename(const QByteArray& sha256SumsContent, const QString& filename);
bool isSafeTarEntryPath(const QString& entryPath);
bool isSafeTarListingLine(const QString& verboseLine);

} // namespace SetupStateUtil
