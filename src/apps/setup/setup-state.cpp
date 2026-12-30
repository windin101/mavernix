#include "setup-state.hpp"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSet>
#include <QTimeZone>

#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace
{

bool writeBytesAtomic(const QString& path, const QByteArray& bytes)
{
    const QFileInfo info(path);
    if (!QDir().mkpath(info.absolutePath()))
    {
        return false;
    }

    int fd = -1;
    QByteArray tmpNative;
    for (int attempt = 0; attempt < 8; ++attempt)
    {
        const quint64 randVal = QRandomGenerator::system()->generate64();
        const QString tmpPath = QStringLiteral("%1.tmp.%2").arg(path).arg(randVal, 16, 16, QLatin1Char('0'));
        tmpNative = QFile::encodeName(tmpPath);
        fd = ::open(tmpNative.constData(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0644);
        if (fd >= 0 || errno != EEXIST)
        {
            break;
        }
    }
    if (fd < 0)
    {
        return false;
    }

    const char* ptr = bytes.constData();
    qint64 remaining = bytes.size();
    while (remaining > 0)
    {
        const ssize_t written = ::write(fd, ptr, static_cast<size_t>(remaining));
        if (written < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            ::close(fd);
            ::unlink(tmpNative.constData());
            return false;
        }
        ptr += written;
        remaining -= written;
    }
    ::fsync(fd);
    if (::close(fd) != 0)
    {
        ::unlink(tmpNative.constData());
        return false;
    }
    const QByteArray finalNative = QFile::encodeName(path);
    if (::rename(tmpNative.constData(), finalNative.constData()) != 0)
    {
        ::unlink(tmpNative.constData());
        return false;
    }
    return true;
}

QJsonObject makeWidgetItem(const QString& id, const QString& type, const QString& size, const QString& screen,
                           int x, int y)
{
    QJsonObject item;
    item.insert(QStringLiteral("id"), id);
    item.insert(QStringLiteral("type"), type);
    item.insert(QStringLiteral("size"), size);
    item.insert(QStringLiteral("screen"), screen);
    item.insert(QStringLiteral("x"), x);
    item.insert(QStringLiteral("y"), y);
    item.insert(QStringLiteral("config"), QJsonObject());
    return item;
}

bool validAccentName(const QString& name)
{
    static const QSet<QString> kValid = {
        QStringLiteral("blue"), QStringLiteral("purple"), QStringLiteral("pink"), QStringLiteral("red"),
        QStringLiteral("orange"), QStringLiteral("yellow"), QStringLiteral("green"), QStringLiteral("graphite"),
    };
    return kValid.contains(name);
}

} // namespace

namespace SetupStateUtil
{

QString setupMarkerPath()
{
    return QDir::homePath() + QStringLiteral("/.config/mavernix/setup-complete");
}

bool isSetupComplete(const QString& markerPath)
{
    const QString path = markerPath.isEmpty() ? setupMarkerPath() : markerPath;
    return QFileInfo::exists(path);
}

bool markSetupComplete(const QString& markerPath)
{
    const QString path = markerPath.isEmpty() ? setupMarkerPath() : markerPath;
    const QString stamp = QDateTime::currentDateTimeUtc().toTimeZone(QTimeZone::UTC).toString(Qt::ISODate);
    const QByteArray payload = QStringLiteral("completed=%1\nversion=0.8.2\n").arg(stamp).toUtf8();
    return writeBytesAtomic(path, payload);
}

QString currentDesktopName()
{
    QFile file(QDir::homePath() + QStringLiteral("/.config/mavernix/desktop"));
    if (file.open(QIODevice::ReadOnly))
    {
        const QString name = QString::fromUtf8(file.readAll()).trimmed();
        if (!name.isEmpty())
        {
            return name;
        }
    }
    return QStringLiteral("big-sur");
}

QStringList availableDesktopThemes()
{
    QSet<QString> found;
    const QStringList dirs = {
        QStringLiteral("/usr/share/mavernix/config"),
        QDir::homePath() + QStringLiteral("/.config/mavernix"),
    };
    for (const QString& dirPath : dirs)
    {
        QDir dir(dirPath);
        if (!dir.exists())
        {
            continue;
        }
        const QFileInfoList files = dir.entryInfoList({QStringLiteral("*.toml")}, QDir::Files);
        for (const QFileInfo& info : files)
        {
            const QString stem = info.completeBaseName();
            if (!stem.isEmpty() && stem != QLatin1String("plain"))
            {
                found.insert(stem);
            }
        }
    }
    QStringList sorted = found.values();
    sorted.sort(Qt::CaseInsensitive);
    return sorted;
}

QString plainJsonPath()
{
    return QDir::homePath() + QStringLiteral("/.config/mavernix/plain.json");
}

QJsonObject loadJsonObject(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
        return QJsonObject();
    }
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    return doc.isObject() ? doc.object() : QJsonObject();
}

bool writeJsonAtomic(const QString& path, const QJsonObject& obj)
{
    const QByteArray bytes = QJsonDocument(obj).toJson(QJsonDocument::Indented);
    return writeBytesAtomic(path, bytes);
}

QJsonObject mergeSetupIntoPlainJson(const QJsonObject& existing, const SetupChoices& choices,
                                    const QString& screenName, int screenWidth)
{
    QJsonObject out = existing;

    // Accent color
    const QString accent = choices.accentName.trimmed().toLower();
    if (validAccentName(accent))
    {
        QJsonObject appearance = out.value(QStringLiteral("appearance")).toObject();
        appearance.insert(QStringLiteral("accent"), accent);
        out.insert(QStringLiteral("appearance"), appearance);
    }

    // Dock options + pinned companion apps
    QJsonObject dock = out.value(QStringLiteral("dock")).toObject();
    dock.insert(QStringLiteral("magnification"), choices.dockMagnification);
    dock.insert(QStringLiteral("show_badges"), choices.dockBadges);

    if (!choices.dockApps.isEmpty())
    {
        QJsonArray groups = dock.value(QStringLiteral("groups")).toArray();
        if (groups.isEmpty())
        {
            groups.append(QJsonArray());
        }

        QSet<QString> present;
        for (const QJsonValue& groupVal : groups)
        {
            const QJsonArray groupArr = groupVal.toArray();
            for (const QJsonValue& entryVal : groupArr)
            {
                if (entryVal.isString())
                {
                    present.insert(entryVal.toString());
                }
            }
        }

        QJsonArray firstGroup = groups.at(0).toArray();
        for (const QString& appId : choices.dockApps)
        {
            const QString trimmed = appId.trimmed();
            if (!trimmed.isEmpty() && !present.contains(trimmed))
            {
                firstGroup.append(trimmed);
                present.insert(trimmed);
            }
        }
        groups[0] = firstGroup;
        dock.insert(QStringLiteral("groups"), groups);
    }
    out.insert(QStringLiteral("dock"), dock);

    // Desktop widgets preset
    const QString preset = choices.widgetPreset.trimmed().toLower();
    if (preset != QLatin1String("keep") && !preset.isEmpty())
    {
        QJsonObject widgets = out.value(QStringLiteral("desktop_widgets")).toObject();
        QJsonArray items;
        const int rightX = qMax(40, screenWidth - 360);
        if (preset == QLatin1String("essentials"))
        {
            items.append(makeWidgetItem(QStringLiteral("clock-setup"), QStringLiteral("clock"),
                                        QStringLiteral("small"), screenName, rightX, 42));
            items.append(makeWidgetItem(QStringLiteral("calendar-setup"), QStringLiteral("calendar"),
                                        QStringLiteral("small"), screenName, rightX + 185, 42));
            items.append(makeWidgetItem(QStringLiteral("weather-setup"), QStringLiteral("weather"),
                                        QStringLiteral("medium"), screenName, rightX, 228));
        }
        else if (preset == QLatin1String("productivity"))
        {
            items.append(makeWidgetItem(QStringLiteral("clock-setup"), QStringLiteral("clock"),
                                        QStringLiteral("small"), screenName, rightX, 42));
            items.append(makeWidgetItem(QStringLiteral("calendar-setup"), QStringLiteral("calendar"),
                                        QStringLiteral("small"), screenName, rightX + 185, 42));
            items.append(makeWidgetItem(QStringLiteral("reminders-setup"), QStringLiteral("reminders"),
                                        QStringLiteral("medium"), screenName, rightX, 228));
            items.append(makeWidgetItem(QStringLiteral("sysmon-setup"), QStringLiteral("system_monitor"),
                                        QStringLiteral("medium"), screenName, rightX, 414));
        }
        widgets.insert(QStringLiteral("items"), items);
        out.insert(QStringLiteral("desktop_widgets"), widgets);
    }

    return out;
}

bool verifySha256(const QByteArray& bytes, const QString& expectedHex)
{
    const QString expected = expectedHex.trimmed().toLower();
    static const QRegularExpression kShaRe(QStringLiteral("^[0-9a-f]{64}$"));
    if (!kShaRe.match(expected).hasMatch())
    {
        return false;
    }
    const QString actual =
        QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex()).toLower();
    return actual == expected;
}

QString parseSha256ForFilename(const QByteArray& sha256SumsContent, const QString& filename)
{
    const QString target = filename.trimmed();
    if (target.isEmpty())
    {
        return QString();
    }
    const QList<QByteArray> lines = sha256SumsContent.split('\n');
    static const QRegularExpression kLineRe(QStringLiteral("^([0-9a-fA-F]{64})\\s+\\*?(.+)$"));
    for (const QByteArray& rawLine : lines)
    {
        const QString line = QString::fromUtf8(rawLine).trimmed();
        const QRegularExpressionMatch match = kLineRe.match(line);
        if (!match.hasMatch())
        {
            continue;
        }
        const QString name = match.captured(2).trimmed();
        if (name == target || QFileInfo(name).fileName() == target)
        {
            return match.captured(1).toLower();
        }
    }
    return QString();
}

bool isSafeTarEntryPath(const QString& entryPath)
{
    const QString path = entryPath.trimmed();
    if (path.isEmpty() || path.startsWith(QLatin1Char('/')) || path.contains(QLatin1Char('\\')))
    {
        return false;
    }
    const QStringList parts = path.split(QLatin1Char('/'));
    for (const QString& part : parts)
    {
        if (part == QLatin1String(".."))
        {
            return false;
        }
    }
    return true;
}

bool isSafeTarListingLine(const QString& verboseLine)
{
    const QString line = verboseLine.trimmed();
    if (line.isEmpty())
    {
        return false;
    }
    const QChar typeChar = line.at(0);
    // Allow only regular files ('-') and directories ('d'). Reject symlinks ('l'),
    // hardlinks ('h'), device nodes ('c'/'b'), FIFOs ('p'), etc.
    if (typeChar != QLatin1Char('-') && typeChar != QLatin1Char('d'))
    {
        return false;
    }
    if (line.contains(QStringLiteral(" -> ")) || line.contains(QStringLiteral(" link to ")))
    {
        return false;
    }
    // GNU tar -tvzf format: <mode> <owner/group> <size> <YYYY-MM-DD> <HH:MM> <path...>
    static const QRegularExpression kTarLineRe(
        QStringLiteral("^[-d][rwxstST-]{9}\\s+\\S+\\s+\\S+\\s+\\S+\\s+\\S+\\s+(.+)$"));
    const QRegularExpressionMatch match = kTarLineRe.match(line);
    if (!match.hasMatch())
    {
        return false;
    }
    return isSafeTarEntryPath(match.captured(1));
}

} // namespace SetupStateUtil
