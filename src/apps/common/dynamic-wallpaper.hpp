// Shared dynamic wallpaper engine: solar position math, directory
// auto-grouping (Day/Night, Light/Dark, Base/Dark, Dawn/Day/Dusk/Night),
// dynamic.json pack loading (imported Apple .heic wallpapers), and active
// frame selection with solar or clock fallback.

#pragma once

#include <QDateTime>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

#include <limits>

namespace DynamicWallpaper
{

struct SolarPosition
{
    double altitudeDeg = 0.0;
    double azimuthDeg = 0.0;
    bool valid = false;
};

struct DynamicFrame
{
    QString filePath;
    double altitude = 0.0;
    double azimuth = 0.0;
    bool hasSolar = false;
    double timeFraction = -1.0; // [0.0, 1.0) for "h24" packs
    QString phase;              // "dawn" | "day" | "dusk" | "night" | ""
};

struct DynamicWallpaperSet
{
    QString id;
    QString name;
    QString source; // dynamic.json path or "auto:<dir>|<key>"
    QString kind;   // "solar" | "h24" | "phases" | "pair"
    int lightIndex = 0;
    int darkIndex = 0;
    QList<DynamicFrame> frames;

    bool isValid() const;
    QString lightImagePath() const;
    QString darkImagePath() const;
    QString framePath(int index) const;
};

// NOAA/Spencer solar position in UTC. Azimuth is 0=North, 90=East, 180=South, 270=West.
SolarPosition computeSolarPosition(const QDateTime& dateTime, double latitudeDeg, double longitudeDeg);

// True if latitude and longitude are finite and within [-90,90] / [-180,180].
bool isValidLocation(double latitudeDeg, double longitudeDeg);

// Scans a directory for sibling dynamic sets without modifying files.
// Records absolute canonical/file paths of grouped members in consumedPaths if non-null.
QList<DynamicWallpaperSet> scanDirectoryForDynamicSets(const QString& dirPath, QSet<QString>* consumedPaths = nullptr);

// Loads a single dynamic.json pack manifest. Relative frame paths resolve against its parent directory.
DynamicWallpaperSet loadDynamicPack(const QString& manifestPath);

// Scans <packsRoot>/*/dynamic.json and returns valid dynamic packs.
QList<DynamicWallpaperSet> scanDynamicPacksDir(const QString& packsRoot);

// Resolves either an "auto:<dir>|<key>" source or a dynamic.json manifest path.
DynamicWallpaperSet resolveDynamicSource(const QString& source);

// Finds the first dynamic set (manifest pack or auto-grouped directory set) containing filePath.
DynamicWallpaperSet findDynamicSetContainingFile(const QString& filePath, const QStringList& searchDirs);

// Returns "light", "dark", or "" if filePath matches the set's light or dark still image.
QString findMemberMode(const DynamicWallpaperSet& set, const QString& filePath);

// Picks the frame index for the given mode ("dynamic", "light", or "dark") and time/location.
int selectFrameIndex(const DynamicWallpaperSet& set, const QString& mode, const QDateTime& localDateTime,
    bool hasLocation, double latitudeDeg = std::numeric_limits<double>::quiet_NaN(),
    double longitudeDeg = std::numeric_limits<double>::quiet_NaN());

} // namespace DynamicWallpaper
