#include "dynamic-wallpaper.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QRegularExpression>
#include <QTime>

#include <algorithm>
#include <cmath>
#include <tuple>

namespace DynamicWallpaper
{

namespace
{

constexpr double PI = 3.14159265358979323846;

double degToRad(double deg)
{
    return deg * PI / 180.0;
}

double radToDeg(double rad)
{
    return rad * 180.0 / PI;
}

double normalizeDeg360(double deg)
{
    double r = std::fmod(deg, 360.0);
    if (r < 0.0)
    {
        r += 360.0;
    }
    return r;
}

double normalizeDeg180(double deg)
{
    double r = normalizeDeg360(deg);
    if (r > 180.0)
    {
        r -= 360.0;
    }
    return r;
}

double angularDistanceRad(double alt1Deg, double az1Deg, double alt2Deg, double az2Deg)
{
    const double a1 = degToRad(alt1Deg);
    const double a2 = degToRad(alt2Deg);
    const double dz = degToRad(az1Deg - az2Deg);
    const double cosVal =
        std::clamp(std::sin(a1) * std::sin(a2) + std::cos(a1) * std::cos(a2) * std::cos(dz), -1.0, 1.0);
    return std::acos(cosVal);
}

const QStringList& staticImageFilters()
{
    static const QStringList filters = {
        QStringLiteral("*.jpg"),
        QStringLiteral("*.jpeg"),
        QStringLiteral("*.png"),
        QStringLiteral("*.webp"),
        QStringLiteral("*.bmp"),
        QStringLiteral("*.svg"),
    };
    return filters;
}

std::tuple<int, int, QString> macosSortKey(const QString& baseName)
{
    static const QRegularExpression tenRe(QStringLiteral("^10-(\\d+)(?:[\\-_]|$)"));
    static const QRegularExpression majorRe(QStringLiteral("^(\\d+)(?:[\\-_]|$)"));
    const QString lower = baseName.toLower();
    if (const auto m = tenRe.match(lower); m.hasMatch())
    {
        return {10, m.captured(1).toInt(), lower};
    }
    if (const auto m = majorRe.match(lower); m.hasMatch())
    {
        return {m.captured(1).toInt(), 0, lower};
    }
    return {0, 0, lower};
}

QString formatMacosDisplayName(const QString& baseName)
{
    QString s = baseName;
    static const QRegularExpression resSuffix(QStringLiteral("[\\-_](?:5|6)[kK]$"));
    s.remove(resSuffix);

    if (s.startsWith(QStringLiteral("10-0_10-1"), Qt::CaseInsensitive))
    {
        QString rest = s.mid(9);
        rest.replace(QLatin1Char('-'), QLatin1Char(' ')).replace(QLatin1Char('_'), QLatin1Char(' '));
        return (QStringLiteral("Cheetah / Puma ") + rest).simplified();
    }

    static const QList<std::pair<QString, QString>> classicNames = {
        {QStringLiteral("10-15"), QStringLiteral("Catalina")},
        {QStringLiteral("10-14"), QStringLiteral("Mojave")},
        {QStringLiteral("10-13"), QStringLiteral("High Sierra")},
        {QStringLiteral("10-12"), QStringLiteral("Sierra")},
        {QStringLiteral("10-11"), QStringLiteral("El Capitan")},
        {QStringLiteral("10-10"), QStringLiteral("Yosemite")},
        {QStringLiteral("10-9"), QStringLiteral("Mavericks")},
        {QStringLiteral("10-8"), QStringLiteral("Mountain Lion")},
        {QStringLiteral("10-7"), QStringLiteral("Lion")},
        {QStringLiteral("10-6"), QStringLiteral("Snow Leopard")},
        {QStringLiteral("10-5"), QStringLiteral("Leopard")},
        {QStringLiteral("10-4"), QStringLiteral("Tiger")},
        {QStringLiteral("10-3"), QStringLiteral("Panther")},
        {QStringLiteral("10-2"), QStringLiteral("Jaguar")},
    };
    for (const auto& entry : classicNames)
    {
        if (s == entry.first)
        {
            return entry.second;
        }
        if (s.startsWith(entry.first + QLatin1Char('-')) || s.startsWith(entry.first + QLatin1Char('_')))
        {
            QString rest = s.mid(entry.first.size() + 1);
            rest.replace(QLatin1Char('-'), QLatin1Char(' ')).replace(QLatin1Char('_'), QLatin1Char(' '));
            rest = rest.simplified();
            if (rest.startsWith(entry.second, Qt::CaseInsensitive))
            {
                return rest;
            }
            return (entry.second + QLatin1Char(' ') + rest).simplified();
        }
    }

    static const QRegularExpression leadingVersion(QStringLiteral("^\\d+[\\-_]"));
    s.remove(leadingVersion);
    s.replace(QLatin1Char('-'), QLatin1Char(' ')).replace(QLatin1Char('_'), QLatin1Char(' '));
    return s.simplified();
}

QString stripResTag(const QString& baseName)
{
    static const QRegularExpression resTag(QStringLiteral("[\\-_](?:5|6)[kK]$"));
    QString out = baseName;
    out.remove(resTag);
    return out;
}

QString canonicalOrAbsolute(const QString& path)
{
    const QFileInfo fi(path);
    const QString canon = fi.canonicalFilePath();
    return canon.isEmpty() ? fi.absoluteFilePath() : canon;
}

int findPhaseIndex(const DynamicWallpaperSet& set, const QString& phase)
{
    for (int i = 0; i < set.frames.size(); ++i)
    {
        if (set.frames[i].phase == phase)
        {
            return i;
        }
    }
    return -1;
}

} // namespace

bool DynamicWallpaperSet::isValid() const
{
    return !frames.isEmpty() && !source.isEmpty();
}

QString DynamicWallpaperSet::framePath(int index) const
{
    if (frames.isEmpty())
    {
        return QString();
    }
    const int clamped = qBound(0, index, static_cast<int>(frames.size()) - 1);
    return frames[clamped].filePath;
}

QString DynamicWallpaperSet::lightImagePath() const
{
    return framePath(lightIndex);
}

QString DynamicWallpaperSet::darkImagePath() const
{
    return framePath(darkIndex);
}

bool isValidLocation(double latitudeDeg, double longitudeDeg)
{
    return std::isfinite(latitudeDeg) && std::isfinite(longitudeDeg) && latitudeDeg >= -90.0 && latitudeDeg <= 90.0 &&
           longitudeDeg >= -180.0 && longitudeDeg <= 180.0;
}

SolarPosition computeSolarPosition(const QDateTime& dateTime, double latitudeDeg, double longitudeDeg)
{
    SolarPosition pos;
    if (!dateTime.isValid() || !isValidLocation(latitudeDeg, longitudeDeg))
    {
        return pos;
    }

    const QDateTime utc = dateTime.toUTC();
    const QTime t = utc.time();
    const double fracDay = (t.hour() * 3600.0 + t.minute() * 60.0 + t.second() + t.msec() / 1000.0) / 86400.0;
    // QDate::toJulianDay() is JD at 12:00 UTC of that calendar date.
    const double jd = static_cast<double>(utc.date().toJulianDay()) - 0.5 + fracDay;
    const double n = jd - 2451545.0;

    const double meanLonDeg = normalizeDeg360(280.460 + 0.9856474 * n);
    const double meanAnomRad = degToRad(normalizeDeg360(357.528 + 0.9856003 * n));
    const double eclLonRad =
        degToRad(normalizeDeg360(meanLonDeg + 1.915 * std::sin(meanAnomRad) + 0.020 * std::sin(2.0 * meanAnomRad)));
    const double obliqRad = degToRad(23.439 - 0.0000004 * n);

    const double raRad = std::atan2(std::cos(obliqRad) * std::sin(eclLonRad), std::cos(eclLonRad));
    const double decRad = std::asin(std::clamp(std::sin(obliqRad) * std::sin(eclLonRad), -1.0, 1.0));

    double gmstHours = std::fmod(18.697374558 + 24.06570982441908 * n, 24.0);
    if (gmstHours < 0.0)
    {
        gmstHours += 24.0;
    }
    const double hourAngleDeg = normalizeDeg180(gmstHours * 15.0 + longitudeDeg - radToDeg(raRad));
    const double hourAngleRad = degToRad(hourAngleDeg);
    const double latRad = degToRad(latitudeDeg);

    const double sinAlt =
        std::clamp(std::sin(latRad) * std::sin(decRad) + std::cos(latRad) * std::cos(decRad) * std::cos(hourAngleRad),
            -1.0, 1.0);
    pos.altitudeDeg = radToDeg(std::asin(sinAlt));

    const double y = -std::sin(hourAngleRad) * std::cos(decRad);
    const double x = std::sin(decRad) * std::cos(latRad) - std::cos(decRad) * std::sin(latRad) * std::cos(hourAngleRad);
    pos.azimuthDeg = normalizeDeg360(radToDeg(std::atan2(y, x)));
    pos.valid = true;
    return pos;
}

QList<DynamicWallpaperSet> scanDirectoryForDynamicSets(const QString& dirPath, QSet<QString>* consumedPaths)
{
    QList<DynamicWallpaperSet> sets;
    const QDir dir(dirPath);
    if (dirPath.isEmpty() || !dir.exists())
    {
        return sets;
    }

    const QString absDir = dir.absolutePath();
    const QFileInfoList files = dir.entryInfoList(staticImageFilters(), QDir::Files, QDir::Name);

    struct GroupEntry
    {
        QString displayBase;
        QMap<QString, QString> roles; // "dawn"|"day"|"dusk"|"night"|"light"|"dark" -> path
        QString plainPath;
    };

    static const QRegularExpression roleRe(QStringLiteral("^(.+)[\\-_](dawn|day|dusk|night|light|dark)$"),
        QRegularExpression::CaseInsensitiveOption);

    QMap<QString, GroupEntry> groups;
    for (const QFileInfo& fi : files)
    {
        const QString stripped = stripResTag(fi.completeBaseName());
        const QString fullPath = fi.absoluteFilePath();
        const auto m = roleRe.match(stripped);
        if (m.hasMatch())
        {
            const QString base = m.captured(1);
            const QString role = m.captured(2).toLower();
            const QString key = base.toLower();
            GroupEntry& entry = groups[key];
            if (entry.displayBase.isEmpty())
            {
                entry.displayBase = base;
            }
            if (!entry.roles.contains(role))
            {
                entry.roles.insert(role, fullPath);
            }
        }
    }

    // Match plain base files (e.g. 27-Golden-Gate.png) only when a "-dark" sibling exists
    // and there is no explicit "-light" or "-day" sibling.
    for (const QFileInfo& fi : files)
    {
        const QString stripped = stripResTag(fi.completeBaseName());
        if (roleRe.match(stripped).hasMatch())
        {
            continue;
        }
        const QString key = stripped.toLower();
        auto it = groups.find(key);
        if (it == groups.end())
        {
            continue;
        }
        GroupEntry& entry = it.value();
        if (entry.roles.contains(QStringLiteral("dark")) && !entry.roles.contains(QStringLiteral("light")) &&
            !entry.roles.contains(QStringLiteral("day")) && entry.plainPath.isEmpty())
        {
            entry.plainPath = fi.absoluteFilePath();
        }
    }

    const auto markConsumed = [consumedPaths](const QString& path) {
        if (consumedPaths != nullptr)
        {
            consumedPaths->insert(path);
            consumedPaths->insert(canonicalOrAbsolute(path));
        }
    };

    for (auto it = groups.cbegin(); it != groups.cend(); ++it)
    {
        const QString& key = it.key();
        const GroupEntry& entry = it.value();

        const QStringList phaseOrder = {
            QStringLiteral("dawn"),
            QStringLiteral("day"),
            QStringLiteral("dusk"),
            QStringLiteral("night"),
        };
        int phaseCount = 0;
        for (const QString& p : phaseOrder)
        {
            if (entry.roles.contains(p))
            {
                phaseCount++;
            }
        }

        DynamicWallpaperSet set;
        set.id = key;
        set.name = formatMacosDisplayName(entry.displayBase);
        set.source = QStringLiteral("auto:") + absDir + QLatin1Char('|') + key;

        if (phaseCount >= 3)
        {
            set.kind = QStringLiteral("phases");
            int dayIdx = -1;
            int nightIdx = -1;
            for (const QString& p : phaseOrder)
            {
                if (!entry.roles.contains(p))
                {
                    continue;
                }
                const QString fp = entry.roles.value(p);
                if (p == QLatin1String("day"))
                {
                    dayIdx = static_cast<int>(set.frames.size());
                }
                else if (p == QLatin1String("night"))
                {
                    nightIdx = static_cast<int>(set.frames.size());
                }
                DynamicFrame frame;
                frame.filePath = fp;
                frame.phase = p;
                set.frames.append(frame);
                markConsumed(fp);
            }
            set.lightIndex = dayIdx >= 0 ? dayIdx : 0;
            set.darkIndex = nightIdx >= 0 ? nightIdx : (static_cast<int>(set.frames.size()) - 1);
            sets.append(set);
        }
        else if (entry.roles.contains(QStringLiteral("day")) && entry.roles.contains(QStringLiteral("night")))
        {
            set.kind = QStringLiteral("pair");
            DynamicFrame dayFrame;
            dayFrame.filePath = entry.roles.value(QStringLiteral("day"));
            dayFrame.phase = QStringLiteral("day");
            DynamicFrame nightFrame;
            nightFrame.filePath = entry.roles.value(QStringLiteral("night"));
            nightFrame.phase = QStringLiteral("night");
            set.frames = {dayFrame, nightFrame};
            set.lightIndex = 0;
            set.darkIndex = 1;
            markConsumed(dayFrame.filePath);
            markConsumed(nightFrame.filePath);
            sets.append(set);
        }
        else if (entry.roles.contains(QStringLiteral("light")) && entry.roles.contains(QStringLiteral("dark")))
        {
            set.kind = QStringLiteral("pair");
            DynamicFrame lightFrame;
            lightFrame.filePath = entry.roles.value(QStringLiteral("light"));
            lightFrame.phase = QStringLiteral("day");
            DynamicFrame darkFrame;
            darkFrame.filePath = entry.roles.value(QStringLiteral("dark"));
            darkFrame.phase = QStringLiteral("night");
            set.frames = {lightFrame, darkFrame};
            set.lightIndex = 0;
            set.darkIndex = 1;
            markConsumed(lightFrame.filePath);
            markConsumed(darkFrame.filePath);
            sets.append(set);
        }
        else if (!entry.plainPath.isEmpty() && entry.roles.contains(QStringLiteral("dark")))
        {
            set.kind = QStringLiteral("pair");
            DynamicFrame lightFrame;
            lightFrame.filePath = entry.plainPath;
            lightFrame.phase = QStringLiteral("day");
            DynamicFrame darkFrame;
            darkFrame.filePath = entry.roles.value(QStringLiteral("dark"));
            darkFrame.phase = QStringLiteral("night");
            set.frames = {lightFrame, darkFrame};
            set.lightIndex = 0;
            set.darkIndex = 1;
            markConsumed(lightFrame.filePath);
            markConsumed(darkFrame.filePath);
            sets.append(set);
        }
    }

    std::sort(sets.begin(), sets.end(), [](const DynamicWallpaperSet& a, const DynamicWallpaperSet& b) {
        const auto ka = macosSortKey(a.id);
        const auto kb = macosSortKey(b.id);
        if (std::get<0>(ka) != std::get<0>(kb))
        {
            return std::get<0>(ka) > std::get<0>(kb);
        }
        if (std::get<1>(ka) != std::get<1>(kb))
        {
            return std::get<1>(ka) > std::get<1>(kb);
        }
        return a.name.localeAwareCompare(b.name) < 0;
    });

    return sets;
}

DynamicWallpaperSet loadDynamicPack(const QString& manifestPath)
{
    DynamicWallpaperSet set;
    static constexpr qint64 kMaxManifestBytes = 1024 * 1024;
    QFile file(manifestPath);
    if (manifestPath.isEmpty() || !file.open(QIODevice::ReadOnly))
    {
        return set;
    }
    if (file.size() <= 0 || file.size() > kMaxManifestBytes)
    {
        return set;
    }

    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(file.read(kMaxManifestBytes), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
    {
        return set;
    }

    const QJsonObject obj = doc.object();
    const QFileInfo manifestInfo(manifestPath);
    const QDir baseDir = manifestInfo.absoluteDir();
    const QString baseCanon = QFileInfo(baseDir.absolutePath()).canonicalFilePath();
    if (baseCanon.isEmpty())
    {
        return set;
    }

    static const QStringList kAllowedExts = {
        QStringLiteral(".png"), QStringLiteral(".jpg"), QStringLiteral(".jpeg"),
        QStringLiteral(".webp"), QStringLiteral(".heic"), QStringLiteral(".avif"),
        QStringLiteral(".bmp"),
    };

    const QJsonArray framesArr = obj.value(QStringLiteral("frames")).toArray();
    if (framesArr.isEmpty())
    {
        return set;
    }

    QMap<int, int> indexMap;
    for (int origIdx = 0; origIdx < framesArr.size(); ++origIdx)
    {
        const QJsonObject fObj = framesArr[origIdx].toObject();
        const QString relFile = fObj.value(QStringLiteral("file")).toString().trimmed();
        if (relFile.isEmpty() || relFile.contains(QLatin1Char('\0')) || QFileInfo(relFile).isAbsolute())
        {
            continue;
        }
        const QFileInfo candInfo(baseDir.absoluteFilePath(relFile));
        const QString targetCanon = candInfo.canonicalFilePath();
        if (targetCanon.isEmpty() || !targetCanon.startsWith(baseCanon + QLatin1Char('/')))
        {
            continue;
        }
        if (!QFileInfo(targetCanon).isFile())
        {
            continue;
        }
        const QString lowerTarget = targetCanon.toLower();
        bool allowedExt = false;
        for (const QString& ext : kAllowedExts)
        {
            if (lowerTarget.endsWith(ext))
            {
                allowedExt = true;
                break;
            }
        }
        if (!allowedExt)
        {
            continue;
        }

        DynamicFrame frame;
        frame.filePath = targetCanon;
        if (fObj.contains(QStringLiteral("altitude")) && fObj.contains(QStringLiteral("azimuth")))
        {
            frame.altitude = fObj.value(QStringLiteral("altitude")).toDouble();
            frame.azimuth = fObj.value(QStringLiteral("azimuth")).toDouble();
            frame.hasSolar = true;
        }
        if (fObj.contains(QStringLiteral("t")))
        {
            frame.timeFraction = fObj.value(QStringLiteral("t")).toDouble(-1.0);
        }
        frame.phase = fObj.value(QStringLiteral("phase")).toString().trimmed().toLower();

        indexMap.insert(origIdx, static_cast<int>(set.frames.size()));
        set.frames.append(frame);
    }

    if (set.frames.isEmpty())
    {
        return DynamicWallpaperSet{};
    }

    const int rawLight = obj.value(QStringLiteral("light_index")).toInt(0);
    const int rawDark = obj.value(QStringLiteral("dark_index")).toInt(static_cast<int>(framesArr.size()) - 1);
    set.lightIndex = indexMap.value(rawLight, 0);
    set.darkIndex = indexMap.value(rawDark, static_cast<int>(set.frames.size()) - 1);
    set.id = baseDir.dirName();
    set.name = obj.value(QStringLiteral("name")).toString().trimmed();
    if (set.name.isEmpty())
    {
        set.name = baseDir.dirName();
    }
    set.source = manifestInfo.absoluteFilePath();
    set.kind = obj.value(QStringLiteral("kind")).toString().trimmed().toLower();
    if (set.kind.isEmpty())
    {
        set.kind = set.frames.size() == 2 ? QStringLiteral("pair") : QStringLiteral("h24");
    }
    return set;
}

QList<DynamicWallpaperSet> scanDynamicPacksDir(const QString& packsRoot)
{
    QList<DynamicWallpaperSet> packs;
    const QDir root(packsRoot);
    if (packsRoot.isEmpty() || !root.exists())
    {
        return packs;
    }
    for (const QFileInfo& sub : root.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name))
    {
        const QString manifest = sub.absoluteFilePath() + QStringLiteral("/dynamic.json");
        if (!QFileInfo::exists(manifest))
        {
            continue;
        }
        DynamicWallpaperSet pack = loadDynamicPack(manifest);
        if (pack.isValid())
        {
            packs.append(pack);
        }
    }
    return packs;
}

DynamicWallpaperSet resolveDynamicSource(const QString& source)
{
    const QString trimmed = source.trimmed();
    if (trimmed.isEmpty())
    {
        return {};
    }
    if (trimmed.startsWith(QLatin1String("auto:")))
    {
        const QString rest = trimmed.mid(5);
        const int sep = rest.lastIndexOf(QLatin1Char('|'));
        if (sep <= 0)
        {
            return {};
        }
        const QString dirPath = rest.left(sep);
        const QString key = rest.mid(sep + 1).toLower();
        for (const DynamicWallpaperSet& set : scanDirectoryForDynamicSets(dirPath))
        {
            if (set.id.toLower() == key)
            {
                return set;
            }
        }
        return {};
    }
    return loadDynamicPack(trimmed);
}

DynamicWallpaperSet findDynamicSetContainingFile(const QString& filePath, const QStringList& searchDirs)
{
    if (filePath.isEmpty())
    {
        return {};
    }
    const QString targetCanon = canonicalOrAbsolute(filePath);
    const QFileInfo fi(filePath);
    QStringList dirs;
    if (fi.isAbsolute())
    {
        dirs.append(fi.absolutePath());
    }
    for (const QString& d : searchDirs)
    {
        if (!d.isEmpty() && !dirs.contains(d))
        {
            dirs.append(d);
        }
    }

    for (const QString& d : dirs)
    {
        const QString manifest = d + QStringLiteral("/dynamic.json");
        if (QFileInfo::exists(manifest))
        {
            const DynamicWallpaperSet pack = loadDynamicPack(manifest);
            if (pack.isValid())
            {
                for (const DynamicFrame& f : pack.frames)
                {
                    if (f.filePath == filePath || canonicalOrAbsolute(f.filePath) == targetCanon)
                    {
                        return pack;
                    }
                }
            }
        }
        for (const DynamicWallpaperSet& set : scanDirectoryForDynamicSets(d))
        {
            for (const DynamicFrame& f : set.frames)
            {
                if (f.filePath == filePath || canonicalOrAbsolute(f.filePath) == targetCanon)
                {
                    return set;
                }
            }
        }
    }
    return {};
}

QString findMemberMode(const DynamicWallpaperSet& set, const QString& filePath)
{
    if (!set.isValid() || filePath.isEmpty())
    {
        return QString();
    }
    const QString targetCanon = canonicalOrAbsolute(filePath);
    const QString lightPath = set.lightImagePath();
    if (!lightPath.isEmpty() && (lightPath == filePath || canonicalOrAbsolute(lightPath) == targetCanon))
    {
        return QStringLiteral("light");
    }
    const QString darkPath = set.darkImagePath();
    if (!darkPath.isEmpty() && (darkPath == filePath || canonicalOrAbsolute(darkPath) == targetCanon))
    {
        return QStringLiteral("dark");
    }
    return QString();
}

int selectFrameIndex(const DynamicWallpaperSet& set, const QString& mode, const QDateTime& localDateTime,
    bool hasLocation, double latitudeDeg, double longitudeDeg)
{
    if (!set.isValid())
    {
        return -1;
    }

    const QString normalizedMode = mode.trimmed().toLower();
    if (normalizedMode == QLatin1String("light"))
    {
        return qBound(0, set.lightIndex, static_cast<int>(set.frames.size()) - 1);
    }
    if (normalizedMode == QLatin1String("dark"))
    {
        return qBound(0, set.darkIndex, static_cast<int>(set.frames.size()) - 1);
    }

    const bool useSolar = hasLocation && isValidLocation(latitudeDeg, longitudeDeg) && localDateTime.isValid();
    const QTime localTime = localDateTime.isValid() ? localDateTime.time() : QTime(12, 0, 0);
    const double dayFraction = (localTime.hour() * 3600.0 + localTime.minute() * 60.0 + localTime.second()) / 86400.0;

    if (set.kind == QLatin1String("solar"))
    {
        double targetAlt = 0.0;
        double targetAz = 0.0;
        if (useSolar)
        {
            const SolarPosition pos = computeSolarPosition(localDateTime, latitudeDeg, longitudeDeg);
            targetAlt = pos.altitudeDeg;
            targetAz = pos.azimuthDeg;
        }
        else
        {
            // Smooth virtual sun arc from local time of day when no coordinates are set.
            targetAlt = -45.0 * std::cos(2.0 * PI * dayFraction);
            targetAz = std::fmod(dayFraction * 360.0, 360.0);
        }

        int bestIdx = -1;
        double bestDist = 1e9;
        for (int i = 0; i < set.frames.size(); ++i)
        {
            if (!set.frames[i].hasSolar)
            {
                continue;
            }
            const double dist = angularDistanceRad(targetAlt, targetAz, set.frames[i].altitude, set.frames[i].azimuth);
            if (dist < bestDist)
            {
                bestDist = dist;
                bestIdx = i;
            }
        }
        return bestIdx >= 0 ? bestIdx : qBound(0, set.lightIndex, static_cast<int>(set.frames.size()) - 1);
    }

    if (set.kind == QLatin1String("h24"))
    {
        int bestLeIdx = -1;
        double bestLeFrac = -1.0;
        int wrapIdx = -1;
        double wrapFrac = -1.0;

        for (int i = 0; i < set.frames.size(); ++i)
        {
            const double tf = set.frames[i].timeFraction;
            if (tf < 0.0)
            {
                continue;
            }
            if (tf > wrapFrac)
            {
                wrapFrac = tf;
                wrapIdx = i;
            }
            if (tf <= dayFraction && tf >= bestLeFrac)
            {
                bestLeFrac = tf;
                bestLeIdx = i;
            }
        }
        if (bestLeIdx >= 0)
        {
            return bestLeIdx;
        }
        if (wrapIdx >= 0)
        {
            return wrapIdx;
        }
        return qBound(0, set.lightIndex, static_cast<int>(set.frames.size()) - 1);
    }

    if (set.kind == QLatin1String("phases"))
    {
        QString wantedPhase;
        if (useSolar)
        {
            const SolarPosition nowPos = computeSolarPosition(localDateTime, latitudeDeg, longitudeDeg);
            const SolarPosition nextPos = computeSolarPosition(localDateTime.addSecs(600), latitudeDeg, longitudeDeg);
            const bool rising = nextPos.altitudeDeg > nowPos.altitudeDeg;
            if (nowPos.altitudeDeg < -6.0)
            {
                wantedPhase = QStringLiteral("night");
            }
            else if (nowPos.altitudeDeg < 10.0)
            {
                wantedPhase = rising ? QStringLiteral("dawn") : QStringLiteral("dusk");
            }
            else
            {
                wantedPhase = QStringLiteral("day");
            }
        }
        else
        {
            const int minutes = localTime.hour() * 60 + localTime.minute();
            if (minutes >= 360 && minutes < 480)
            {
                wantedPhase = QStringLiteral("dawn");
            }
            else if (minutes >= 480 && minutes < 1080)
            {
                wantedPhase = QStringLiteral("day");
            }
            else if (minutes >= 1080 && minutes < 1200)
            {
                wantedPhase = QStringLiteral("dusk");
            }
            else
            {
                wantedPhase = QStringLiteral("night");
            }
        }

        const int idx = findPhaseIndex(set, wantedPhase);
        if (idx >= 0)
        {
            return idx;
        }
        return wantedPhase == QLatin1String("night")
                   ? qBound(0, set.darkIndex, static_cast<int>(set.frames.size()) - 1)
                   : qBound(0, set.lightIndex, static_cast<int>(set.frames.size()) - 1);
    }

    // "pair" (Day/Night, Light/Dark, Base/Dark)
    if (useSolar)
    {
        const SolarPosition pos = computeSolarPosition(localDateTime, latitudeDeg, longitudeDeg);
        return pos.altitudeDeg >= -0.833 ? qBound(0, set.lightIndex, static_cast<int>(set.frames.size()) - 1)
                                         : qBound(0, set.darkIndex, static_cast<int>(set.frames.size()) - 1);
    }
    const int minutes = localTime.hour() * 60 + localTime.minute();
    const bool isDay = minutes >= 420 && minutes < 1140; // 07:00 - 19:00
    return isDay ? qBound(0, set.lightIndex, static_cast<int>(set.frames.size()) - 1)
                 : qBound(0, set.darkIndex, static_cast<int>(set.frames.size()) - 1);
}

} // namespace DynamicWallpaper
