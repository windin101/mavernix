#include "pkg-catalog.hpp"

#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImageReader>
#include <QIODevice>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QUrl>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>
#include <QXmlStreamReader>

#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace PkgBackend
{

namespace
{

constexpr qint64 kMaxCatalogCacheBytes = 32LL * 1024 * 1024;
constexpr qint64 kMaxArtcraftJsonBytes = 8LL * 1024 * 1024;
constexpr qint64 kMaxArtcraftIconBase64Chars = 1400000;
constexpr qint64 kMaxAppStreamDecompressedBytes = 96LL * 1024 * 1024;
constexpr qint64 kMaxCapturedProcBytes = 512 * 1024;
constexpr qint64 kMaxAurStdoutBytes = 2LL * 1024 * 1024;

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

bool readRegularFileBounded(const QString& path, qint64 maxBytes, QByteArray& out)
{
    out.clear();
    const QByteArray encoded = QFile::encodeName(path);
    const int fd = ::open(encoded.constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
    {
        return false;
    }
    struct stat st{};
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0 || st.st_size > maxBytes)
    {
        ::close(fd);
        return false;
    }
    out.reserve(static_cast<int>(st.st_size));
    char buf[8192];
    for (;;)
    {
        const ssize_t n = ::read(fd, buf, sizeof(buf));
        if (n > 0)
        {
            if (out.size() + static_cast<qint64>(n) > maxBytes)
            {
                out.clear();
                ::close(fd);
                return false;
            }
            out.append(buf, static_cast<int>(n));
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
        out.clear();
        ::close(fd);
        return false;
    }
    ::close(fd);
    return true;
}

bool writePrivateFileAtomic(const QString& path, const QByteArray& payload)
{
    const QByteArray encoded = QFile::encodeName(path);
    struct stat existingSt{};
    if (::lstat(encoded.constData(), &existingSt) == 0 && S_ISLNK(existingSt.st_mode))
    {
        return false;
    }
    const QString parentDir = QFileInfo(path).absolutePath();
    if (!QDir().mkpath(parentDir))
    {
        return false;
    }
    if (parentDir.endsWith(QStringLiteral("/mavernix")) ||
        parentDir.contains(QStringLiteral("/mavernix/")))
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

QString nowIsoStamp()
{
    return QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
}

QString formatCommandLine(const QString& program, const QStringList& args)
{
    QStringList parts;
    parts.reserve(args.size() + 1);
    parts.append(program);
    for (const QString& arg : args)
    {
        if (arg.contains(QLatin1Char(' ')) || arg.contains(QLatin1Char('\t')))
        {
            parts.append(QLatin1Char('\'') + arg + QLatin1Char('\''));
        }
        else
        {
            parts.append(arg);
        }
    }
    return parts.join(QLatin1Char(' '));
}

bool hasXmlLangAttribute(const QXmlStreamAttributes& attrs)
{
    if (attrs.hasAttribute(QStringLiteral("http://www.w3.org/XML/1998/namespace"), QStringLiteral("lang")))
    {
        return true;
    }
    for (const QXmlStreamAttribute& attr : attrs)
    {
        if (attr.qualifiedName() == QLatin1String("xml:lang"))
        {
            return true;
        }
    }
    return false;
}

QString stripDesktopSuffix(const QString& id)
{
    QString out = id.trimmed();
    if (out.endsWith(QLatin1String(".desktop"), Qt::CaseInsensitive))
    {
        out.chop(8);
    }
    return out;
}

QString resolveCachedIconPath(const QString& iconBaseDir, const QString& fileName, int widthHint)
{
    if (iconBaseDir.isEmpty() || fileName.isEmpty() || fileName.contains(QLatin1Char('/')) ||
        fileName.contains(QStringLiteral("..")))
    {
        return QString();
    }
    QStringList sizeDirs;
    if (widthHint > 0)
    {
        sizeDirs.append(QStringLiteral("%1x%1").arg(widthHint));
    }
    for (const QString& s : {QStringLiteral("128x128"), QStringLiteral("64x64"), QStringLiteral("48x48")})
    {
        if (!sizeDirs.contains(s))
        {
            sizeDirs.append(s);
        }
    }
    for (const QString& sub : sizeDirs)
    {
        const QString candidate = iconBaseDir + QLatin1Char('/') + sub + QLatin1Char('/') + fileName;
        if (QFileInfo::exists(candidate))
        {
            return candidate;
        }
    }
    return QString();
}

int iconScore(const QString& path)
{
    if (path.isEmpty())
    {
        return 0;
    }
    int score = 1;
    if (path.contains(QStringLiteral("/128x128/")))
    {
        score += 30;
    }
    else if (path.contains(QStringLiteral("/64x64/")))
    {
        score += 20;
    }
    else if (path.contains(QStringLiteral("/48x48/")))
    {
        score += 10;
    }
    if (path.endsWith(QLatin1String(".png"), Qt::CaseInsensitive))
    {
        score += 5;
    }
    return score;
}

QString readDescriptionText(QXmlStreamReader& reader)
{
    QStringList blocks;
    int depth = 1;
    while (!reader.atEnd() && depth > 0)
    {
        const auto token = reader.readNext();
        if (token == QXmlStreamReader::StartElement)
        {
            const QStringView tag = reader.name();
            if ((tag == QLatin1String("p") || tag == QLatin1String("li")) &&
                !hasXmlLangAttribute(reader.attributes()))
            {
                const QString text = reader.readElementText(QXmlStreamReader::IncludeChildElements).simplified();
                if (!text.isEmpty())
                {
                    blocks.append(tag == QLatin1String("li") ? (QStringLiteral("\u2022 ") + text) : text);
                }
            }
            else if (hasXmlLangAttribute(reader.attributes()))
            {
                reader.skipCurrentElement();
            }
            else
            {
                ++depth;
            }
        }
        else if (token == QXmlStreamReader::EndElement)
        {
            --depth;
        }
    }
    return blocks.join(QStringLiteral("\n\n"));
}

QString canonicalMergeKey(const CatalogApp& app)
{
    if (!app.id.isEmpty())
    {
        return stripDesktopSuffix(app.id).toLower();
    }
    if (!app.launchable.isEmpty())
    {
        return stripDesktopSuffix(app.launchable).toLower();
    }
    if (!app.flatpakId.isEmpty())
    {
        return app.flatpakId.toLower();
    }
    return app.repoPkgName.toLower();
}

bool runSimpleCommand(const QString& program, const QStringList& args, int timeoutMs, QByteArray& outStdout,
    QByteArray& outStderr, int& outExitCode, QString& outStartError,
    qint64 maxStdoutBytes = kMaxAppStreamDecompressedBytes,
    const std::shared_ptr<std::atomic<bool>>& cancelFlag = {})
{
    outStdout.clear();
    outStderr.clear();
    if (cancelFlag && cancelFlag->load())
    {
        outExitCode = -3;
        outStartError = QStringLiteral("Cancelled");
        return false;
    }
    QProcess proc;
    proc.start(program, args);
    if (!proc.waitForStarted(5000))
    {
        outExitCode = -1;
        outStartError = proc.errorString();
        return false;
    }
    const qint64 deadline = QDateTime::currentMSecsSinceEpoch() + timeoutMs;
    while (proc.state() != QProcess::NotRunning)
    {
        if (cancelFlag && cancelFlag->load())
        {
            proc.kill();
            proc.waitForFinished(1500);
            outExitCode = -3;
            outStartError = QStringLiteral("Cancelled");
            return false;
        }
        if (QDateTime::currentMSecsSinceEpoch() >= deadline)
        {
            proc.kill();
            proc.waitForFinished(1500);
            appendCapped(outStderr, proc.readAllStandardError(), kMaxCapturedProcBytes);
            outExitCode = -2;
            outStartError = QStringLiteral("Process timed out after %1 ms").arg(timeoutMs);
            return false;
        }
        proc.waitForReadyRead(200);
        const QByteArray outChunk = proc.readAllStandardOutput();
        if (!outChunk.isEmpty())
        {
            if (outStdout.size() + outChunk.size() > maxStdoutBytes)
            {
                proc.kill();
                proc.waitForFinished(1500);
                outStdout.clear();
                outExitCode = -4;
                outStartError = QStringLiteral("Process output exceeded size limit");
                return false;
            }
            outStdout.append(outChunk);
        }
        appendCapped(outStderr, proc.readAllStandardError(), kMaxCapturedProcBytes);
    }
    const QByteArray tailOut = proc.readAllStandardOutput();
    if (outStdout.size() + tailOut.size() > maxStdoutBytes)
    {
        outStdout.clear();
        outExitCode = -4;
        outStartError = QStringLiteral("Process output exceeded size limit");
        return false;
    }
    outStdout.append(tailOut);
    appendCapped(outStderr, proc.readAllStandardError(), kMaxCapturedProcBytes);
    outExitCode = proc.exitCode();
    return proc.exitStatus() == QProcess::NormalExit && outExitCode == 0;
}

QString findFlatpakAppStreamPath(QString& outIconBaseDir)
{
    const QString systemPath = QStringLiteral("/var/lib/flatpak/appstream/flathub/x86_64/active/appstream.xml");
    if (QFileInfo::exists(systemPath))
    {
        outIconBaseDir = QStringLiteral("/var/lib/flatpak/appstream/flathub/x86_64/active/icons");
        return systemPath;
    }
    const QString userPath =
        QDir::homePath() + QStringLiteral("/.local/share/flatpak/appstream/flathub/x86_64/active/appstream.xml");
    if (QFileInfo::exists(userPath))
    {
        outIconBaseDir =
            QDir::homePath() + QStringLiteral("/.local/share/flatpak/appstream/flathub/x86_64/active/icons");
        return userPath;
    }
    outIconBaseDir.clear();
    return QString();
}

QVariantMap computeCatalogFingerprint(const QStringList& swcatalogFiles, const QString& flatpakXmlPath)
{
    QVariantList fileEntries;
    auto appendFile = [&fileEntries](const QString& path) {
        const QFileInfo fi(path);
        if (!fi.exists())
        {
            return;
        }
        QVariantMap m;
        m.insert(QStringLiteral("path"), fi.absoluteFilePath());
        m.insert(QStringLiteral("size"), fi.size());
        m.insert(QStringLiteral("mtime"), fi.lastModified().toSecsSinceEpoch());
        fileEntries.append(m);
    };
    for (const QString& p : swcatalogFiles)
    {
        appendFile(p);
    }
    if (!flatpakXmlPath.isEmpty())
    {
        appendFile(flatpakXmlPath);
    }
    QVariantMap fp;
    fp.insert(QStringLiteral("version"), 2);
    fp.insert(QStringLiteral("files"), fileEntries);
    return fp;
}

void queryLiveInstalledState(QSet<QString>& outRepoPkgs, QVector<InstalledFlatpakInfo>& outFlatpaks,
    QVector<PkgErrorInfo>& outErrors, const std::shared_ptr<std::atomic<bool>>& cancelFlag = {})
{
    outRepoPkgs.clear();
    outFlatpaks.clear();

    const QString pacmanBin = findTrustedSystemBinary(QStringLiteral("pacman"));
    if (!pacmanBin.isEmpty())
    {
        QByteArray out, err;
        int code = 0;
        QString startErr;
        if (runSimpleCommand(pacmanBin, {QStringLiteral("-Qq")}, 15000, out, err, code, startErr,
                16LL * 1024 * 1024, cancelFlag))
        {
            const QString text = QString::fromUtf8(out);
            for (const QString& line : text.split(QLatin1Char('\n'), Qt::SkipEmptyParts))
            {
                const QString pkg = line.trimmed();
                if (!pkg.isEmpty())
                {
                    outRepoPkgs.insert(pkg);
                }
            }
        }
        else if (!(cancelFlag && cancelFlag->load()))
        {
            PkgErrorInfo info;
            info.failed = true;
            info.title = QStringLiteral("Failed to query installed packages");
            info.command = QStringLiteral("pacman -Qq");
            info.exitCode = code;
            info.stdoutText = QString::fromUtf8(out).trimmed();
            info.stderrText = QString::fromUtf8(err).trimmed();
            if (info.stderrText.isEmpty() && !startErr.isEmpty())
            {
                info.stderrText = startErr;
            }
            info.timestamp = nowIsoStamp();
            outErrors.append(info);
        }
    }

    const QString flatpakBin = findTrustedSystemBinary(QStringLiteral("flatpak"));
    if (!flatpakBin.isEmpty())
    {
        QByteArray out, err;
        int code = 0;
        QString startErr;
        const QStringList args = {QStringLiteral("list"), QStringLiteral("--app"),
            QStringLiteral("--columns=application,name,version,origin,installation")};
        if (runSimpleCommand(flatpakBin, args, 15000, out, err, code, startErr,
                16LL * 1024 * 1024, cancelFlag))
        {
            outFlatpaks = parseFlatpakListOutput(QString::fromUtf8(out));
        }
        else if (!(cancelFlag && cancelFlag->load()))
        {
            PkgErrorInfo info;
            info.failed = true;
            info.title = QStringLiteral("Failed to query installed Flatpak apps");
            info.command = formatCommandLine(flatpakBin, args);
            info.exitCode = code;
            info.stdoutText = QString::fromUtf8(out).trimmed();
            info.stderrText = QString::fromUtf8(err).trimmed();
            if (info.stderrText.isEmpty() && !startErr.isEmpty())
            {
                info.stderrText = startErr;
            }
            info.timestamp = nowIsoStamp();
            outErrors.append(info);
        }
    }
}

void applyInstalledStateToApps(QVector<CatalogApp>& apps, const QSet<QString>& repoPkgs,
    const QVector<InstalledFlatpakInfo>& flatpaks)
{
    QHash<QString, InstalledFlatpakInfo> fpById;
    for (const InstalledFlatpakInfo& fp : flatpaks)
    {
        fpById.insert(fp.appId.toLower(), fp);
    }

    QSet<QString> seenFlatpakIds;
    for (CatalogApp& app : apps)
    {
        app.installedRepo = !app.repoPkgName.isEmpty() && repoPkgs.contains(app.repoPkgName);
        if (!app.flatpakId.isEmpty())
        {
            const QString key = app.flatpakId.toLower();
            const auto it = fpById.constFind(key);
            if (it != fpById.cend())
            {
                app.installedFlatpak = true;
                app.flatpakIsUser = it->isUser;
                if (!it->origin.isEmpty())
                {
                    app.flatpakOrigin = it->origin;
                }
                if (app.version.isEmpty() && !it->version.isEmpty())
                {
                    app.version = it->version;
                }
                seenFlatpakIds.insert(key);
            }
            else
            {
                app.installedFlatpak = false;
            }
        }
    }

    // Surface locally-installed Flatpak apps that are not in the Flathub AppStream index.
    for (const InstalledFlatpakInfo& fp : flatpaks)
    {
        if (seenFlatpakIds.contains(fp.appId.toLower()))
        {
            continue;
        }
        CatalogApp extra;
        extra.id = fp.appId;
        extra.name = fp.name.isEmpty() ? fp.appId : fp.name;
        extra.summary = fp.origin.isEmpty() ? QStringLiteral("Installed Flatpak application")
                                            : QStringLiteral("Installed from %1").arg(fp.origin);
        extra.flatpakId = fp.appId;
        extra.flatpakOrigin = fp.origin;
        extra.flatpakIsUser = fp.isUser;
        extra.version = fp.version;
        extra.launchable = fp.appId;
        extra.installedFlatpak = true;
        extra.categories = {QStringLiteral("Utility")};
        apps.append(extra);
    }
}

} // namespace

QString normalizeStoreCategory(const QString& raw)
{
    const QString c = raw.trimmed().toLower();
    if (c == QLatin1String("audiovideo") || c == QLatin1String("audio") || c == QLatin1String("video") ||
        c == QLatin1String("music") || c == QLatin1String("player") || c == QLatin1String("recorder") ||
        c == QLatin1String("midi") || c == QLatin1String("mixer") || c == QLatin1String("tv"))
    {
        return QStringLiteral("AudioVideo");
    }
    if (c == QLatin1String("development") || c == QLatin1String("ide") || c == QLatin1String("texteditor") ||
        c == QLatin1String("debugger") || c == QLatin1String("building") || c == QLatin1String("revisioncontrol"))
    {
        return QStringLiteral("Development");
    }
    if (c == QLatin1String("game") || c == QLatin1String("games") || c == QLatin1String("actiongame") ||
        c == QLatin1String("adventuregame") || c == QLatin1String("arcadegame") || c == QLatin1String("boardgame") ||
        c == QLatin1String("cardgame") || c == QLatin1String("emulator") || c == QLatin1String("logicgame") ||
        c == QLatin1String("roleplaying") || c == QLatin1String("simulation") || c == QLatin1String("strategygame"))
    {
        return QStringLiteral("Games");
    }
    if (c == QLatin1String("graphics") || c == QLatin1String("2dgraphics") || c == QLatin1String("3dgraphics") ||
        c == QLatin1String("photography") || c == QLatin1String("vectorgraphics") ||
        c == QLatin1String("rastergraphics") || c == QLatin1String("viewer"))
    {
        return QStringLiteral("Graphics");
    }
    if (c == QLatin1String("network") || c == QLatin1String("webbrowser") || c == QLatin1String("email") ||
        c == QLatin1String("chat") || c == QLatin1String("instantmessaging") ||
        c == QLatin1String("filetransfer") || c == QLatin1String("remoteaccess") || c == QLatin1String("p2p") ||
        c == QLatin1String("news") || c == QLatin1String("internet"))
    {
        return QStringLiteral("Network");
    }
    if (c == QLatin1String("office") || c == QLatin1String("wordprocessor") || c == QLatin1String("spreadsheet") ||
        c == QLatin1String("presentation") || c == QLatin1String("calendar") || c == QLatin1String("contactmanagement") ||
        c == QLatin1String("finance") || c == QLatin1String("projectmanagement"))
    {
        return QStringLiteral("Office");
    }
    if (c == QLatin1String("system") || c == QLatin1String("settings") || c == QLatin1String("monitor") ||
        c == QLatin1String("terminalemulator") || c == QLatin1String("filesystem") ||
        c == QLatin1String("packagemanager") || c == QLatin1String("security"))
    {
        return QStringLiteral("System");
    }
    if (c == QLatin1String("utility") || c == QLatin1String("utilities") || c == QLatin1String("accessories") ||
        c == QLatin1String("archiving") || c == QLatin1String("calculator") || c == QLatin1String("clock") ||
        c == QLatin1String("compression"))
    {
        return QStringLiteral("Utility");
    }
    if (c == QLatin1String("education") || c == QLatin1String("teaching"))
    {
        return QStringLiteral("Education");
    }
    if (c == QLatin1String("science") || c == QLatin1String("math") || c == QLatin1String("engineering") ||
        c == QLatin1String("astronomy") || c == QLatin1String("chemistry") || c == QLatin1String("physics"))
    {
        return QStringLiteral("Science");
    }
    return QString();
}

QString categoryDisplayName(const QString& categoryKey)
{
    if (categoryKey == QLatin1String("AudioVideo")) return QStringLiteral("Audio & Video");
    if (categoryKey == QLatin1String("Development")) return QStringLiteral("Development");
    if (categoryKey == QLatin1String("Games")) return QStringLiteral("Games");
    if (categoryKey == QLatin1String("Graphics")) return QStringLiteral("Graphics");
    if (categoryKey == QLatin1String("Network")) return QStringLiteral("Internet");
    if (categoryKey == QLatin1String("Office")) return QStringLiteral("Office");
    if (categoryKey == QLatin1String("System")) return QStringLiteral("System");
    if (categoryKey == QLatin1String("Utility")) return QStringLiteral("Utilities");
    if (categoryKey == QLatin1String("Education")) return QStringLiteral("Education");
    if (categoryKey == QLatin1String("Science")) return QStringLiteral("Science");
    return categoryKey;
}

QStringList standardStoreCategories()
{
    return {
        QStringLiteral("AudioVideo"),
        QStringLiteral("Development"),
        QStringLiteral("Games"),
        QStringLiteral("Graphics"),
        QStringLiteral("Network"),
        QStringLiteral("Office"),
        QStringLiteral("System"),
        QStringLiteral("Utility"),
        QStringLiteral("Education"),
        QStringLiteral("Science"),
    };
}

QVector<CatalogApp> parseAppStreamXml(QIODevice* device, bool isFlatpak, const QString& originHint,
    const QString& iconBaseDir)
{
    QVector<CatalogApp> apps;
    if (device == nullptr)
    {
        return apps;
    }

    QXmlStreamReader reader(device);
    QString docOrigin = originHint;
    bool inComponent = false;
    bool inDeveloper = false;
    bool inCategories = false;
    bool skipComponent = false;
    CatalogApp current;
    int bestCachedIconScore = 0;

    while (!reader.atEnd())
    {
        const auto token = reader.readNext();
        if (token == QXmlStreamReader::StartElement)
        {
            const QStringView tag = reader.name();
            if (tag == QLatin1String("components"))
            {
                const QString attrOrigin = reader.attributes().value(QStringLiteral("origin")).toString().trimmed();
                if (!attrOrigin.isEmpty() && docOrigin.isEmpty())
                {
                    docOrigin = attrOrigin;
                }
                continue;
            }
            if (tag == QLatin1String("component"))
            {
                const QString type = reader.attributes().value(QStringLiteral("type")).toString();
                if (type != QLatin1String("desktop-application") && type != QLatin1String("desktop"))
                {
                    skipComponent = true;
                    inComponent = false;
                    reader.skipCurrentElement();
                    continue;
                }
                inComponent = true;
                inDeveloper = false;
                inCategories = false;
                skipComponent = false;
                current = CatalogApp{};
                bestCachedIconScore = 0;
                continue;
            }
            if (!inComponent || skipComponent)
            {
                continue;
            }

            if (tag == QLatin1String("id"))
            {
                if (current.id.isEmpty())
                {
                    current.id = reader.readElementText().trimmed();
                }
                else
                {
                    reader.skipCurrentElement();
                }
            }
            else if (tag == QLatin1String("pkgname"))
            {
                if (!isFlatpak && current.repoPkgName.isEmpty())
                {
                    current.repoPkgName = reader.readElementText().trimmed();
                }
                else
                {
                    reader.skipCurrentElement();
                }
            }
            else if (tag == QLatin1String("name") && !inDeveloper)
            {
                if (!hasXmlLangAttribute(reader.attributes()) && current.name.isEmpty())
                {
                    current.name = reader.readElementText().trimmed();
                }
                else
                {
                    reader.skipCurrentElement();
                }
            }
            else if (tag == QLatin1String("summary"))
            {
                if (!hasXmlLangAttribute(reader.attributes()) && current.summary.isEmpty())
                {
                    current.summary = reader.readElementText().trimmed();
                }
                else
                {
                    reader.skipCurrentElement();
                }
            }
            else if (tag == QLatin1String("description"))
            {
                if (current.description.isEmpty())
                {
                    current.description = readDescriptionText(reader);
                }
                else
                {
                    reader.skipCurrentElement();
                }
            }
            else if (tag == QLatin1String("project_license"))
            {
                current.license = reader.readElementText().trimmed();
            }
            else if (tag == QLatin1String("developer"))
            {
                inDeveloper = true;
            }
            else if (tag == QLatin1String("name") && inDeveloper)
            {
                if (!hasXmlLangAttribute(reader.attributes()) && current.developer.isEmpty())
                {
                    current.developer = reader.readElementText().trimmed();
                }
                else
                {
                    reader.skipCurrentElement();
                }
            }
            else if (tag == QLatin1String("developer_name"))
            {
                if (!hasXmlLangAttribute(reader.attributes()) && current.developer.isEmpty())
                {
                    current.developer = reader.readElementText().trimmed();
                }
                else
                {
                    reader.skipCurrentElement();
                }
            }
            else if (tag == QLatin1String("url"))
            {
                const QString urlType = reader.attributes().value(QStringLiteral("type")).toString();
                if (urlType == QLatin1String("homepage") && current.homepage.isEmpty())
                {
                    current.homepage = reader.readElementText().trimmed();
                }
                else
                {
                    reader.skipCurrentElement();
                }
            }
            else if (tag == QLatin1String("launchable"))
            {
                const QString ltype = reader.attributes().value(QStringLiteral("type")).toString();
                if (ltype == QLatin1String("desktop-id") && current.launchable.isEmpty())
                {
                    current.launchable = reader.readElementText().trimmed();
                }
                else
                {
                    reader.skipCurrentElement();
                }
            }
            else if (tag == QLatin1String("bundle"))
            {
                const QString btype = reader.attributes().value(QStringLiteral("type")).toString();
                if (isFlatpak && btype == QLatin1String("flatpak") && current.flatpakId.isEmpty())
                {
                    // Format: app/org.example.App/x86_64/stable
                    const QString bundle = reader.readElementText().trimmed();
                    const QStringList parts = bundle.split(QLatin1Char('/'));
                    if (parts.size() >= 2 && parts[0] == QLatin1String("app"))
                    {
                        current.flatpakId = parts[1];
                    }
                }
                else
                {
                    reader.skipCurrentElement();
                }
            }
            else if (tag == QLatin1String("categories"))
            {
                inCategories = true;
            }
            else if (tag == QLatin1String("category") && inCategories)
            {
                const QString norm = normalizeStoreCategory(reader.readElementText());
                if (!norm.isEmpty() && !current.categories.contains(norm))
                {
                    current.categories.append(norm);
                }
            }
            else if (tag == QLatin1String("icon"))
            {
                const QString iconType = reader.attributes().value(QStringLiteral("type")).toString();
                const int w = reader.attributes().value(QStringLiteral("width")).toInt();
                const QString val = reader.readElementText().trimmed();
                if (iconType == QLatin1String("stock") && current.iconName.isEmpty())
                {
                    current.iconName = val;
                }
                else if (iconType == QLatin1String("cached") && !val.isEmpty())
                {
                    const QString resolved = resolveCachedIconPath(iconBaseDir, val, w);
                    const int sc = iconScore(resolved);
                    if (sc > bestCachedIconScore)
                    {
                        bestCachedIconScore = sc;
                        current.iconPath = resolved;
                    }
                }
            }
            else if (tag == QLatin1String("releases") || tag == QLatin1String("recommends") ||
                     tag == QLatin1String("requires") || tag == QLatin1String("supports") ||
                     tag == QLatin1String("replaces") || tag == QLatin1String("provides") ||
                     tag == QLatin1String("suggests") || tag == QLatin1String("screenshots") ||
                     tag == QLatin1String("content_rating") || tag == QLatin1String("custom") ||
                     tag == QLatin1String("keywords") || tag == QLatin1String("mimetypes") ||
                     tag == QLatin1String("languages") || tag == QLatin1String("translation"))
            {
                // Skip nested relation/metadata subtrees so child <id>/<name> tags
                // cannot clobber the component's own identity (e.g. Steam vs Protontricks).
                reader.skipCurrentElement();
            }
        }
        else if (token == QXmlStreamReader::EndElement)
        {
            const QStringView tag = reader.name();
            if (tag == QLatin1String("developer"))
            {
                inDeveloper = false;
            }
            else if (tag == QLatin1String("categories"))
            {
                inCategories = false;
            }
            else if (tag == QLatin1String("component") && inComponent)
            {
                inComponent = false;
                if (isFlatpak)
                {
                    if (current.flatpakId.isEmpty())
                    {
                        current.flatpakId = stripDesktopSuffix(current.id);
                    }
                    current.flatpakOrigin = originHint.isEmpty() ? QStringLiteral("flathub") : originHint;
                    if (current.launchable.isEmpty())
                    {
                        current.launchable = current.flatpakId;
                    }
                }
                else
                {
                    current.repoOrigin = docOrigin.isEmpty() ? QStringLiteral("extra") : docOrigin;
                    if (current.repoOrigin.startsWith(QStringLiteral("archlinux-arch-")))
                    {
                        current.repoOrigin = current.repoOrigin.mid(15);
                    }
                }

                const bool validSource = isFlatpak ? !current.flatpakId.isEmpty() : !current.repoPkgName.isEmpty();
                if (validSource && !current.name.isEmpty())
                {
                    if (current.id.isEmpty())
                    {
                        current.id = isFlatpak ? current.flatpakId : current.repoPkgName;
                    }
                    else
                    {
                        current.id = stripDesktopSuffix(current.id);
                    }
                    if (current.categories.isEmpty())
                    {
                        current.categories.append(QStringLiteral("Utility"));
                    }
                    apps.append(current);
                }
            }
        }
    }

    return apps;
}

QVector<CatalogApp> mergeCatalogApps(const QVector<CatalogApp>& repoApps, const QVector<CatalogApp>& flatpakApps)
{
    QVector<CatalogApp> merged;
    merged.reserve(repoApps.size() + flatpakApps.size());
    QHash<QString, int> indexByKey;

    auto registerKeys = [&indexByKey](const CatalogApp& app, int idx) {
        const QString k1 = canonicalMergeKey(app);
        if (!k1.isEmpty() && !indexByKey.contains(k1))
        {
            indexByKey.insert(k1, idx);
        }
        if (!app.launchable.isEmpty())
        {
            const QString k2 = stripDesktopSuffix(app.launchable).toLower();
            if (!k2.isEmpty() && !indexByKey.contains(k2))
            {
                indexByKey.insert(k2, idx);
            }
        }
        if (!app.flatpakId.isEmpty())
        {
            const QString k3 = app.flatpakId.toLower();
            if (!indexByKey.contains(k3))
            {
                indexByKey.insert(k3, idx);
            }
        }
    };

    for (const CatalogApp& r : repoApps)
    {
        const QString k1 = canonicalMergeKey(r);
        const QString k2 = r.launchable.isEmpty() ? QString() : stripDesktopSuffix(r.launchable).toLower();
        int idx = indexByKey.value(k1, -1);
        if (idx < 0 && !k2.isEmpty())
        {
            idx = indexByKey.value(k2, -1);
        }
        if (idx < 0)
        {
            idx = merged.size();
            merged.append(r);
            registerKeys(r, idx);
        }
        else
        {
            CatalogApp& dst = merged[idx];
            if (dst.description.isEmpty() && !r.description.isEmpty()) dst.description = r.description;
            if (dst.summary.isEmpty() && !r.summary.isEmpty()) dst.summary = r.summary;
            if (iconScore(r.iconPath) > iconScore(dst.iconPath)) dst.iconPath = r.iconPath;
            if (dst.iconName.isEmpty() && !r.iconName.isEmpty()) dst.iconName = r.iconName;
            if (dst.launchable.isEmpty() && !r.launchable.isEmpty()) dst.launchable = r.launchable;
        }
    }

    for (const CatalogApp& f : flatpakApps)
    {
        const QString k1 = canonicalMergeKey(f);
        const QString k2 = f.launchable.isEmpty() ? QString() : stripDesktopSuffix(f.launchable).toLower();
        const QString k3 = f.flatpakId.toLower();
        int idx = indexByKey.value(k1, -1);
        if (idx < 0 && !k2.isEmpty())
        {
            idx = indexByKey.value(k2, -1);
        }
        if (idx < 0 && !k3.isEmpty())
        {
            idx = indexByKey.value(k3, -1);
        }
        if (idx < 0)
        {
            idx = merged.size();
            merged.append(f);
            registerKeys(f, idx);
        }
        else
        {
            CatalogApp& dst = merged[idx];
            dst.flatpakId = f.flatpakId;
            dst.flatpakOrigin = f.flatpakOrigin;
            if (dst.summary.isEmpty() && !f.summary.isEmpty()) dst.summary = f.summary;
            if (f.description.size() > dst.description.size()) dst.description = f.description;
            if (dst.developer.isEmpty() && !f.developer.isEmpty()) dst.developer = f.developer;
            if (dst.license.isEmpty() && !f.license.isEmpty()) dst.license = f.license;
            if (dst.homepage.isEmpty() && !f.homepage.isEmpty()) dst.homepage = f.homepage;
            if (iconScore(f.iconPath) > iconScore(dst.iconPath)) dst.iconPath = f.iconPath;
            if (dst.iconName.isEmpty() && !f.iconName.isEmpty()) dst.iconName = f.iconName;
            for (const QString& cat : f.categories)
            {
                if (!dst.categories.contains(cat))
                {
                    dst.categories.append(cat);
                }
            }
            registerKeys(f, idx);
        }
    }

    std::sort(merged.begin(), merged.end(), [](const CatalogApp& a, const CatalogApp& b) {
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });
    return merged;
}

QVector<CatalogApp> parsePamacSearchOutput(const QString& text, bool aurOnly)
{
    QVector<CatalogApp> results;
    const QRegularExpression headerRe(
        QStringLiteral("^([A-Za-z0-9@_][A-Za-z0-9@._+-]*)\\s+(\\S+)(?:\\s+\\[Installed\\])?\\s+(\\S+)\\s*$"));

    const QStringList lines = text.split(QLatin1Char('\n'));
    CatalogApp current;
    bool haveCurrent = false;
    QStringList descLines;

    auto flush = [&]() {
        if (!haveCurrent)
        {
            return;
        }
        const QString desc = descLines.join(QLatin1Char(' ')).simplified();
        current.summary = desc;
        current.description = desc;
        results.append(current);
        haveCurrent = false;
        descLines.clear();
    };

    for (const QString& rawLine : lines)
    {
        if (rawLine.isEmpty())
        {
            continue;
        }
        if (rawLine.startsWith(QLatin1Char(' ')) || rawLine.startsWith(QLatin1Char('\t')))
        {
            if (haveCurrent)
            {
                descLines.append(rawLine.trimmed());
            }
            continue;
        }

        const auto match = headerRe.match(rawLine);
        if (!match.hasMatch())
        {
            continue;
        }
        flush();

        const QString pkg = match.captured(1);
        if (!isValidPkgName(pkg))
        {
            continue;
        }
        const QString ver = match.captured(2);
        const QString repo = match.captured(3);
        const bool isAur = (repo.compare(QStringLiteral("AUR"), Qt::CaseInsensitive) == 0);
        if (aurOnly && !isAur)
        {
            continue;
        }

        current = CatalogApp{};
        current.id = pkg;
        current.name = pkg;
        current.version = ver;
        current.categories = {QStringLiteral("Utility")};
        const bool installed = rawLine.contains(QStringLiteral("[Installed]"));
        if (isAur)
        {
            current.aurPkgName = pkg;
            current.installedAur = installed;
        }
        else
        {
            current.repoPkgName = pkg;
            current.repoOrigin = repo;
            current.installedRepo = installed;
        }
        haveCurrent = true;
    }
    flush();

    // pamac search prints highest-relevance matches at the bottom.
    std::reverse(results.begin(), results.end());
    return results;
}

QVector<InstalledFlatpakInfo> parseFlatpakListOutput(const QString& text)
{
    QVector<InstalledFlatpakInfo> list;
    const QStringList lines = text.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString& line : lines)
    {
        const QStringList cols = line.split(QLatin1Char('\t'));
        if (cols.isEmpty() || cols[0].trimmed().isEmpty())
        {
            continue;
        }
        InstalledFlatpakInfo info;
        info.appId = cols[0].trimmed();
        info.name = cols.size() > 1 ? cols[1].trimmed() : QString();
        info.version = cols.size() > 2 ? cols[2].trimmed() : QString();
        info.origin = cols.size() > 3 ? cols[3].trimmed() : QString();
        const QString scope = cols.size() > 4 ? cols[4].trimmed().toLower() : QString();
        info.isUser = (scope == QLatin1String("user"));
        list.append(info);
    }
    return list;
}

QString defaultCatalogCachePath()
{
    QString cacheDir = qEnvironmentVariable("XDG_CACHE_HOME");
    if (cacheDir.isEmpty())
    {
        cacheDir = QDir::homePath() + QStringLiteral("/.cache");
    }
    return cacheDir + QStringLiteral("/mavernix/appstore-catalog-v1.json");
}

QString defaultArtcraftCachePath()
{
    QString cacheDir = qEnvironmentVariable("XDG_CACHE_HOME");
    if (cacheDir.isEmpty())
    {
        cacheDir = QDir::homePath() + QStringLiteral("/.cache");
    }
    return cacheDir + QStringLiteral("/mavernix/artcraft-oci-index.json");
}

QString defaultArtcraftIconDir()
{
    QString cacheDir = qEnvironmentVariable("XDG_CACHE_HOME");
    if (cacheDir.isEmpty())
    {
        cacheDir = QDir::homePath() + QStringLiteral("/.cache");
    }
    return cacheDir + QStringLiteral("/mavernix/artcraft-icons");
}

QVector<CatalogApp> parseArtcraftOciIndexJson(const QByteArray& json, const QString& iconCacheDir,
    const QString& archFilter)
{
    QVector<CatalogApp> apps;
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject())
    {
        return apps;
    }

    if (!iconCacheDir.isEmpty())
    {
        QDir().mkpath(iconCacheDir);
    }

    static const QRegularExpression releaseVerRe(
        QStringLiteral("<release[^>]*\\bversion\\s*=\\s*\"([^\"]+)\""));

    const QJsonArray results = doc.object().value(QStringLiteral("Results")).toArray();
    for (const QJsonValue& rv : results)
    {
        const QJsonObject ro = rv.toObject();
        const QString repoName = ro.value(QStringLiteral("Name")).toString().trimmed();
        const QString shortName = repoName.section(QLatin1Char('/'), -1).trimmed();
        const QJsonArray images = ro.value(QStringLiteral("Images")).toArray();
        if (images.isEmpty())
        {
            continue;
        }

        QJsonObject chosenImg;
        for (const QJsonValue& iv : images)
        {
            const QJsonObject io = iv.toObject();
            const QString arch = io.value(QStringLiteral("Architecture")).toString().toLower();
            if (arch == archFilter.toLower() ||
                (archFilter.toLower() == QLatin1String("amd64") && arch == QLatin1String("x86_64")))
            {
                chosenImg = io;
                break;
            }
        }
        if (chosenImg.isEmpty())
        {
            chosenImg = images.first().toObject();
        }

        const QJsonObject labels = chosenImg.value(QStringLiteral("Labels")).toObject();
        const QString flatpakRef = labels.value(QStringLiteral("org.flatpak.ref")).toString().trimmed();
        QString appId;
        const QStringList refParts = flatpakRef.split(QLatin1Char('/'));
        if (refParts.size() >= 2 && refParts[0] == QLatin1String("app"))
        {
            appId = refParts[1].trimmed();
        }

        CatalogApp app;
        const QString appdataXml = labels.value(QStringLiteral("org.freedesktop.appstream.appdata")).toString();
        if (!appdataXml.isEmpty())
        {
            QByteArray xmlBytes = appdataXml.toUtf8();
            QBuffer buf(&xmlBytes);
            buf.open(QIODevice::ReadOnly);
            const auto parsed = parseAppStreamXml(&buf, true, QStringLiteral("artcraft-oci"), QString());
            if (!parsed.isEmpty())
            {
                app = parsed.first();
            }
            const auto vm = releaseVerRe.match(appdataXml);
            if (vm.hasMatch())
            {
                app.version = vm.captured(1).trimmed();
            }
        }

        if (appId.isEmpty())
        {
            appId = app.flatpakId;
        }
        if (!isValidFlatpakAppId(appId))
        {
            continue;
        }
        app.flatpakId = appId;
        app.id = appId;
        if (app.name.isEmpty())
        {
            app.name = shortName.isEmpty() ? appId : shortName;
        }
        if (app.launchable.isEmpty() || !isValidDesktopLaunchable(app.launchable))
        {
            app.launchable = appId;
        }
        app.flatpakOrigin = QStringLiteral("artcraft-oci");
        app.flatpakIsUser = true;
        app.isArtcraft = true;
        app.downloadBytes = labels.value(QStringLiteral("org.flatpak.download-size")).toString().toLongLong();
        if (app.downloadBytes <= 0)
        {
            app.downloadBytes = static_cast<qint64>(labels.value(QStringLiteral("org.flatpak.download-size")).toDouble());
        }
        if (app.categories.isEmpty())
        {
            app.categories = {QStringLiteral("Graphics")};
        }

        // Decode embedded 128px (or 64px) PNG icon into iconCacheDir.
        if (!iconCacheDir.isEmpty())
        {
            QString dataUri = labels.value(QStringLiteral("org.freedesktop.appstream.icon-128")).toString().trimmed();
            if (dataUri.isEmpty())
            {
                dataUri = labels.value(QStringLiteral("org.freedesktop.appstream.icon-64")).toString().trimmed();
            }
            const QString prefix = QStringLiteral("data:image/png;base64,");
            if (dataUri.startsWith(prefix) && dataUri.size() - prefix.size() <= kMaxArtcraftIconBase64Chars)
            {
                QDir().mkpath(iconCacheDir);
                const QString canonBase = QDir(iconCacheDir).canonicalPath();
                const QString outPath = iconCacheDir + QLatin1Char('/') + appId + QStringLiteral(".png");
                const QString canonParent = QFileInfo(outPath).dir().canonicalPath();
                if (!canonBase.isEmpty() && canonParent == canonBase)
                {
                    if (!QFileInfo::exists(outPath))
                    {
                        const QByteArray pngBytes = QByteArray::fromBase64(dataUri.mid(prefix.size()).toLatin1());
                        if (!pngBytes.isEmpty())
                        {
                            QByteArray imgCopy = pngBytes;
                            QBuffer imgBuf(&imgCopy);
                            imgBuf.open(QIODevice::ReadOnly);
                            QImageReader reader(&imgBuf);
                            const QByteArray fmt = reader.format().toLower();
                            const QSize sz = reader.size();
                            if (fmt == "png" && sz.isValid() && sz.width() <= 1024 && sz.height() <= 1024 &&
                                !reader.read().isNull())
                            {
                                writePrivateFileAtomic(outPath, pngBytes);
                            }
                        }
                    }
                    struct stat iconSt{};
                    if (::lstat(QFile::encodeName(outPath).constData(), &iconSt) == 0 && S_ISREG(iconSt.st_mode))
                    {
                        app.iconPath = outPath;
                    }
                }
            }
        }

        if (!shortName.isEmpty() && !shortName.contains(QLatin1Char('/')) && !shortName.contains(QLatin1String("..")))
        {
            app.hasLocalBin = QFileInfo::exists(QDir::homePath() + QStringLiteral("/.local/bin/") + shortName);
        }
        apps.append(app);
    }

    std::sort(apps.begin(), apps.end(), [](const CatalogApp& a, const CatalogApp& b) {
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });
    return apps;
}

bool saveCatalogCache(const QVector<CatalogApp>& apps, const QVariantMap& fingerprint, const QString& pathOverride)
{
    const QString path = pathOverride.isEmpty() ? defaultCatalogCachePath() : pathOverride;
    QDir().mkpath(QFileInfo(path).path());

    QJsonArray arr;
    for (const CatalogApp& a : apps)
    {
        QJsonObject o;
        o.insert(QStringLiteral("id"), a.id);
        o.insert(QStringLiteral("name"), a.name);
        if (!a.summary.isEmpty()) o.insert(QStringLiteral("summary"), a.summary);
        if (!a.description.isEmpty()) o.insert(QStringLiteral("description"), a.description);
        if (!a.developer.isEmpty()) o.insert(QStringLiteral("developer"), a.developer);
        if (!a.license.isEmpty()) o.insert(QStringLiteral("license"), a.license);
        if (!a.homepage.isEmpty()) o.insert(QStringLiteral("homepage"), a.homepage);
        if (!a.categories.isEmpty()) o.insert(QStringLiteral("categories"), QJsonArray::fromStringList(a.categories));
        if (!a.launchable.isEmpty()) o.insert(QStringLiteral("launchable"), a.launchable);
        if (!a.iconPath.isEmpty()) o.insert(QStringLiteral("iconPath"), a.iconPath);
        if (!a.iconName.isEmpty()) o.insert(QStringLiteral("iconName"), a.iconName);
        if (!a.repoPkgName.isEmpty()) o.insert(QStringLiteral("repoPkgName"), a.repoPkgName);
        if (!a.repoOrigin.isEmpty()) o.insert(QStringLiteral("repoOrigin"), a.repoOrigin);
        if (!a.flatpakId.isEmpty()) o.insert(QStringLiteral("flatpakId"), a.flatpakId);
        if (!a.flatpakOrigin.isEmpty()) o.insert(QStringLiteral("flatpakOrigin"), a.flatpakOrigin);
        if (!a.version.isEmpty()) o.insert(QStringLiteral("version"), a.version);
        arr.append(o);
    }

    QJsonObject root;
    root.insert(QStringLiteral("fingerprint"), QJsonObject::fromVariantMap(fingerprint));
    root.insert(QStringLiteral("apps"), arr);

    const QByteArray payload = QJsonDocument(root).toJson(QJsonDocument::Compact);
    return writePrivateFileAtomic(path, payload);
}

bool loadCatalogCache(QVector<CatalogApp>& outApps, const QVariantMap& expectedFingerprint, const QString& pathOverride)
{
    outApps.clear();
    const QString path = pathOverride.isEmpty() ? defaultCatalogCachePath() : pathOverride;
    QByteArray raw;
    if (!readRegularFileBounded(path, kMaxCatalogCacheBytes, raw))
    {
        return false;
    }
    QJsonParseError parseErr;
    const QJsonDocument doc = QJsonDocument::fromJson(raw, &parseErr);
    if (parseErr.error != QJsonParseError::NoError || !doc.isObject())
    {
        return false;
    }
    const QJsonObject root = doc.object();
    const QVariantMap storedFp = root.value(QStringLiteral("fingerprint")).toObject().toVariantMap();
    if (storedFp != expectedFingerprint)
    {
        return false;
    }

    const QJsonArray arr = root.value(QStringLiteral("apps")).toArray();
    outApps.reserve(arr.size());
    for (const QJsonValue& v : arr)
    {
        const QJsonObject o = v.toObject();
        CatalogApp a;
        a.id = o.value(QStringLiteral("id")).toString();
        a.name = o.value(QStringLiteral("name")).toString();
        a.summary = o.value(QStringLiteral("summary")).toString();
        a.description = o.value(QStringLiteral("description")).toString();
        a.developer = o.value(QStringLiteral("developer")).toString();
        a.license = o.value(QStringLiteral("license")).toString();
        a.homepage = o.value(QStringLiteral("homepage")).toString();
        for (const QJsonValue& cv : o.value(QStringLiteral("categories")).toArray())
        {
            a.categories.append(cv.toString());
        }
        a.launchable = o.value(QStringLiteral("launchable")).toString();
        a.iconPath = o.value(QStringLiteral("iconPath")).toString();
        a.iconName = o.value(QStringLiteral("iconName")).toString();
        a.repoPkgName = o.value(QStringLiteral("repoPkgName")).toString();
        a.repoOrigin = o.value(QStringLiteral("repoOrigin")).toString();
        a.flatpakId = o.value(QStringLiteral("flatpakId")).toString();
        a.flatpakOrigin = o.value(QStringLiteral("flatpakOrigin")).toString();
        a.version = o.value(QStringLiteral("version")).toString();
        if (!a.name.isEmpty())
        {
            outApps.append(a);
        }
    }
    return !outApps.isEmpty();
}

bool isValidFlatpakRemote(const QString& remote)
{
    if (remote.isEmpty() || remote.size() > 64 || remote.contains(QLatin1String("..")))
    {
        return false;
    }
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9._-]{0,63}$"));
    return re.match(remote).hasMatch();
}

bool isValidDesktopLaunchable(const QString& launchable)
{
    if (launchable.isEmpty() || launchable.size() > 263 || launchable.contains(QLatin1String("..")))
    {
        return false;
    }
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9_][A-Za-z0-9._-]{0,254}(\\.desktop)?$"));
    return re.match(launchable).hasMatch();
}

QString detectPreferredFlathubScope()
{
    const QString flatpakBin = findTrustedSystemBinary(QStringLiteral("flatpak"));
    if (flatpakBin.isEmpty())
    {
        return QStringLiteral("--system");
    }
    QByteArray out, err;
    int code = 0;
    QString startErr;
    if (runSimpleCommand(flatpakBin,
            {QStringLiteral("remotes"), QStringLiteral("--columns=name,options")}, 8000, out, err, code, startErr))
    {
        bool hasUser = false;
        bool hasSystem = false;
        const QString text = QString::fromUtf8(out);
        for (const QString& line : text.split(QLatin1Char('\n'), Qt::SkipEmptyParts))
        {
            const QStringList cols = line.split(QLatin1Char('\t'));
            if (cols.isEmpty() || cols[0].trimmed() != QLatin1String("flathub"))
            {
                continue;
            }
            const QString opts = cols.size() > 1 ? cols[1].toLower() : QString();
            if (opts.contains(QStringLiteral("user")))
            {
                hasUser = true;
            }
            else
            {
                hasSystem = true;
            }
        }
        if (hasUser)
        {
            return QStringLiteral("--user");
        }
        if (hasSystem)
        {
            return QStringLiteral("--system");
        }
    }
    return QStringLiteral("--system");
}

// --- PkgCatalogManager ------------------------------------------------------

PkgCatalogManager::PkgCatalogManager(QObject* parent) : QObject(parent) {}

PkgCatalogManager::~PkgCatalogManager()
{
    m_destroyed = true;
    m_shutdownFlag->store(true);
    cancelAurSearch();
    cancelOperation();
    for (const auto& wt : m_workerThreads)
    {
        if (wt && wt->isRunning())
        {
            wt->wait(2000);
        }
    }
}

void PkgCatalogManager::loadCatalogAsync(bool forceRebuild)
{
    if (m_loadingCatalog)
    {
        return;
    }
    m_loadingCatalog = true;
    emit catalogLoadStarted();

    const auto cancelFlag = m_shutdownFlag;
    QPointer<PkgCatalogManager> self(this);
    QThread* thread = QThread::create([self, forceRebuild, cancelFlag]() {
        CatalogLoadResult result;

        QDir swDir(QStringLiteral("/usr/share/swcatalog/xml"));
        QStringList swFiles;
        if (swDir.exists())
        {
            const QStringList entries = swDir.entryList({QStringLiteral("*.xml.gz")}, QDir::Files, QDir::Name);
            for (const QString& e : entries)
            {
                swFiles.append(swDir.filePath(e));
            }
        }

        QString flatpakIconDir;
        const QString flatpakXml = findFlatpakAppStreamPath(flatpakIconDir);
        const QVariantMap fingerprint = computeCatalogFingerprint(swFiles, flatpakXml);

        if (!forceRebuild && loadCatalogCache(result.apps, fingerprint))
        {
            result.fromCache = true;
        }
        else
        {
            const QString gzipBin = findTrustedSystemBinary(QStringLiteral("gzip"));
            QVector<CatalogApp> repoApps;
            for (const QString& gzPath : swFiles)
            {
                if (cancelFlag->load())
                {
                    return;
                }
                const QString base = QFileInfo(gzPath).fileName();
                QString repoShort = base;
                if (repoShort.endsWith(QStringLiteral(".xml.gz")))
                {
                    repoShort.chop(7);
                }
                const QString iconDir =
                    QStringLiteral("/usr/share/swcatalog/icons/archlinux-arch-") + repoShort;

                QByteArray xmlBytes, errBytes;
                int code = 0;
                QString startErr;
                if (gzipBin.isEmpty() || !runSimpleCommand(
                        gzipBin, {QStringLiteral("-dc"), gzPath}, 30000, xmlBytes, errBytes, code, startErr,
                        kMaxAppStreamDecompressedBytes, cancelFlag))
                {
                    if (cancelFlag->load())
                    {
                        return;
                    }
                    PkgErrorInfo err;
                    err.failed = true;
                    err.title = QStringLiteral("Failed to decompress AppStream catalog %1").arg(base);
                    err.command = formatCommandLine(gzipBin.isEmpty() ? QStringLiteral("gzip") : gzipBin,
                        {QStringLiteral("-dc"), gzPath});
                    err.exitCode = gzipBin.isEmpty() ? -1 : code;
                    err.stderrText = QString::fromUtf8(errBytes).trimmed();
                    if (err.stderrText.isEmpty() && !startErr.isEmpty())
                    {
                        err.stderrText = startErr;
                    }
                    else if (err.stderrText.isEmpty() && gzipBin.isEmpty())
                    {
                        err.stderrText = QStringLiteral("Trusted gzip binary not found.");
                    }
                    err.timestamp = nowIsoStamp();
                    result.errors.append(err);
                    continue;
                }

                QBuffer buf(&xmlBytes);
                buf.open(QIODevice::ReadOnly);
                repoApps.append(parseAppStreamXml(&buf, false, repoShort, iconDir));
            }

            QVector<CatalogApp> flatpakApps;
            if (!flatpakXml.isEmpty())
            {
                QFile f(flatpakXml);
                if (f.open(QIODevice::ReadOnly))
                {
                    flatpakApps = parseAppStreamXml(&f, true, QStringLiteral("flathub"), flatpakIconDir);
                }
                else
                {
                    PkgErrorInfo err;
                    err.failed = true;
                    err.title = QStringLiteral("Failed to open Flathub AppStream catalog");
                    err.command = flatpakXml;
                    err.exitCode = -1;
                    err.stderrText = f.errorString();
                    err.timestamp = nowIsoStamp();
                    result.errors.append(err);
                }
            }

            result.apps = mergeCatalogApps(repoApps, flatpakApps);
            if (!result.apps.isEmpty() && result.errors.isEmpty())
            {
                saveCatalogCache(result.apps, fingerprint);
            }
        }

        if (cancelFlag->load())
        {
            return;
        }
        QSet<QString> repoPkgs;
        QVector<InstalledFlatpakInfo> flatpaks;
        queryLiveInstalledState(repoPkgs, flatpaks, result.errors, cancelFlag);
        applyInstalledStateToApps(result.apps, repoPkgs, flatpaks);

        if (self && !cancelFlag->load())
        {
            QMetaObject::invokeMethod(
                self,
                [self, result]() {
                    if (!self || self->m_destroyed)
                    {
                        return;
                    }
                    self->m_loadingCatalog = false;
                    emit self->catalogLoaded(result);
                },
                Qt::QueuedConnection);
        }
    });
    m_workerThreads.erase(std::remove_if(m_workerThreads.begin(), m_workerThreads.end(),
        [](const QPointer<QThread>& t) { return !t || !t->isRunning(); }), m_workerThreads.end());
    m_workerThreads.append(thread);
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start();
}

void PkgCatalogManager::loadArtcraftCatalogAsync(bool forceRefresh)
{
    if (m_loadingArtcraft)
    {
        return;
    }
    m_loadingArtcraft = true;
    emit artcraftCatalogLoadStarted();

    const QString cachePath = defaultArtcraftCachePath();
    const QString iconDir = defaultArtcraftIconDir();
    const QFileInfo cacheFi(cachePath);
    const qint64 maxAgeSecs = 6 * 3600;
    const bool cacheFresh = cacheFi.exists() &&
                            (QDateTime::currentSecsSinceEpoch() - cacheFi.lastModified().toSecsSinceEpoch()) < maxAgeSecs;

    auto finishWithBytes = [this, iconDir](const QByteArray& bytes, const PkgErrorInfo& err) {
        const auto cancelFlag = m_shutdownFlag;
        QPointer<PkgCatalogManager> self(this);
        QThread* thread = QThread::create([self, bytes, iconDir, err, cancelFlag]() {
            QVector<CatalogApp> apps;
            PkgErrorInfo finalErr = err;
            if (!bytes.isEmpty())
            {
                apps = parseArtcraftOciIndexJson(bytes, iconDir);
            }
            if (!apps.isEmpty() && !cancelFlag->load())
            {
                QSet<QString> repoPkgs;
                QVector<InstalledFlatpakInfo> flatpaks;
                QVector<PkgErrorInfo> stateErrs;
                queryLiveInstalledState(repoPkgs, flatpaks, stateErrs, cancelFlag);
                if (!finalErr.failed && !stateErrs.isEmpty())
                {
                    finalErr = stateErrs.first();
                }
                QHash<QString, InstalledFlatpakInfo> fpMap;
                for (const auto& fp : flatpaks)
                {
                    fpMap.insert(fp.appId.toLower(), fp);
                }
                for (auto& a : apps)
                {
                    const auto it = fpMap.constFind(a.flatpakId.toLower());
                    if (it != fpMap.cend())
                    {
                        a.installedFlatpak = true;
                        a.flatpakIsUser = it->isUser;
                    }
                }
            }
            if (self && !cancelFlag->load())
            {
                QMetaObject::invokeMethod(
                    self,
                    [self, apps, finalErr]() {
                        if (!self || self->m_destroyed)
                        {
                            return;
                        }
                        self->m_loadingArtcraft = false;
                        emit self->artcraftCatalogLoaded(apps, finalErr);
                    },
                    Qt::QueuedConnection);
            }
        });
        m_workerThreads.erase(std::remove_if(m_workerThreads.begin(), m_workerThreads.end(),
            [](const QPointer<QThread>& t) { return !t || !t->isRunning(); }), m_workerThreads.end());
        m_workerThreads.append(thread);
        connect(thread, &QThread::finished, thread, &QObject::deleteLater);
        thread->start();
    };

    if (!forceRefresh && cacheFresh)
    {
        QByteArray cached;
        if (readRegularFileBounded(cachePath, kMaxArtcraftJsonBytes, cached) && !cached.isEmpty())
        {
            finishWithBytes(cached, {});
            return;
        }
    }

    if (!m_net)
    {
        m_net = new QNetworkAccessManager(this);
    }
    const QString urlStr = QStringLiteral("https://getartcraft.com/index/static");
    QNetworkRequest req((QUrl(urlStr)));
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(15000);
    QNetworkReply* reply = m_net->get(req);
    auto bodyBuf = std::make_shared<QByteArray>();
    auto overflow = std::make_shared<bool>(false);
    auto timedOut = std::make_shared<bool>(false);

    auto* deadline = new QTimer(reply);
    deadline->setSingleShot(true);
    connect(deadline, &QTimer::timeout, reply, [reply, timedOut]() {
        *timedOut = true;
        reply->abort();
    });
    deadline->start(30000);

    connect(reply, &QNetworkReply::readyRead, this, [reply, bodyBuf, overflow]() {
        const QByteArray chunk = reply->readAll();
        if (bodyBuf->size() + chunk.size() > kMaxArtcraftJsonBytes)
        {
            *overflow = true;
            bodyBuf->clear();
            reply->abort();
            return;
        }
        bodyBuf->append(chunk);
    });
    connect(reply, &QNetworkReply::finished, this,
        [reply, deadline, bodyBuf, overflow, timedOut, cachePath, urlStr, finishWithBytes]() {
        deadline->stop();
        reply->deleteLater();
        const QByteArray tail = reply->readAll();
        if (!*overflow && !tail.isEmpty())
        {
            if (bodyBuf->size() + tail.size() > kMaxArtcraftJsonBytes)
            {
                *overflow = true;
                bodyBuf->clear();
            }
            else
            {
                bodyBuf->append(tail);
            }
        }
        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QUrl finalUrl = reply->url();
        const bool badHost = (finalUrl.scheme().compare(QLatin1String("https"), Qt::CaseInsensitive) != 0) ||
                             (finalUrl.host().compare(QLatin1String("getartcraft.com"), Qt::CaseInsensitive) != 0);
        if (*overflow || *timedOut || badHost || reply->error() != QNetworkReply::NoError ||
            (httpStatus > 0 && httpStatus >= 400))
        {
            PkgErrorInfo err;
            err.failed = true;
            err.title = QStringLiteral("Failed to fetch ArtCraft catalog");
            err.command = QStringLiteral("GET ") + urlStr;
            err.exitCode = httpStatus > 0 ? httpStatus : static_cast<int>(reply->error());
            if (*overflow)
            {
                err.stderrText = QStringLiteral("ArtCraft catalog response exceeded 8 MiB limit.");
            }
            else if (*timedOut)
            {
                err.stderrText = QStringLiteral("ArtCraft catalog request timed out.");
            }
            else if (badHost)
            {
                err.stderrText = QStringLiteral("Unexpected redirect host: %1").arg(finalUrl.toString());
            }
            else
            {
                err.stderrText = reply->errorString();
            }
            if (!bodyBuf->isEmpty())
            {
                err.stdoutText = QString::fromUtf8(bodyBuf->left(4096)).trimmed();
            }
            err.timestamp = nowIsoStamp();

            QByteArray fallback;
            readRegularFileBounded(cachePath, kMaxArtcraftJsonBytes, fallback);
            finishWithBytes(fallback, err);
            return;
        }

        if (!bodyBuf->isEmpty())
        {
            writePrivateFileAtomic(cachePath, *bodyBuf);
        }
        finishWithBytes(*bodyBuf, {});
    });
}

void PkgCatalogManager::refreshInstalledStateAsync()
{
    if (m_refreshingInstalled)
    {
        return;
    }
    m_refreshingInstalled = true;
    const auto cancelFlag = m_shutdownFlag;
    QPointer<PkgCatalogManager> self(this);
    QThread* thread = QThread::create([self, cancelFlag]() {
        QSet<QString> repoPkgs;
        QVector<InstalledFlatpakInfo> flatpaks;
        QVector<PkgErrorInfo> errors;
        queryLiveInstalledState(repoPkgs, flatpaks, errors, cancelFlag);
        if (self && !cancelFlag->load())
        {
            QMetaObject::invokeMethod(
                self,
                [self, repoPkgs, flatpaks, errors]() {
                    if (!self || self->m_destroyed)
                    {
                        return;
                    }
                    self->m_refreshingInstalled = false;
                    emit self->installedStateRefreshed(repoPkgs, flatpaks, errors);
                },
                Qt::QueuedConnection);
        }
    });
    m_workerThreads.erase(std::remove_if(m_workerThreads.begin(), m_workerThreads.end(),
        [](const QPointer<QThread>& t) { return !t || !t->isRunning(); }), m_workerThreads.end());
    m_workerThreads.append(thread);
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start();
}

void PkgCatalogManager::searchAur(const QString& query)
{
    cancelAurSearch();
    const QString trimmed = query.trimmed();
    if (trimmed.isEmpty())
    {
        emit aurSearchFinished({}, {});
        return;
    }
    const QString pamacBin = findTrustedSystemBinary(QStringLiteral("pamac"));
    if (pamacBin.isEmpty())
    {
        PkgErrorInfo err;
        err.failed = true;
        err.title = QStringLiteral("AUR search unavailable");
        err.command = QStringLiteral("pamac search --aur -- ") + trimmed;
        err.exitCode = -1;
        err.stderrText = QStringLiteral("pamac is not installed on this system.");
        err.timestamp = nowIsoStamp();
        emit aurSearchFinished({}, err);
        return;
    }

    auto* proc = new QProcess(this);
    m_aurProc = proc;
    m_aurStdout.clear();
    m_aurStderr.clear();
    const QStringList args = {QStringLiteral("search"), QStringLiteral("--aur"), QStringLiteral("--"), trimmed};
    m_aurCmd = formatCommandLine(pamacBin, args);
    emit aurSearchStarted();

    connect(proc, &QProcess::readyReadStandardOutput, this, [this, proc]() {
        if (m_aurProc == proc) appendCapped(m_aurStdout, proc->readAllStandardOutput(), kMaxAurStdoutBytes);
    });
    connect(proc, &QProcess::readyReadStandardError, this, [this, proc]() {
        if (m_aurProc == proc) appendCapped(m_aurStderr, proc->readAllStandardError(), kMaxCapturedProcBytes);
    });
    connect(proc, &QProcess::errorOccurred, this, [this, proc](QProcess::ProcessError pe) {
        if (pe == QProcess::FailedToStart && m_aurProc == proc)
        {
            PkgErrorInfo err;
            err.failed = true;
            err.title = QStringLiteral("Failed to launch AUR search");
            err.command = m_aurCmd;
            err.exitCode = -1;
            err.stderrText = proc->errorString();
            err.timestamp = nowIsoStamp();
            m_aurProc = nullptr;
            proc->deleteLater();
            emit aurSearchFinished({}, err);
        }
    });
    connect(proc, &QProcess::finished, this, [this, proc](int exitCode, QProcess::ExitStatus status) {
        if (m_aurProc != proc)
        {
            proc->deleteLater();
            return;
        }
        appendCapped(m_aurStdout, proc->readAllStandardOutput(), kMaxAurStdoutBytes);
        appendCapped(m_aurStderr, proc->readAllStandardError(), kMaxCapturedProcBytes);
        const QString outText = QString::fromUtf8(m_aurStdout);
        const QString errText = QString::fromUtf8(m_aurStderr);
        const QString cmd = m_aurCmd;
        m_aurProc = nullptr;
        proc->deleteLater();

        if (status != QProcess::NormalExit || exitCode != 0)
        {
            PkgErrorInfo err;
            err.failed = true;
            err.title = QStringLiteral("AUR search failed");
            err.command = cmd;
            err.exitCode = exitCode;
            err.stdoutText = outText.trimmed();
            err.stderrText = errText.trimmed();
            err.timestamp = nowIsoStamp();
            emit aurSearchFinished({}, err);
            return;
        }

        emit aurSearchFinished(parsePamacSearchOutput(outText, true), {});
    });

    proc->setChildProcessModifier([]() { ::setsid(); });
    proc->start(pamacBin, args);
}

void PkgCatalogManager::cancelAurSearch()
{
    if (m_aurProc)
    {
        QProcess* p = m_aurProc;
        m_aurProc = nullptr;
        p->kill();
        p->waitForFinished(1000);
        p->deleteLater();
    }
}

void PkgCatalogManager::installApp(const CatalogApp& app, PkgSource chosenSource)
{
    if (isBusy())
    {
        return;
    }
    m_opQueue.clear();

    const QString pamacBin = findTrustedSystemBinary(QStringLiteral("pamac"));
    const QString pkexecBin = findTrustedSystemBinary(QStringLiteral("pkexec"));
    const QString pacmanBin = findTrustedSystemBinary(QStringLiteral("pacman"));
    const QString flatpakBin = findTrustedSystemBinary(QStringLiteral("flatpak"));
    const bool hasPamac = !pamacBin.isEmpty();

    if (chosenSource == PkgSource::Flatpak)
    {
        if (flatpakBin.isEmpty() || !isValidFlatpakAppId(app.flatpakId))
        {
            PkgErrorInfo err;
            err.failed = true;
            err.title = flatpakBin.isEmpty()
                            ? QStringLiteral("Flatpak is not installed.")
                            : QStringLiteral("Invalid Flatpak ID for %1").arg(app.name);
            err.exitCode = -1;
            err.timestamp = nowIsoStamp();
            emit operationFinished(false, err);
            return;
        }
        const bool isArtcraftRemote = (app.flatpakOrigin == QLatin1String("artcraft-oci") || app.isArtcraft);
        const QString scope = isArtcraftRemote ? QStringLiteral("--user") : detectPreferredFlathubScope();
        const QString remote = isArtcraftRemote ? QStringLiteral("artcraft-oci")
                             : app.flatpakOrigin.isEmpty() ? QStringLiteral("flathub")
                                                           : app.flatpakOrigin;
        if (!isValidFlatpakRemote(remote))
        {
            PkgErrorInfo err;
            err.failed = true;
            err.title = QStringLiteral("Invalid Flatpak remote for %1").arg(app.name);
            err.exitCode = -1;
            err.timestamp = nowIsoStamp();
            emit operationFinished(false, err);
            return;
        }
        if (isArtcraftRemote)
        {
            m_opQueue.append(PendingStep{
                QStringLiteral("Configuring ArtCraft OCI Flatpak remote\u2026"),
                flatpakBin,
                {QStringLiteral("remote-add"), QStringLiteral("--user"), QStringLiteral("--if-not-exists"),
                    QStringLiteral("artcraft-oci"), QStringLiteral("https://getartcraft.com/artcraft-oci.flatpakrepo")},
                false,
            });
        }
        m_opQueue.append(PendingStep{
            QStringLiteral("Installing %1 (Flatpak)\u2026").arg(app.name),
            flatpakBin,
            {QStringLiteral("install"), scope, QStringLiteral("--noninteractive"), QStringLiteral("-y"),
                QStringLiteral("--"), remote, app.flatpakId},
            true,
        });
        runNextOpStep();
        return;
    }

    if (chosenSource == PkgSource::Aur)
    {
        if (!isValidPkgName(app.aurPkgName) || !hasPamac)
        {
            PkgErrorInfo err;
            err.failed = true;
            err.title = QStringLiteral("Cannot build AUR package %1").arg(app.name);
            err.exitCode = -1;
            err.stderrText = hasPamac ? QStringLiteral("Invalid or empty AUR package name.")
                                      : QStringLiteral("pamac is required to build AUR packages.");
            err.timestamp = nowIsoStamp();
            emit operationFinished(false, err);
            return;
        }
        startProcessOperation(QStringLiteral("Building %1 (AUR)\u2026").arg(app.name),
            pamacBin,
            {QStringLiteral("build"), QStringLiteral("--no-confirm"), app.aurPkgName});
        return;
    }

    // Repo install
    if (!isValidPkgName(app.repoPkgName))
    {
        PkgErrorInfo err;
        err.failed = true;
        err.title = QStringLiteral("Invalid or missing package name for %1").arg(app.name);
        err.exitCode = -1;
        err.timestamp = nowIsoStamp();
        emit operationFinished(false, err);
        return;
    }
    if (hasPamac)
    {
        startProcessOperation(QStringLiteral("Installing %1\u2026").arg(app.name),
            pamacBin,
            {QStringLiteral("install"), QStringLiteral("--no-confirm"), QStringLiteral("--no-upgrade"),
                app.repoPkgName});
    }
    else if (!pkexecBin.isEmpty() && !pacmanBin.isEmpty())
    {
        startProcessOperation(QStringLiteral("Installing %1\u2026").arg(app.name),
            pkexecBin,
            {pacmanBin, QStringLiteral("-S"), QStringLiteral("--noconfirm"), QStringLiteral("--"), app.repoPkgName});
    }
    else
    {
        PkgErrorInfo err;
        err.failed = true;
        err.title = QStringLiteral("No supported package manager found.");
        err.exitCode = -1;
        err.timestamp = nowIsoStamp();
        emit operationFinished(false, err);
    }
}

void PkgCatalogManager::removeApp(const CatalogApp& app, PkgSource chosenSource)
{
    if (isBusy())
    {
        return;
    }
    m_opQueue.clear();

    const QString pamacBin = findTrustedSystemBinary(QStringLiteral("pamac"));
    const QString pkexecBin = findTrustedSystemBinary(QStringLiteral("pkexec"));
    const QString pacmanBin = findTrustedSystemBinary(QStringLiteral("pacman"));
    const QString flatpakBin = findTrustedSystemBinary(QStringLiteral("flatpak"));
    const bool hasPamac = !pamacBin.isEmpty();

    if (chosenSource == PkgSource::Flatpak)
    {
        if (flatpakBin.isEmpty() || !isValidFlatpakAppId(app.flatpakId))
        {
            PkgErrorInfo err;
            err.failed = true;
            err.title = flatpakBin.isEmpty()
                            ? QStringLiteral("Flatpak is not installed.")
                            : QStringLiteral("Invalid Flatpak ID for %1").arg(app.name);
            err.exitCode = -1;
            err.timestamp = nowIsoStamp();
            emit operationFinished(false, err);
            return;
        }
        const bool isUser = app.flatpakIsUser || app.flatpakOrigin == QLatin1String("artcraft-oci") || app.isArtcraft;
        const QString scope = isUser ? QStringLiteral("--user") : QStringLiteral("--system");
        m_opQueue.append(PendingStep{
            QStringLiteral("Removing %1 (Flatpak)\u2026").arg(app.name),
            flatpakBin,
            {QStringLiteral("uninstall"), scope, QStringLiteral("--noninteractive"), QStringLiteral("-y"),
                QStringLiteral("--"), app.flatpakId},
            true,
        });
        runNextOpStep();
        return;
    }

    const QString pkg = (chosenSource == PkgSource::Aur && !app.aurPkgName.isEmpty()) ? app.aurPkgName : app.repoPkgName;
    if (!isValidPkgName(pkg))
    {
        PkgErrorInfo err;
        err.failed = true;
        err.title = QStringLiteral("Invalid or missing package name to remove %1").arg(app.name);
        err.exitCode = -1;
        err.timestamp = nowIsoStamp();
        emit operationFinished(false, err);
        return;
    }
    if (hasPamac)
    {
        startProcessOperation(QStringLiteral("Removing %1\u2026").arg(app.name),
            pamacBin,
            {QStringLiteral("remove"), QStringLiteral("--no-confirm"), pkg});
    }
    else if (!pkexecBin.isEmpty() && !pacmanBin.isEmpty())
    {
        startProcessOperation(QStringLiteral("Removing %1\u2026").arg(app.name),
            pkexecBin,
            {pacmanBin, QStringLiteral("-Rs"), QStringLiteral("--noconfirm"), QStringLiteral("--"), pkg});
    }
    else
    {
        PkgErrorInfo err;
        err.failed = true;
        err.title = QStringLiteral("No supported package manager found.");
        err.exitCode = -1;
        err.timestamp = nowIsoStamp();
        emit operationFinished(false, err);
    }
}

bool PkgCatalogManager::launchApp(const CatalogApp& app, PkgSource preferredSource, PkgErrorInfo* outError)
{
    if (preferredSource == PkgSource::Flatpak && app.installedFlatpak && !app.flatpakId.isEmpty())
    {
        const QString flatpakBin = findTrustedSystemBinary(QStringLiteral("flatpak"));
        if (!flatpakBin.isEmpty() && isValidFlatpakAppId(app.flatpakId) &&
            QProcess::startDetached(flatpakBin, {QStringLiteral("run"), QStringLiteral("--"), app.flatpakId}))
        {
            return true;
        }
        if (outError)
        {
            outError->failed = true;
            outError->title = QStringLiteral("Failed to launch %1").arg(app.name);
            outError->command = QStringLiteral("flatpak run -- ") + app.flatpakId;
            outError->exitCode = -1;
            outError->stderrText = isValidFlatpakAppId(app.flatpakId)
                                       ? QStringLiteral("Could not start flatpak process.")
                                       : QStringLiteral("Invalid Flatpak application ID.");
            outError->timestamp = nowIsoStamp();
        }
        return false;
    }

    if (!app.launchable.isEmpty())
    {
        const QString gtkLaunchBin = findTrustedSystemBinary(QStringLiteral("gtk-launch"));
        if (!gtkLaunchBin.isEmpty() && isValidDesktopLaunchable(app.launchable) &&
            QProcess::startDetached(gtkLaunchBin, {QStringLiteral("--"), app.launchable}))
        {
            return true;
        }
        if (outError)
        {
            outError->failed = true;
            outError->title = QStringLiteral("Failed to launch %1").arg(app.name);
            outError->command = QStringLiteral("gtk-launch -- ") + app.launchable;
            outError->exitCode = -1;
            outError->stderrText = isValidDesktopLaunchable(app.launchable)
                                       ? QStringLiteral("Could not launch desktop entry '%1'.").arg(app.launchable)
                                       : QStringLiteral("Invalid desktop entry identifier.");
            outError->timestamp = nowIsoStamp();
        }
        return false;
    }

    if (app.installedFlatpak && !app.flatpakId.isEmpty())
    {
        return launchApp(app, PkgSource::Flatpak, outError);
    }

    if (outError)
    {
        outError->failed = true;
        outError->title = QStringLiteral("No launcher available for %1").arg(app.name);
        outError->exitCode = -1;
        outError->stderrText = QStringLiteral("This package does not declare a desktop entry to launch.");
        outError->timestamp = nowIsoStamp();
    }
    return false;
}

void PkgCatalogManager::runNextOpStep()
{
    if (m_opQueue.isEmpty())
    {
        emit operationProgress(QStringLiteral("Refreshing installed apps\u2026"), 100);
        refreshInstalledStateAsync();
        emit operationFinished(true, {});
        return;
    }
    const PendingStep step = m_opQueue.takeFirst();
    m_opCurrentRefreshOnSuccess = step.refreshOnSuccess;
    startProcessOperation(step.title, step.program, step.args);
}

void PkgCatalogManager::startProcessOperation(const QString& title, const QString& program, const QStringList& args)
{
    auto* proc = new QProcess(this);
    m_opProc = proc;
    m_opCancelled = false;
    m_opTitle = title;
    m_opCmd = formatCommandLine(program, args);
    m_opStdout.clear();
    m_opStderr.clear();

    emit operationStarted(title);
    emit operationProgress(title, -1);
    emit operationOutput(QStringLiteral("$ ") + m_opCmd, false);

    connect(proc, &QProcess::readyReadStandardOutput, this, [this, proc]() {
        const QByteArray chunk = proc->readAllStandardOutput();
        appendCapped(m_opStdout, chunk, kMaxCapturedProcBytes);
        const QString text = QString::fromUtf8(chunk);
        for (const QString& line : text.split(QRegularExpression(QStringLiteral("[\r\n]+")), Qt::SkipEmptyParts))
        {
            emit operationOutput(line, false);
            parseOperationProgress(line);
        }
    });
    connect(proc, &QProcess::readyReadStandardError, this, [this, proc]() {
        const QByteArray chunk = proc->readAllStandardError();
        appendCapped(m_opStderr, chunk, kMaxCapturedProcBytes);
        const QString text = QString::fromUtf8(chunk);
        for (const QString& line : text.split(QRegularExpression(QStringLiteral("[\r\n]+")), Qt::SkipEmptyParts))
        {
            emit operationOutput(line, true);
            parseOperationProgress(line);
        }
    });
    connect(proc, &QProcess::errorOccurred, this, [this, proc](QProcess::ProcessError pe) {
        if (pe == QProcess::FailedToStart && m_opProc == proc)
        {
            m_opQueue.clear();
            PkgErrorInfo err;
            err.failed = true;
            err.title = m_opTitle + QStringLiteral(" failed to start");
            err.command = m_opCmd;
            err.exitCode = -1;
            err.stderrText = proc->errorString();
            err.timestamp = nowIsoStamp();
            m_opProc = nullptr;
            proc->deleteLater();
            emit operationFinished(false, err);
        }
    });
    connect(proc, &QProcess::finished, this, [this, proc](int exitCode, QProcess::ExitStatus status) {
        appendCapped(m_opStdout, proc->readAllStandardOutput(), kMaxCapturedProcBytes);
        appendCapped(m_opStderr, proc->readAllStandardError(), kMaxCapturedProcBytes);

        const bool cancelled = m_opCancelled;
        const QString title = m_opTitle;
        const QString cmd = m_opCmd;
        const QString outStr = QString::fromUtf8(m_opStdout).trimmed();
        const QString errStr = QString::fromUtf8(m_opStderr).trimmed();
        m_opProc = nullptr;
        proc->deleteLater();

        if (cancelled)
        {
            m_opQueue.clear();
            PkgErrorInfo err;
            err.failed = true;
            err.title = QStringLiteral("Operation cancelled");
            err.command = cmd;
            err.exitCode = exitCode;
            err.stdoutText = outStr;
            err.stderrText = errStr.isEmpty() ? QStringLiteral("Cancelled by user.") : errStr;
            err.timestamp = nowIsoStamp();
            emit operationFinished(false, err);
            return;
        }
        if (status != QProcess::NormalExit || exitCode != 0)
        {
            m_opQueue.clear();
            PkgErrorInfo err;
            err.failed = true;
            err.title = QStringLiteral("%1 failed").arg(title);
            err.command = cmd;
            err.exitCode = exitCode;
            err.stdoutText = outStr;
            err.stderrText = errStr;
            err.timestamp = nowIsoStamp();
            emit operationFinished(false, err);
            return;
        }

        if (!m_opQueue.isEmpty())
        {
            runNextOpStep();
            return;
        }

        emit operationProgress(QStringLiteral("Refreshing installed apps\u2026"), 100);
        refreshInstalledStateAsync();
        emit operationFinished(true, {});
    });

    proc->setChildProcessModifier([]() { ::setsid(); });
    proc->start(program, args);
}

void PkgCatalogManager::parseOperationProgress(const QString& line)
{
    static const QRegularExpression pctRe(QStringLiteral("(\\d{1,3})%"));
    const auto m = pctRe.match(line);
    if (m.hasMatch())
    {
        const int pct = qBound(0, m.captured(1).toInt(), 100);
        emit operationProgress(line.left(72), pct);
    }
}

void PkgCatalogManager::cancelOperation()
{
    if (m_opProc)
    {
        m_opCancelled = true;
        m_opProc->terminate();
    }
}

} // namespace PkgBackend
