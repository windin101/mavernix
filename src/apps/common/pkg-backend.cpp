#include "pkg-backend.hpp"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QXmlStreamReader>

#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <unistd.h>

namespace PkgBackend
{

namespace
{

constexpr qint64 kMaxJsonBytes = 8LL * 1024 * 1024;
constexpr qint64 kMaxCapturedOutput = 512 * 1024;
constexpr qint64 kMaxAppStreamXmlBytes = 96LL * 1024 * 1024;

void appendCapped(QByteArray& dst, const QByteArray& chunk, qint64 maxBytes)
{
    if (chunk.isEmpty() || maxBytes <= 0)
    {
        return;
    }
    if (chunk.size() >= maxBytes)
    {
        dst = chunk.right(static_cast<int>(maxBytes));
        return;
    }
    dst.append(chunk);
    if (dst.size() > maxBytes)
    {
        dst.remove(0, static_cast<int>(dst.size() - maxBytes));
    }
}

QString nowIsoStamp()
{
    return QDateTime::currentDateTime().toString(Qt::ISODate);
}

QString formatCommandLine(const QString& program, const QStringList& args)
{
    QStringList parts;
    parts.append(program);
    for (const QString& a : args)
    {
        if (a.contains(QLatin1Char(' ')))
        {
            parts.append(QLatin1Char('"') + a + QLatin1Char('"'));
        }
        else
        {
            parts.append(a);
        }
    }
    return parts.join(QLatin1Char(' '));
}

bool writePrivateJsonAtomic(const QString& path, const QJsonObject& obj)
{
    const QByteArray encoded = QFile::encodeName(path);
    struct stat existingSt{};
    if (::lstat(encoded.constData(), &existingSt) == 0 && S_ISLNK(existingSt.st_mode))
    {
        return false;
    }
    const QFileInfo fi(path);
    const QString parentDir = fi.absolutePath();
    if (!QDir().mkpath(parentDir))
    {
        return false;
    }
    if (parentDir.endsWith(QStringLiteral("/mavernix")))
    {
        const QByteArray dirEnc = QFile::encodeName(parentDir);
        const int dirFd = ::open(dirEnc.constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (dirFd >= 0)
        {
            struct stat dirSt{};
            if (::fstat(dirFd, &dirSt) == 0 && S_ISDIR(dirSt.st_mode) && dirSt.st_uid == ::getuid())
            {
                ::fchmod(dirFd, 0700);
            }
            ::close(dirFd);
        }
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        return false;
    }
    const QByteArray payload = QJsonDocument(obj).toJson(QJsonDocument::Indented);
    if (file.write(payload) != payload.size())
    {
        file.cancelWriting();
        return false;
    }
    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    if (!file.commit())
    {
        return false;
    }
    ::chmod(encoded.constData(), 0600);
    return true;
}

QJsonObject readJsonObject(const QString& path)
{
    const QByteArray encoded = QFile::encodeName(path);
    const int fd = ::open(encoded.constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
    {
        return {};
    }
    struct stat st{};
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0 || st.st_size > kMaxJsonBytes)
    {
        ::close(fd);
        return {};
    }
    QByteArray raw;
    raw.reserve(static_cast<int>(st.st_size));
    char buf[8192];
    for (;;)
    {
        const ssize_t n = ::read(fd, buf, sizeof(buf));
        if (n > 0)
        {
            if (raw.size() + static_cast<qint64>(n) > kMaxJsonBytes)
            {
                ::close(fd);
                return {};
            }
            raw.append(buf, static_cast<int>(n));
            continue;
        }
        if (n == 0)
        {
            break;
        }
        if (errno == EINTR)
        {
            continue;
        }
        ::close(fd);
        return {};
    }
    ::close(fd);
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    return doc.isObject() ? doc.object() : QJsonObject{};
}

bool isValidFlatpakBranch(const QString& branch)
{
    const QString s = branch.trimmed();
    if (s.isEmpty() || s.size() > 128 || s.startsWith(QLatin1Char('-')) || s.startsWith(QLatin1Char('.')) ||
        s.contains(QLatin1String("..")) || s != branch)
    {
        return false;
    }
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9._+-]+$"));
    return re.match(s).hasMatch();
}

bool isHexString(const QString& s)
{
    if (s.isEmpty())
    {
        return false;
    }
    for (const QChar ch : s)
    {
        const ushort u = ch.unicode();
        if (!((u >= '0' && u <= '9') || (u >= 'a' && u <= 'f')))
        {
            return false;
        }
    }
    return true;
}

QString lookupInstalledFlatpakAltId(const QString& flatpakBin, const PkgUpdateItem& item)
{
    if (flatpakBin.isEmpty() || !isValidFlatpakAppId(item.id) || item.remoteCommit.isEmpty())
    {
        return {};
    }
    QStringList args = {QStringLiteral("info"), item.isUserFlatpak ? QStringLiteral("--user") : QStringLiteral("--system"),
                        item.id};
    if (isValidFlatpakBranch(item.branch))
    {
        args.append(item.branch);
    }

    QProcess proc;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    proc.setProcessEnvironment(env);
    proc.start(flatpakBin, args);
    if (!proc.waitForFinished(3000) || proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0)
    {
        return {};
    }
    return parseFlatpakInfoAltId(QString::fromUtf8(proc.readAllStandardOutput()));
}

QString capOutput(const QByteArray& bytes)
{
    if (bytes.size() <= kMaxCapturedOutput)
    {
        return QString::fromUtf8(bytes).trimmed();
    }
    return QStringLiteral("…(truncated)…\n") + QString::fromUtf8(bytes.right(kMaxCapturedOutput)).trimmed();
}

} // namespace

QString sourceToString(PkgSource source)
{
    switch (source)
    {
    case PkgSource::Flatpak:
        return QStringLiteral("flatpak");
    case PkgSource::Aur:
        return QStringLiteral("aur");
    case PkgSource::Firmware:
        return QStringLiteral("firmware");
    case PkgSource::Repo:
    default:
        return QStringLiteral("repo");
    }
}

PkgSource sourceFromString(const QString& raw)
{
    const QString s = raw.trimmed().toLower();
    if (s == QLatin1String("flatpak")) return PkgSource::Flatpak;
    if (s == QLatin1String("aur")) return PkgSource::Aur;
    if (s == QLatin1String("firmware")) return PkgSource::Firmware;
    return PkgSource::Repo;
}

qint64 parseHumanSize(const QString& text)
{
    QString s = text;
    s.replace(QChar(0x00A0), QLatin1Char(' '));
    s.replace(QChar(0x202F), QLatin1Char(' '));
    s = s.trimmed();
    s.remove(QLatin1Char(','));
    static const QRegularExpression re(QStringLiteral("^([0-9]+(?:\\.[0-9]+)?)\\s*([A-Za-z]*)$"),
                                       QRegularExpression::UseUnicodePropertiesOption);
    const QRegularExpressionMatch m = re.match(s);
    if (!m.hasMatch())
    {
        return 0;
    }
    bool ok = false;
    const double val = m.captured(1).toDouble(&ok);
    if (!ok || val < 0.0)
    {
        return 0;
    }
    const QString unit = m.captured(2).toLower();
    double mult = 1.0;
    if (unit.isEmpty() || unit == QLatin1String("b") || unit == QLatin1String("bytes"))
    {
        mult = 1.0;
    }
    else if (unit == QLatin1String("kb") || unit == QLatin1String("k"))
    {
        mult = 1000.0;
    }
    else if (unit == QLatin1String("kib"))
    {
        mult = 1024.0;
    }
    else if (unit == QLatin1String("mb") || unit == QLatin1String("m"))
    {
        mult = 1000.0 * 1000.0;
    }
    else if (unit == QLatin1String("mib"))
    {
        mult = 1024.0 * 1024.0;
    }
    else if (unit == QLatin1String("gb") || unit == QLatin1String("g"))
    {
        mult = 1000.0 * 1000.0 * 1000.0;
    }
    else if (unit == QLatin1String("gib"))
    {
        mult = 1024.0 * 1024.0 * 1024.0;
    }
    return static_cast<qint64>(val * mult + 0.5);
}

QString formatByteSize(qint64 bytes)
{
    if (bytes <= 0)
    {
        return QString();
    }
    const double b = static_cast<double>(bytes);
    if (b < 1000.0)
    {
        return QStringLiteral("%1 B").arg(bytes);
    }
    if (b < 1000.0 * 1000.0)
    {
        return QStringLiteral("%1 kB").arg(QString::number(b / 1000.0, 'f', b < 10000.0 ? 1 : 0));
    }
    if (b < 1000.0 * 1000.0 * 1000.0)
    {
        return QStringLiteral("%1 MB").arg(QString::number(b / (1000.0 * 1000.0), 'f', b < 10000000.0 ? 1 : 0));
    }
    return QStringLiteral("%1 GB").arg(QString::number(b / (1000.0 * 1000.0 * 1000.0), 'f', 2));
}

bool isKernelPackageName(const QString& pkgName)
{
    const QString name = pkgName.trimmed().toLower();
    if (name.contains(QLatin1String("-headers")) ||
        name.contains(QLatin1String("-docs")) ||
        name.contains(QLatin1String("-firmware")) ||
        name.contains(QLatin1String("-api-headers")) ||
        name.contains(QLatin1String("-tools")))
    {
        return false;
    }
    if (name == QLatin1String("linux") ||
        name == QLatin1String("linux-lts") ||
        name == QLatin1String("linux-zen") ||
        name == QLatin1String("linux-hardened") ||
        name == QLatin1String("linux-cachyos") ||
        name == QLatin1String("linux-rt") ||
        name == QLatin1String("linux-rt-lts"))
    {
        return true;
    }
    static const QRegularExpression manjaroKernelRe(QStringLiteral("^linux[0-9]{2,3}(?:-rt)?$"));
    return manjaroKernelRe.match(name).hasMatch();
}

bool isValidPkgName(const QString& name)
{
    const QString s = name.trimmed();
    if (s.isEmpty() || s.size() > 128 || s.startsWith(QLatin1Char('-')) || s.startsWith(QLatin1Char('.')) ||
        s.contains(QLatin1String("..")) || s != name)
    {
        return false;
    }
    static const QRegularExpression re(QStringLiteral("^[a-zA-Z0-9@_][a-zA-Z0-9@._+-]*$"));
    return re.match(s).hasMatch();
}

bool isValidFlatpakAppId(const QString& appId)
{
    const QString s = appId.trimmed();
    if (s.isEmpty() || s.size() > 255 || s != appId)
    {
        return false;
    }
    static const QRegularExpression re(
        QStringLiteral("^[A-Za-z_][A-Za-z0-9_-]*(\\.[A-Za-z_][A-Za-z0-9_-]*){2,}$"));
    return re.match(s).hasMatch();
}

QString findTrustedSystemBinary(const QString& name)
{
    if (name.isEmpty() || name.contains(QLatin1Char('/')) || name.contains(QLatin1String("..")))
    {
        return {};
    }
    static const QStringList kTrustedDirs = {
        QStringLiteral("/usr/bin"),
        QStringLiteral("/usr/sbin"),
        QStringLiteral("/bin"),
        QStringLiteral("/sbin"),
    };
    for (const QString& dir : kTrustedDirs)
    {
        const QString candidate = dir + QLatin1Char('/') + name;
        const QFileInfo fi(candidate);
        if (fi.exists() && fi.isExecutable() && !fi.isDir())
        {
            return candidate;
        }
    }
    return {};
}

QVector<UpdateStepSpec> planAllUpdateSteps(const UpdateCheckResult& current, bool includeAur,
                                           const QString& pamacBin, const QString& pkexecBin,
                                           const QString& pacmanBin, const QString& flatpakBin,
                                           const QString& fwupdBin, QVector<PkgErrorInfo>* planningErrors)
{
    QVector<UpdateStepSpec> queue;
    bool needRepo = false;
    QStringList aurPkgs;
    QSet<QString> seenAur;
    bool needFpSys = false;
    bool needFpUser = false;
    bool needFw = false;

    for (const PkgUpdateItem& item : current.items)
    {
        if (item.source == PkgSource::Repo)
        {
            needRepo = true;
        }
        else if (item.source == PkgSource::Aur && includeAur)
        {
            if (isValidPkgName(item.id))
            {
                if (!seenAur.contains(item.id))
                {
                    seenAur.insert(item.id);
                    aurPkgs.append(item.id);
                }
            }
            else if (planningErrors)
            {
                PkgErrorInfo err;
                err.failed = true;
                err.title = QStringLiteral("Skipped invalid AUR package name: %1").arg(item.id);
                err.exitCode = -1;
                err.timestamp = nowIsoStamp();
                planningErrors->push_back(err);
            }
        }
        else if (item.source == PkgSource::Flatpak)
        {
            if (item.isUserFlatpak) needFpUser = true;
            else needFpSys = true;
        }
        else if (item.source == PkgSource::Firmware)
        {
            needFw = true;
        }
    }

    if (needRepo)
    {
        if (!pamacBin.isEmpty())
        {
            queue.push_back({QStringLiteral("Upgrading system packages"), pamacBin,
                             {QStringLiteral("upgrade"), QStringLiteral("--no-confirm"), QStringLiteral("--no-aur")},
                             true, false, false, false, false});
        }
        else if (!pkexecBin.isEmpty() && !pacmanBin.isEmpty())
        {
            queue.push_back({QStringLiteral("Upgrading system packages"), pkexecBin,
                             {pacmanBin, QStringLiteral("-Syu"), QStringLiteral("--noconfirm")},
                             true, false, false, false, false});
        }
        else if (planningErrors)
        {
            PkgErrorInfo err;
            err.failed = true;
            err.title = QStringLiteral("No supported upgrade tool found (expected pamac or pkexec + pacman).");
            err.exitCode = -1;
            err.timestamp = nowIsoStamp();
            planningErrors->push_back(err);
        }
    }

    if (!aurPkgs.isEmpty())
    {
        if (!pamacBin.isEmpty())
        {
            QStringList args = {QStringLiteral("build"), QStringLiteral("--no-confirm")};
            args.append(aurPkgs);
            queue.push_back({QStringLiteral("Building AUR packages (%1)").arg(aurPkgs.size()), pamacBin, args,
                             false, true, false, false, false});
        }
        else if (planningErrors)
        {
            PkgErrorInfo err;
            err.failed = true;
            err.title = QStringLiteral("AUR updates require pamac, which was not found.");
            err.exitCode = -1;
            err.timestamp = nowIsoStamp();
            planningErrors->push_back(err);
        }
    }

    if (needFpSys && !flatpakBin.isEmpty())
    {
        queue.push_back({QStringLiteral("Updating Flatpak apps (system)"), flatpakBin,
                         {QStringLiteral("update"), QStringLiteral("-y"), QStringLiteral("--noninteractive"),
                          QStringLiteral("--system")},
                         false, false, true, false, false});
    }
    if (needFpUser && !flatpakBin.isEmpty())
    {
        queue.push_back({QStringLiteral("Updating Flatpak apps (user)"), flatpakBin,
                         {QStringLiteral("update"), QStringLiteral("-y"), QStringLiteral("--noninteractive"),
                          QStringLiteral("--user")},
                         false, false, false, true, false});
    }

    if (needFw && !fwupdBin.isEmpty())
    {
        queue.push_back({QStringLiteral("Updating device firmware"), fwupdBin,
                         {QStringLiteral("update"), QStringLiteral("-y")},
                         false, false, false, false, true});
    }

    return queue;
}

QVector<PkgUpdateItem> parsePamacCheckUpdates(const QString& text)
{
    QVector<PkgUpdateItem> out;
    const QStringList lines = text.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    static const QRegularExpression arrowRe(
        QStringLiteral("^(\\S+)\\s+(\\S+)\\s+->\\s+(\\S+)(?:\\s+\\[([^\\]]+)\\])?(?:\\s+(.+))?$"));

    for (const QString& rawLine : lines)
    {
        const QString line = rawLine.trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1String("Your system is up to date"), Qt::CaseInsensitive) ||
            line.contains(QLatin1String("available update"), Qt::CaseInsensitive) ||
            line.startsWith(QLatin1String("Out of Date:"), Qt::CaseInsensitive))
        {
            continue;
        }

        // pamac checkupdates --details prints: source\tname\tinstalled\tversion\tsize
        const QStringList cols = line.split(QLatin1Char('\t'));
        if (cols.size() >= 4)
        {
            const QString origin = cols[0].trimmed();
            const QString name = cols[1].trimmed();
            const QString oldVer = cols[2].trimmed();
            const QString newVer = cols[3].trimmed();
            const QString sizeStr = cols.size() >= 5 ? cols[4].trimmed() : QString();
            if (name.isEmpty())
            {
                continue;
            }
            PkgUpdateItem item;
            item.id = name;
            item.displayName = name;
            item.currentVersion = oldVer;
            item.newVersion = newVer;
            item.downloadBytes = parseHumanSize(sizeStr);
            item.origin = origin;
            item.source = (origin.compare(QLatin1String("AUR"), Qt::CaseInsensitive) == 0)
                              ? PkgSource::Aur
                              : PkgSource::Repo;
            item.isKernel = (item.source == PkgSource::Repo) && isKernelPackageName(name);
            out.push_back(item);
            continue;
        }

        // Fallback for non-tab output: "pkg old -> new [repo]"
        const QRegularExpressionMatch m = arrowRe.match(line);
        if (m.hasMatch())
        {
            PkgUpdateItem item;
            item.id = m.captured(1);
            item.displayName = item.id;
            item.currentVersion = m.captured(2);
            item.newVersion = m.captured(3);
            item.origin = m.captured(4).trimmed();
            item.source = (item.origin.compare(QLatin1String("AUR"), Qt::CaseInsensitive) == 0)
                              ? PkgSource::Aur
                              : PkgSource::Repo;
            item.isKernel = (item.source == PkgSource::Repo) && isKernelPackageName(item.id);
            out.push_back(item);
        }
    }
    return out;
}

QVector<PkgUpdateItem> parseCheckUpdatesOutput(const QString& text)
{
    QVector<PkgUpdateItem> out;
    static const QRegularExpression re(QStringLiteral("^(\\S+)\\s+(\\S+)\\s+->\\s+(\\S+)"));
    for (const QString& rawLine : text.split(QLatin1Char('\n'), Qt::SkipEmptyParts))
    {
        const QRegularExpressionMatch m = re.match(rawLine.trimmed());
        if (!m.hasMatch())
        {
            continue;
        }
        PkgUpdateItem item;
        item.id = m.captured(1);
        item.displayName = item.id;
        item.currentVersion = m.captured(2);
        item.newVersion = m.captured(3);
        item.source = PkgSource::Repo;
        item.isKernel = isKernelPackageName(item.id);
        out.push_back(item);
    }
    return out;
}

QVector<PkgUpdateItem> parseFlatpakUpdates(const QString& text, bool isUser)
{
    QVector<PkgUpdateItem> out;
    for (const QString& rawLine : text.split(QLatin1Char('\n'), Qt::SkipEmptyParts))
    {
        const QString line = rawLine.trimmed();
        if (line.isEmpty())
        {
            continue;
        }
        // Expected columns: application\tname\tversion\tbranch\torigin\tdownload-size[\tcommit]
        const QStringList cols = line.split(QLatin1Char('\t'));
        if (cols.isEmpty())
        {
            continue;
        }
        const QString appId = cols[0].trimmed();
        if (appId.isEmpty() || appId.compare(QLatin1String("Application ID"), Qt::CaseInsensitive) == 0)
        {
            continue;
        }
        PkgUpdateItem item;
        item.id = appId;
        item.displayName = cols.size() >= 2 && !cols[1].trimmed().isEmpty() ? cols[1].trimmed() : appId;
        item.newVersion = cols.size() >= 3 ? cols[2].trimmed() : QString();
        const QString branch = cols.size() >= 4 ? cols[3].trimmed() : QString();
        item.branch = branch;
        item.origin = cols.size() >= 5 ? cols[4].trimmed() : QStringLiteral("flathub");
        if (cols.size() >= 6)
        {
            item.downloadBytes = parseHumanSize(cols[5].trimmed());
        }
        if (cols.size() >= 7)
        {
            item.remoteCommit = cols[6].trimmed().toLower();
        }
        item.currentVersion = branch.isEmpty() ? QString() : QStringLiteral("branch %1").arg(branch);
        item.source = PkgSource::Flatpak;
        item.isUserFlatpak = isUser;
        item.iconName = appId;
        out.push_back(item);
    }
    return out;
}

QString parseFlatpakInfoAltId(const QString& infoText)
{
    for (const QString& rawLine : infoText.split(QLatin1Char('\n'), Qt::SkipEmptyParts))
    {
        const QString line = rawLine.trimmed();
        if (!line.startsWith(QLatin1String("Alt-id:"), Qt::CaseInsensitive))
        {
            continue;
        }
        const QString val = line.mid(7).trimmed().toLower();
        if (val.size() >= 12 && isHexString(val))
        {
            return val;
        }
    }
    return {};
}

bool isFlatpakOciAlreadyInstalled(const QString& remoteCommit, const QString& installedAltId)
{
    const QString rc = remoteCommit.trimmed().toLower();
    const QString alt = installedAltId.trimmed().toLower();
    if (rc.size() < 12 || alt.size() < 12 || !isHexString(rc) || !isHexString(alt))
    {
        return false;
    }
    return alt.startsWith(rc) || rc.startsWith(alt);
}

QVector<PkgUpdateItem> filterAlreadyInstalledFlatpakOciUpdates(
    const QVector<PkgUpdateItem>& items,
    const std::function<QString(const PkgUpdateItem&)>& lookupInstalledAltId)
{
    if (!lookupInstalledAltId)
    {
        return items;
    }
    QVector<PkgUpdateItem> out;
    out.reserve(items.size());
    for (const PkgUpdateItem& item : items)
    {
        if (item.source == PkgSource::Flatpak && !item.remoteCommit.isEmpty())
        {
            const QString altId = lookupInstalledAltId(item);
            if (isFlatpakOciAlreadyInstalled(item.remoteCommit, altId))
            {
                continue;
            }
        }
        out.push_back(item);
    }
    return out;
}

QVector<PkgUpdateItem> parseFwupdUpdatesJson(const QByteArray& json)
{
    QVector<PkgUpdateItem> out;
    const QJsonDocument doc = QJsonDocument::fromJson(json);
    if (!doc.isObject())
    {
        return out;
    }
    const QJsonArray devices = doc.object().value(QStringLiteral("Devices")).toArray();
    for (const QJsonValue& devVal : devices)
    {
        const QJsonObject dev = devVal.toObject();
        const QString devName = dev.value(QStringLiteral("Name")).toString();
        const QString devVer = dev.value(QStringLiteral("Version")).toString();
        const QJsonArray releases = dev.value(QStringLiteral("Releases")).toArray();
        if (releases.isEmpty())
        {
            continue;
        }
        const QJsonObject rel = releases.first().toObject();
        PkgUpdateItem item;
        item.id = dev.value(QStringLiteral("DeviceId")).toString(devName);
        item.displayName = devName.isEmpty() ? QStringLiteral("Device Firmware") : devName;
        item.summary = rel.value(QStringLiteral("Summary")).toString();
        item.currentVersion = devVer;
        item.newVersion = rel.value(QStringLiteral("Version")).toString();
        item.downloadBytes = rel.value(QStringLiteral("Size")).toInteger(0);
        item.origin = QStringLiteral("LVFS");
        item.source = PkgSource::Firmware;
        out.push_back(item);
    }
    return out;
}

QHash<QString, AppStreamEntry> loadAppStreamByPkgName()
{
    static bool loaded = false;
    static QHash<QString, AppStreamEntry> cached;
    if (loaded)
    {
        return cached;
    }
    loaded = true;

    const QDir catalogDir(QStringLiteral("/usr/share/swcatalog/xml"));
    if (!catalogDir.exists())
    {
        return cached;
    }
    const QString gzip = findTrustedSystemBinary(QStringLiteral("gzip"));
    if (gzip.isEmpty())
    {
        return cached;
    }

    const QFileInfoList gzFiles =
        catalogDir.entryInfoList({QStringLiteral("*.xml.gz")}, QDir::Files | QDir::Readable);
    for (const QFileInfo& fi : gzFiles)
    {
        QProcess proc;
        proc.start(gzip, {QStringLiteral("-dc"), fi.absoluteFilePath()});
        if (!proc.waitForStarted(5000))
        {
            continue;
        }
        QByteArray xmlBytes;
        bool failed = false;
        const qint64 deadline = QDateTime::currentMSecsSinceEpoch() + 15000;
        while (proc.state() != QProcess::NotRunning)
        {
            if (QDateTime::currentMSecsSinceEpoch() >= deadline)
            {
                failed = true;
                proc.kill();
                proc.waitForFinished(1500);
                break;
            }
            proc.waitForReadyRead(200);
            const QByteArray chunk = proc.readAllStandardOutput();
            if (!chunk.isEmpty())
            {
                if (xmlBytes.size() + chunk.size() > kMaxAppStreamXmlBytes)
                {
                    failed = true;
                    proc.kill();
                    proc.waitForFinished(1500);
                    break;
                }
                xmlBytes.append(chunk);
            }
        }
        if (!failed)
        {
            const QByteArray tail = proc.readAllStandardOutput();
            if (xmlBytes.size() + tail.size() > kMaxAppStreamXmlBytes)
            {
                failed = true;
            }
            else
            {
                xmlBytes.append(tail);
            }
        }
        if (failed || proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0)
        {
            continue;
        }
        QXmlStreamReader xml(xmlBytes);
        bool inComponent = false;
        bool isDesktop = false;
        AppStreamEntry cur;
        int depth = 0;

        while (!xml.atEnd())
        {
            xml.readNext();
            if (xml.isStartElement())
            {
                const QStringView tag = xml.name();
                if (!inComponent && tag == QLatin1String("component"))
                {
                    inComponent = true;
                    depth = 1;
                    cur = {};
                    const QString typeAttr = xml.attributes().value(QStringLiteral("type")).toString();
                    isDesktop = (typeAttr == QLatin1String("desktop-application") ||
                                 typeAttr == QLatin1String("desktop"));
                }
                else if (inComponent)
                {
                    depth++;
                    if (isDesktop && depth == 2)
                    {
                        if (tag == QLatin1String("id"))
                        {
                            cur.id = xml.readElementText().trimmed();
                            depth--;
                        }
                        else if (tag == QLatin1String("pkgname"))
                        {
                            if (cur.pkgName.isEmpty())
                            {
                                cur.pkgName = xml.readElementText().trimmed();
                            }
                            else
                            {
                                xml.skipCurrentElement();
                            }
                            depth--;
                        }
                        else if (tag == QLatin1String("name"))
                        {
                            if (!xml.attributes().hasAttribute(QStringLiteral("xml:lang")) && cur.name.isEmpty())
                            {
                                cur.name = xml.readElementText().trimmed();
                            }
                            else
                            {
                                xml.skipCurrentElement();
                            }
                            depth--;
                        }
                        else if (tag == QLatin1String("summary"))
                        {
                            if (!xml.attributes().hasAttribute(QStringLiteral("xml:lang")) && cur.summary.isEmpty())
                            {
                                cur.summary = xml.readElementText().trimmed();
                            }
                            else
                            {
                                xml.skipCurrentElement();
                            }
                            depth--;
                        }
                        else if (tag == QLatin1String("icon"))
                        {
                            const QString iconType = xml.attributes().value(QStringLiteral("type")).toString();
                            const QString iconVal = xml.readElementText().trimmed();
                            if ((iconType == QLatin1String("stock") || iconType == QLatin1String("cached")) &&
                                cur.iconName.isEmpty() && !iconVal.isEmpty())
                            {
                                cur.iconName = iconVal;
                            }
                            depth--;
                        }
                    }
                    else if (isDesktop && depth == 3 && tag == QLatin1String("category"))
                    {
                        const QString cat = xml.readElementText().trimmed();
                        if (!cat.isEmpty() && !cur.categories.contains(cat))
                        {
                            cur.categories.append(cat);
                        }
                        depth--;
                    }
                }
            }
            else if (xml.isEndElement() && inComponent)
            {
                depth--;
                if (depth == 0)
                {
                    if (isDesktop && !cur.pkgName.isEmpty() && !cur.name.isEmpty())
                    {
                        cached.insert(cur.pkgName, cur);
                    }
                    inComponent = false;
                }
            }
        }
    }
    return cached;
}

QString formatDiagnosticReport(const PkgErrorInfo& err, const QString& osInfo)
{
    QStringList lines;
    lines.append(QStringLiteral("=== Mavernix Software Update Error Report ==="));
    if (!err.timestamp.isEmpty())
    {
        lines.append(QStringLiteral("Timestamp: %1").arg(err.timestamp));
    }
    if (!osInfo.isEmpty())
    {
        lines.append(QStringLiteral("System: %1").arg(osInfo));
    }
    if (!err.title.isEmpty())
    {
        lines.append(QStringLiteral("Summary: %1").arg(err.title));
    }
    if (!err.command.isEmpty())
    {
        lines.append(QStringLiteral("Command: %1").arg(err.command));
    }
    lines.append(QStringLiteral("Exit code: %1").arg(err.exitCode));
    if (!err.stderrText.isEmpty())
    {
        lines.append(QStringLiteral("\n--- stderr ---"));
        lines.append(err.stderrText);
    }
    if (!err.stdoutText.isEmpty())
    {
        lines.append(QStringLiteral("\n--- stdout ---"));
        lines.append(err.stdoutText);
    }
    return lines.join(QLatin1Char('\n'));
}

QString formatMultiDiagnosticReport(const QVector<PkgErrorInfo>& errors, const QString& osInfo)
{
    QStringList blocks;
    for (const PkgErrorInfo& err : errors)
    {
        blocks.append(formatDiagnosticReport(err, osInfo));
    }
    return blocks.join(QStringLiteral("\n\n"));
}

QString defaultCachePath()
{
    const QString cache = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    const QString base = cache.isEmpty() ? (QDir::homePath() + QStringLiteral("/.cache")) : QFileInfo(cache).absolutePath();
    if (base.endsWith(QStringLiteral("/mavernix")))
    {
        return base + QStringLiteral("/updates-status.json");
    }
    return QDir(QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation).isEmpty()
                    ? QDir::homePath() + QStringLiteral("/.cache")
                    : QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation))
        .filePath(QStringLiteral("mavernix/updates-status.json"));
}

QString defaultPrefsPath()
{
    const QString cfg = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
    return QDir(cfg.isEmpty() ? QDir::homePath() + QStringLiteral("/.config") : cfg)
        .filePath(QStringLiteral("mavernix/updates.json"));
}

UpdateCheckResult loadCachedUpdateStatus(const QString& pathOverride)
{
    UpdateCheckResult res;
    const QJsonObject obj = readJsonObject(pathOverride.isEmpty() ? defaultCachePath() : pathOverride);
    if (obj.isEmpty())
    {
        return res;
    }
    res.checkedEpoch = obj.value(QStringLiteral("checked_epoch")).toInteger(0);
    res.rebootRequired = obj.value(QStringLiteral("reboot_required")).toBool(false);
    res.backendName = obj.value(QStringLiteral("backend_name")).toString();

    for (const QJsonValue& v : obj.value(QStringLiteral("items")).toArray())
    {
        const QJsonObject it = v.toObject();
        PkgUpdateItem item;
        item.id = it.value(QStringLiteral("id")).toString();
        item.displayName = it.value(QStringLiteral("display_name")).toString(item.id);
        item.summary = it.value(QStringLiteral("summary")).toString();
        item.iconName = it.value(QStringLiteral("icon_name")).toString();
        item.currentVersion = it.value(QStringLiteral("current_version")).toString();
        item.newVersion = it.value(QStringLiteral("new_version")).toString();
        item.downloadBytes = it.value(QStringLiteral("download_bytes")).toInteger(0);
        item.source = sourceFromString(it.value(QStringLiteral("source")).toString());
        item.origin = it.value(QStringLiteral("origin")).toString();
        item.isKernel = it.value(QStringLiteral("is_kernel")).toBool(false);
        item.isUserFlatpak = it.value(QStringLiteral("is_user_flatpak")).toBool(false);
        if (!item.id.isEmpty())
        {
            res.items.push_back(item);
        }
    }

    for (const QJsonValue& v : obj.value(QStringLiteral("errors")).toArray())
    {
        const QJsonObject e = v.toObject();
        PkgErrorInfo err;
        err.failed = e.value(QStringLiteral("failed")).toBool(true);
        err.title = e.value(QStringLiteral("title")).toString();
        err.command = e.value(QStringLiteral("command")).toString();
        err.exitCode = e.value(QStringLiteral("exit_code")).toInt(0);
        err.stdoutText = e.value(QStringLiteral("stdout")).toString();
        err.stderrText = e.value(QStringLiteral("stderr")).toString();
        err.timestamp = e.value(QStringLiteral("timestamp")).toString();
        res.errors.push_back(err);
    }
    return res;
}

bool saveCachedUpdateStatus(const UpdateCheckResult& result, const QString& pathOverride)
{
    QJsonObject obj;
    obj.insert(QStringLiteral("checked_epoch"), result.checkedEpoch);
    obj.insert(QStringLiteral("reboot_required"), result.rebootRequired);
    obj.insert(QStringLiteral("backend_name"), result.backendName);

    QJsonArray itemsArr;
    for (const PkgUpdateItem& item : result.items)
    {
        QJsonObject it;
        it.insert(QStringLiteral("id"), item.id);
        it.insert(QStringLiteral("display_name"), item.displayName);
        it.insert(QStringLiteral("summary"), item.summary);
        it.insert(QStringLiteral("icon_name"), item.iconName);
        it.insert(QStringLiteral("current_version"), item.currentVersion);
        it.insert(QStringLiteral("new_version"), item.newVersion);
        it.insert(QStringLiteral("download_bytes"), item.downloadBytes);
        it.insert(QStringLiteral("source"), sourceToString(item.source));
        it.insert(QStringLiteral("origin"), item.origin);
        it.insert(QStringLiteral("is_kernel"), item.isKernel);
        it.insert(QStringLiteral("is_user_flatpak"), item.isUserFlatpak);
        itemsArr.append(it);
    }
    obj.insert(QStringLiteral("items"), itemsArr);

    QJsonArray errArr;
    for (const PkgErrorInfo& err : result.errors)
    {
        QJsonObject e;
        e.insert(QStringLiteral("failed"), err.failed);
        e.insert(QStringLiteral("title"), err.title);
        e.insert(QStringLiteral("command"), err.command);
        e.insert(QStringLiteral("exit_code"), err.exitCode);
        e.insert(QStringLiteral("stdout"), err.stdoutText);
        e.insert(QStringLiteral("stderr"), err.stderrText);
        e.insert(QStringLiteral("timestamp"), err.timestamp);
        errArr.append(e);
    }
    obj.insert(QStringLiteral("errors"), errArr);

    return writePrivateJsonAtomic(pathOverride.isEmpty() ? defaultCachePath() : pathOverride, obj);
}

UpdatePrefs loadUpdatePrefs(const QString& pathOverride)
{
    UpdatePrefs prefs;
    const QJsonObject obj = readJsonObject(pathOverride.isEmpty() ? defaultPrefsPath() : pathOverride);
    if (obj.isEmpty())
    {
        return prefs;
    }
    prefs.autoCheck = obj.value(QStringLiteral("auto_check")).toBool(prefs.autoCheck);
    prefs.checkIntervalHours = qBound(1, obj.value(QStringLiteral("check_interval_hours")).toInt(prefs.checkIntervalHours), 168);
    prefs.includeFlatpak = obj.value(QStringLiteral("include_flatpak")).toBool(prefs.includeFlatpak);
    prefs.includeAur = obj.value(QStringLiteral("include_aur")).toBool(prefs.includeAur);
    prefs.includeFirmware = obj.value(QStringLiteral("include_firmware")).toBool(prefs.includeFirmware);
    return prefs;
}

bool saveUpdatePrefs(const UpdatePrefs& prefs, const QString& pathOverride)
{
    QJsonObject obj;
    obj.insert(QStringLiteral("auto_check"), prefs.autoCheck);
    obj.insert(QStringLiteral("check_interval_hours"), qBound(1, prefs.checkIntervalHours, 168));
    obj.insert(QStringLiteral("include_flatpak"), prefs.includeFlatpak);
    obj.insert(QStringLiteral("include_aur"), prefs.includeAur);
    obj.insert(QStringLiteral("include_firmware"), prefs.includeFirmware);
    return writePrivateJsonAtomic(pathOverride.isEmpty() ? defaultPrefsPath() : pathOverride, obj);
}

bool detectRunningKernelMismatch()
{
    struct utsname uts{};
    if (::uname(&uts) != 0)
    {
        return false;
    }
    const QString release = QString::fromLocal8Bit(uts.release).trimmed();
    if (release.isEmpty())
    {
        return false;
    }
    const QString modulesDir = QStringLiteral("/usr/lib/modules/%1").arg(release);
    return !QFileInfo::exists(modulesDir);
}

QString detectAvailableBackendName()
{
    if (!findTrustedSystemBinary(QStringLiteral("pamac")).isEmpty())
    {
        return QStringLiteral("pamac");
    }
    if (!findTrustedSystemBinary(QStringLiteral("checkupdates")).isEmpty())
    {
        return QStringLiteral("pacman (checkupdates)");
    }
    if (!findTrustedSystemBinary(QStringLiteral("pacman")).isEmpty())
    {
        return QStringLiteral("pacman");
    }
    return QStringLiteral("none");
}

// ============================================================================
// PkgUpdateManager
// ============================================================================

PkgUpdateManager::PkgUpdateManager(QObject* parent) : QObject(parent)
{
}

PkgUpdateManager::~PkgUpdateManager()
{
    if (m_activeProc)
    {
        m_cancelled = true;
        m_activeProc->kill();
        m_activeProc->waitForFinished(1500);
    }
}

void PkgUpdateManager::checkForUpdates(const UpdatePrefs& prefs)
{
    if (isBusy())
    {
        return;
    }
    m_cancelled = false;
    m_checking = true;
    m_checkQueue.clear();
    m_checkAccum = {};
    m_checkAccum.checkedEpoch = QDateTime::currentSecsSinceEpoch();
    m_checkAccum.backendName = detectAvailableBackendName();

    const QString pamacBin = findTrustedSystemBinary(QStringLiteral("pamac"));
    const QString checkupdatesBin = findTrustedSystemBinary(QStringLiteral("checkupdates"));
    const QString pacmanBin = findTrustedSystemBinary(QStringLiteral("pacman"));

    if (!pamacBin.isEmpty())
    {
        QStringList args = {QStringLiteral("checkupdates"), QStringLiteral("--details")};
        args.append(prefs.includeAur ? QStringLiteral("--aur") : QStringLiteral("--no-aur"));
        m_checkQueue.push_back({QStringLiteral("System packages (pamac)"), pamacBin, args, true, false, false, false, false});
    }
    else if (!checkupdatesBin.isEmpty())
    {
        m_checkQueue.push_back({QStringLiteral("System packages (checkupdates)"), checkupdatesBin, {}, true, false, false, false, false});
    }
    else if (!pacmanBin.isEmpty())
    {
        m_checkQueue.push_back({QStringLiteral("System packages (pacman)"), pacmanBin, {QStringLiteral("-Qu")}, true, false, false, false, false});
    }
    else
    {
        PkgErrorInfo err;
        err.failed = true;
        err.title = QStringLiteral("No supported package manager found (expected pamac, checkupdates, or pacman).");
        err.exitCode = -1;
        err.timestamp = nowIsoStamp();
        m_checkAccum.errors.push_back(err);
    }

    const QString flatpakBin = findTrustedSystemBinary(QStringLiteral("flatpak"));
    if (prefs.includeFlatpak && !flatpakBin.isEmpty())
    {
        const QStringList fpCols = {
            QStringLiteral("remote-ls"),
            QStringLiteral("--updates"),
            QStringLiteral("--columns=application,name,version,branch,origin,download-size,commit"),
        };
        QStringList sysArgs = fpCols;
        sysArgs.insert(2, QStringLiteral("--system"));
        m_checkQueue.push_back({QStringLiteral("Flatpak apps (system)"), flatpakBin, sysArgs, false, false, true, false, false});

        QStringList userArgs = fpCols;
        userArgs.insert(2, QStringLiteral("--user"));
        m_checkQueue.push_back({QStringLiteral("Flatpak apps (user)"), flatpakBin, userArgs, false, false, false, true, false});
    }

    const QString fwupdBin = findTrustedSystemBinary(QStringLiteral("fwupdmgr"));
    if (prefs.includeFirmware && !fwupdBin.isEmpty())
    {
        m_checkQueue.push_back({QStringLiteral("Device firmware (fwupdmgr)"), fwupdBin,
                                {QStringLiteral("get-updates"), QStringLiteral("--json")}, false, false, false, false, true});
    }

    emit checkStarted();
    runNextCheckStep();
}

void PkgUpdateManager::runNextCheckStep()
{
    if (m_cancelled)
    {
        m_checking = false;
        m_activeProc = nullptr;
        return;
    }
    if (m_checkQueue.isEmpty())
    {
        // Enrich repo packages with local AppStream names/summaries/icons.
        const auto asMap = loadAppStreamByPkgName();
        for (PkgUpdateItem& item : m_checkAccum.items)
        {
            if (item.source == PkgSource::Repo)
            {
                auto it = asMap.constFind(item.id);
                if (it != asMap.constEnd())
                {
                    item.displayName = it->name;
                    item.summary = it->summary;
                    item.iconName = it->iconName;
                }
            }
        }
        m_checkAccum.checkedEpoch = QDateTime::currentSecsSinceEpoch();
        m_checkAccum.rebootRequired = detectRunningKernelMismatch();
        saveCachedUpdateStatus(m_checkAccum);
        m_checking = false;
        m_activeProc = nullptr;
        emit checkFinished(m_checkAccum);
        return;
    }

    const Step step = m_checkQueue.takeFirst();
    auto* proc = new QProcess(this);
    m_activeProc = proc;
    const QString cmdLine = formatCommandLine(step.program, step.args);

    connect(proc, &QProcess::errorOccurred, this, [this, proc, step, cmdLine](QProcess::ProcessError pe) {
        if (pe == QProcess::FailedToStart)
        {
            PkgErrorInfo err;
            err.failed = true;
            err.title = QStringLiteral("Failed to launch %1").arg(step.label);
            err.command = cmdLine;
            err.exitCode = -1;
            err.stderrText = proc->errorString();
            err.timestamp = nowIsoStamp();
            m_checkAccum.errors.push_back(err);
            proc->deleteLater();
            m_activeProc = nullptr;
            runNextCheckStep();
        }
    });

    connect(proc, &QProcess::finished, this, [this, proc, step, cmdLine](int exitCode, QProcess::ExitStatus status) {
        const QByteArray outBytes = proc->readAllStandardOutput();
        const QByteArray errBytes = proc->readAllStandardError();
        const QString outStr = QString::fromUtf8(outBytes);
        const QString errStr = QString::fromUtf8(errBytes).trimmed();
        proc->deleteLater();
        m_activeProc = nullptr;

        if (m_cancelled)
        {
            return;
        }

        if (step.isSystemRepo)
        {
            const bool isPamac = step.program.endsWith(QLatin1String("pamac"));
            const bool isCheckUpdates = step.program.endsWith(QLatin1String("checkupdates"));
            if (isPamac)
            {
                if (status == QProcess::NormalExit && (exitCode == 0 || exitCode == 100))
                {
                    m_checkAccum.items += parsePamacCheckUpdates(outStr);
                }
                else
                {
                    PkgErrorInfo err;
                    err.failed = true;
                    err.title = QStringLiteral("System update check failed (%1)").arg(step.label);
                    err.command = cmdLine;
                    err.exitCode = exitCode;
                    err.stdoutText = capOutput(outBytes);
                    err.stderrText = capOutput(errBytes);
                    err.timestamp = nowIsoStamp();
                    m_checkAccum.errors.push_back(err);
                }
            }
            else if (isCheckUpdates)
            {
                if (status == QProcess::NormalExit && exitCode == 0)
                {
                    m_checkAccum.items += parseCheckUpdatesOutput(outStr);
                }
                else if (!(status == QProcess::NormalExit && exitCode == 2)) // 2 means no updates available in pacman-contrib checkupdates
                {
                    PkgErrorInfo err;
                    err.failed = true;
                    err.title = QStringLiteral("System update check failed (%1)").arg(step.label);
                    err.command = cmdLine;
                    err.exitCode = exitCode;
                    err.stdoutText = capOutput(outBytes);
                    err.stderrText = capOutput(errBytes);
                    err.timestamp = nowIsoStamp();
                    m_checkAccum.errors.push_back(err);
                }
            }
            else // pacman -Qu
            {
                if (status == QProcess::NormalExit && exitCode == 0)
                {
                    m_checkAccum.items += parseCheckUpdatesOutput(outStr);
                }
                else if (!(status == QProcess::NormalExit && exitCode == 1 && errStr.isEmpty()))
                {
                    PkgErrorInfo err;
                    err.failed = true;
                    err.title = QStringLiteral("System update check failed (%1)").arg(step.label);
                    err.command = cmdLine;
                    err.exitCode = exitCode;
                    err.stdoutText = capOutput(outBytes);
                    err.stderrText = capOutput(errBytes);
                    err.timestamp = nowIsoStamp();
                    m_checkAccum.errors.push_back(err);
                }
            }
        }
        else if (step.isFlatpakSystem || step.isFlatpakUser)
        {
            if (status == QProcess::NormalExit && exitCode == 0)
            {
                const QVector<PkgUpdateItem> parsed = parseFlatpakUpdates(outStr, step.isFlatpakUser);
                m_checkAccum.items += filterAlreadyInstalledFlatpakOciUpdates(
                    parsed, [&step](const PkgUpdateItem& item) {
                        return lookupInstalledFlatpakAltId(step.program, item);
                    });
            }
            else
            {
                const bool harmlessEmpty = errStr.contains(QLatin1String("No remote refs found"), Qt::CaseInsensitive) ||
                                           errStr.contains(QLatin1String("No remotes configured"), Qt::CaseInsensitive);
                if (!harmlessEmpty)
                {
                    PkgErrorInfo err;
                    err.failed = true;
                    err.title = QStringLiteral("Flatpak update check failed (%1)").arg(step.isFlatpakUser ? QStringLiteral("user") : QStringLiteral("system"));
                    err.command = cmdLine;
                    err.exitCode = exitCode;
                    err.stdoutText = capOutput(outBytes);
                    err.stderrText = capOutput(errBytes);
                    err.timestamp = nowIsoStamp();
                    m_checkAccum.errors.push_back(err);
                }
            }
        }
        else if (step.isFirmware)
        {
            if (status == QProcess::NormalExit && exitCode == 0)
            {
                m_checkAccum.items += parseFwupdUpdatesJson(outBytes);
            }
            else if (!(status == QProcess::NormalExit && exitCode == 2)) // 2 = nothing to update in fwupdmgr
            {
                PkgErrorInfo err;
                err.failed = true;
                err.title = QStringLiteral("Firmware update check failed");
                err.command = cmdLine;
                err.exitCode = exitCode;
                err.stdoutText = capOutput(outBytes);
                err.stderrText = capOutput(errBytes);
                err.timestamp = nowIsoStamp();
                m_checkAccum.errors.push_back(err);
            }
        }

        runNextCheckStep();
    });

    proc->setChildProcessModifier([]() { ::setsid(); });
    proc->start(step.program, step.args);
}

void PkgUpdateManager::runAllUpdates(const UpdateCheckResult& current, bool includeAur)
{
    if (isBusy())
    {
        return;
    }
    m_cancelled = false;
    m_checking = false;
    m_opQueue.clear();
    m_opErrors.clear();
    m_opSucceededSteps = 0;
    m_opSawKernelUpdate = false;
    m_opStdoutAccum.clear();
    m_opStderrAccum.clear();

    for (const PkgUpdateItem& item : current.items)
    {
        if (item.source == PkgSource::Repo && item.isKernel)
        {
            m_opSawKernelUpdate = true;
            break;
        }
    }

    m_opQueue = planAllUpdateSteps(
        current,
        includeAur,
        findTrustedSystemBinary(QStringLiteral("pamac")),
        findTrustedSystemBinary(QStringLiteral("pkexec")),
        findTrustedSystemBinary(QStringLiteral("pacman")),
        findTrustedSystemBinary(QStringLiteral("flatpak")),
        findTrustedSystemBinary(QStringLiteral("fwupdmgr")),
        &m_opErrors);

    if (m_opQueue.isEmpty())
    {
        if (!m_opErrors.isEmpty())
        {
            emit operationFinished(false, m_opErrors.first(), detectRunningKernelMismatch());
        }
        else
        {
            emit operationFinished(true, {}, detectRunningKernelMismatch());
        }
        return;
    }

    m_opTotalSteps = m_opQueue.size();
    m_opDoneSteps = 0;
    emit operationStarted(QStringLiteral("Installing Updates\u2026"));
    runNextOpStep();
}

void PkgUpdateManager::runSingleFlatpakUpdate(const QString& appId, bool isUser)
{
    if (isBusy() || appId.trimmed().isEmpty())
    {
        return;
    }
    m_opErrors.clear();
    m_opSucceededSteps = 0;

    if (!isValidFlatpakAppId(appId))
    {
        PkgErrorInfo err;
        err.failed = true;
        err.title = QStringLiteral("Invalid Flatpak application ID: %1").arg(appId);
        err.exitCode = -1;
        err.timestamp = nowIsoStamp();
        m_opErrors.push_back(err);
        emit operationFinished(false, err, false);
        return;
    }

    const QString flatpakBin = findTrustedSystemBinary(QStringLiteral("flatpak"));
    if (flatpakBin.isEmpty())
    {
        PkgErrorInfo err;
        err.failed = true;
        err.title = QStringLiteral("Flatpak is not installed.");
        err.exitCode = -1;
        err.timestamp = nowIsoStamp();
        m_opErrors.push_back(err);
        emit operationFinished(false, err, false);
        return;
    }

    m_cancelled = false;
    m_checking = false;
    m_opQueue.clear();
    m_opSawKernelUpdate = false;
    m_opStdoutAccum.clear();
    m_opStderrAccum.clear();

    m_opQueue.push_back({
        QStringLiteral("Updating %1").arg(appId),
        flatpakBin,
        {QStringLiteral("update"), QStringLiteral("-y"), QStringLiteral("--noninteractive"),
         isUser ? QStringLiteral("--user") : QStringLiteral("--system"), appId},
        false,
        false,
        !isUser,
        isUser,
        false,
    });
    m_opTotalSteps = 1;
    m_opDoneSteps = 0;
    emit operationStarted(QStringLiteral("Updating %1\u2026").arg(appId));
    runNextOpStep();
}

void PkgUpdateManager::runSingleAurUpdate(const QString& pkgName)
{
    if (isBusy() || pkgName.trimmed().isEmpty())
    {
        return;
    }
    m_opErrors.clear();
    m_opSucceededSteps = 0;

    if (!isValidPkgName(pkgName))
    {
        PkgErrorInfo err;
        err.failed = true;
        err.title = QStringLiteral("Invalid AUR package name: %1").arg(pkgName);
        err.exitCode = -1;
        err.timestamp = nowIsoStamp();
        m_opErrors.push_back(err);
        emit operationFinished(false, err, false);
        return;
    }

    const QString pamacBin = findTrustedSystemBinary(QStringLiteral("pamac"));
    if (pamacBin.isEmpty())
    {
        PkgErrorInfo err;
        err.failed = true;
        err.title = QStringLiteral("pamac is not installed (required for AUR updates).");
        err.exitCode = -1;
        err.timestamp = nowIsoStamp();
        m_opErrors.push_back(err);
        emit operationFinished(false, err, false);
        return;
    }

    m_cancelled = false;
    m_checking = false;
    m_opQueue.clear();
    m_opSawKernelUpdate = false;
    m_opStdoutAccum.clear();
    m_opStderrAccum.clear();

    m_opQueue.push_back({
        QStringLiteral("Building AUR package %1").arg(pkgName),
        pamacBin,
        {QStringLiteral("build"), QStringLiteral("--no-confirm"), pkgName},
        false,
        true,
        false,
        false,
        false,
    });
    m_opTotalSteps = 1;
    m_opDoneSteps = 0;
    emit operationStarted(QStringLiteral("Building %1\u2026").arg(pkgName));
    runNextOpStep();
}

void PkgUpdateManager::parseAndEmitProgress(const QString& line)
{
    static const QRegularExpression pctRe(QStringLiteral("(\\d{1,3})%"));
    const QRegularExpressionMatch pm = pctRe.match(line);
    if (pm.hasMatch())
    {
        const int localPct = qBound(0, pm.captured(1).toInt(), 100);
        const int overall = m_opTotalSteps > 0
                                ? ((m_opDoneSteps * 100 + localPct) / m_opTotalSteps)
                                : localPct;
        emit operationProgress(m_opCurrentLabel, overall);
        return;
    }

    static const QRegularExpression ratioRe(QStringLiteral("\\[(\\d+)/(\\d+)\\]"));
    const QRegularExpressionMatch rm = ratioRe.match(line);
    if (rm.hasMatch())
    {
        const int cur = rm.captured(1).toInt();
        const int tot = rm.captured(2).toInt();
        if (tot > 0)
        {
            const int localPct = qBound(0, (cur * 100) / tot, 100);
            const int overall = m_opTotalSteps > 0
                                    ? ((m_opDoneSteps * 100 + localPct) / m_opTotalSteps)
                                    : localPct;
            emit operationProgress(m_opCurrentLabel, overall);
        }
    }
}

void PkgUpdateManager::runNextOpStep()
{
    if (m_cancelled)
    {
        PkgErrorInfo err;
        err.failed = true;
        err.title = QStringLiteral("Update cancelled by user.");
        err.command = m_opCurrentCmd;
        err.exitCode = -2;
        err.stdoutText = capOutput(m_opStdoutAccum);
        err.stderrText = capOutput(m_opStderrAccum);
        err.timestamp = nowIsoStamp();
        m_activeProc = nullptr;
        emit operationFinished(false, err, detectRunningKernelMismatch());
        return;
    }

    if (m_opQueue.isEmpty())
    {
        m_activeProc = nullptr;
        const bool reboot = m_opSawKernelUpdate || detectRunningKernelMismatch();
        if (m_opErrors.isEmpty())
        {
            emit operationProgress(QStringLiteral("Finished"), 100);
            emit operationFinished(true, {}, reboot);
        }
        else if (m_opErrors.size() == 1)
        {
            emit operationFinished(false, m_opErrors.first(), reboot);
        }
        else
        {
            PkgErrorInfo summary;
            summary.failed = true;
            summary.title = QStringLiteral("%1 update step(s) failed").arg(m_opErrors.size());
            QStringList cmds;
            QStringList outParts;
            QStringList errParts;
            for (const PkgErrorInfo& e : m_opErrors)
            {
                if (!e.command.isEmpty())
                {
                    cmds.append(e.command);
                }
                if (!e.stdoutText.isEmpty())
                {
                    outParts.append(QStringLiteral("[%1]\n%2").arg(e.title, e.stdoutText));
                }
                if (!e.stderrText.isEmpty())
                {
                    errParts.append(QStringLiteral("[%1]\n%2").arg(e.title, e.stderrText));
                }
            }
            summary.command = cmds.join(QStringLiteral(" ; "));
            summary.exitCode = m_opErrors.first().exitCode;
            summary.stdoutText = outParts.join(QStringLiteral("\n\n"));
            summary.stderrText = errParts.join(QStringLiteral("\n\n"));
            summary.timestamp = nowIsoStamp();
            emit operationFinished(false, summary, reboot);
        }
        return;
    }

    const Step step = m_opQueue.takeFirst();
    m_opCurrentLabel = step.label;
    m_opCurrentCmd = formatCommandLine(step.program, step.args);
    m_opStdoutAccum.clear();
    m_opStderrAccum.clear();

    emit operationOutput(QStringLiteral("$ %1").arg(m_opCurrentCmd), false);
    emit operationProgress(step.label, m_opTotalSteps > 0 ? (m_opDoneSteps * 100) / m_opTotalSteps : -1);

    auto* proc = new QProcess(this);
    m_activeProc = proc;

    connect(proc, &QProcess::readyReadStandardOutput, this, [this, proc]() {
        const QByteArray chunk = proc->readAllStandardOutput();
        appendCapped(m_opStdoutAccum, chunk, kMaxCapturedOutput);
        for (const QString& line : QString::fromUtf8(chunk).split(QRegularExpression(QStringLiteral("[\\r\\n]+")), Qt::SkipEmptyParts))
        {
            emit operationOutput(line, false);
            parseAndEmitProgress(line);
        }
    });

    connect(proc, &QProcess::readyReadStandardError, this, [this, proc]() {
        const QByteArray chunk = proc->readAllStandardError();
        appendCapped(m_opStderrAccum, chunk, kMaxCapturedOutput);
        for (const QString& line : QString::fromUtf8(chunk).split(QRegularExpression(QStringLiteral("[\\r\\n]+")), Qt::SkipEmptyParts))
        {
            emit operationOutput(line, true);
            parseAndEmitProgress(line);
        }
    });

    connect(proc, &QProcess::errorOccurred, this, [this, proc, step](QProcess::ProcessError pe) {
        if (pe == QProcess::FailedToStart)
        {
            PkgErrorInfo err;
            err.failed = true;
            err.title = QStringLiteral("Failed to launch: %1").arg(step.label);
            err.command = m_opCurrentCmd;
            err.exitCode = -1;
            err.stdoutText = capOutput(m_opStdoutAccum);
            err.stderrText = proc->errorString();
            err.timestamp = nowIsoStamp();
            proc->deleteLater();
            m_activeProc = nullptr;
            m_opErrors.push_back(err);
            m_opDoneSteps++;
            runNextOpStep();
        }
    });

    connect(proc, &QProcess::finished, this, [this, proc, step](int exitCode, QProcess::ExitStatus status) {
        const QByteArray remOut = proc->readAllStandardOutput();
        const QByteArray remErr = proc->readAllStandardError();
        if (!remOut.isEmpty())
        {
            appendCapped(m_opStdoutAccum, remOut, kMaxCapturedOutput);
            for (const QString& line : QString::fromUtf8(remOut).split(QRegularExpression(QStringLiteral("[\\r\\n]+")), Qt::SkipEmptyParts))
            {
                emit operationOutput(line, false);
            }
        }
        if (!remErr.isEmpty())
        {
            appendCapped(m_opStderrAccum, remErr, kMaxCapturedOutput);
            for (const QString& line : QString::fromUtf8(remErr).split(QRegularExpression(QStringLiteral("[\\r\\n]+")), Qt::SkipEmptyParts))
            {
                emit operationOutput(line, true);
            }
        }
        proc->deleteLater();
        m_activeProc = nullptr;

        if (m_cancelled)
        {
            runNextOpStep();
            return;
        }
        if (status != QProcess::NormalExit || exitCode != 0)
        {
            PkgErrorInfo err;
            err.failed = true;
            err.title = QStringLiteral("%1 failed (exit code %2)").arg(step.label).arg(exitCode);
            err.command = m_opCurrentCmd;
            err.exitCode = exitCode;
            err.stdoutText = capOutput(m_opStdoutAccum);
            err.stderrText = capOutput(m_opStderrAccum);
            err.timestamp = nowIsoStamp();
            m_opErrors.push_back(err);
            m_opDoneSteps++;
            runNextOpStep();
            return;
        }

        m_opSucceededSteps++;
        m_opDoneSteps++;
        runNextOpStep();
    });

    proc->setChildProcessModifier([]() { ::setsid(); });
    proc->start(step.program, step.args);
}

void PkgUpdateManager::cancelOperation()
{
    m_cancelled = true;
    if (m_activeProc)
    {
        m_activeProc->terminate();
        if (!m_activeProc->waitForFinished(1500))
        {
            m_activeProc->kill();
        }
    }
}

} // namespace PkgBackend
