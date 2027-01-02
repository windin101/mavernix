#include "file-kind.hpp"

#include "file-moment.hpp"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMimeDatabase>
#include <QMimeType>

namespace
{
QString format_size(qint64 bytes)
{
    if (bytes < 0)
    {
        return QStringLiteral("—");
    }
    if (bytes < 1024)
    {
        return QStringLiteral("%1 B").arg(bytes);
    }
    const double kb = bytes / 1024.0;
    if (kb < 1024.0)
    {
        return QStringLiteral("%1 KB").arg(kb, 0, 'f', kb < 10.0 ? 1 : 0);
    }
    const double mb = kb / 1024.0;
    if (mb < 1024.0)
    {
        return QStringLiteral("%1 MB").arg(mb, 0, 'f', mb < 10.0 ? 1 : 0);
    }
    const double gb = mb / 1024.0;
    return QStringLiteral("%1 GB").arg(gb, 0, 'f', 2);
}

bool is_text_mime(const QMimeType& kind)
{
    const QString name = kind.name();
    if (name.startsWith(QLatin1String("text/")))
    {
        return true;
    }
    return kind.inherits(QStringLiteral("text/plain"))
        || name == QLatin1String("application/json")
        || name == QLatin1String("application/toml")
        || name == QLatin1String("application/xml")
        || name == QLatin1String("application/javascript")
        || name == QLatin1String("application/x-shellscript")
        || name == QLatin1String("application/x-yaml")
        || name == QLatin1String("application/x-python");
}

bool is_image_suffix(const QString& suffix)
{
    static const QStringList suffixes = {
        QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"),
        QStringLiteral("webp"), QStringLiteral("svg"), QStringLiteral("gif"),
        QStringLiteral("bmp"),
    };
    return suffixes.contains(suffix.toLower());
}
} // namespace

FileKind::FileKind(QObject* parent) : QObject(parent) {}

QVariantMap FileKind::iconsFor(const QString& path) const
{
    // By name alone: quick, and enough for an icon.
    static const QMimeDatabase kinds;
    const QMimeType kind = kinds.mimeTypeForFile(QFileInfo(path).fileName(), QMimeDatabase::MatchExtension);

    return QVariantMap{
        {QStringLiteral("icon"), kind.iconName()},
        {QStringLiteral("genericIcon"), kind.genericIconName()},
    };
}

bool FileKind::isFolder(const QString& path) const
{
    return QFileInfo(path).isDir();
}

double FileKind::momentOf(const QString& path, const QString& order) const
{
    const QFileInfo file(path);
    if (!file.exists())
    {
        return 0;
    }
    return static_cast<double>(moment_for(file, order).toMSecsSinceEpoch());
}

QVariantMap FileKind::filePreview(const QString& path) const
{
    QString cleanPath = path;
    while (cleanPath.size() > 1 && cleanPath.endsWith(QLatin1Char('/')))
    {
        cleanPath.chop(1);
    }
    const QFileInfo info(cleanPath);
    if (!info.exists())
    {
        return QVariantMap{{QStringLiteral("exists"), false}};
    }

    static const QMimeDatabase kinds;
    const bool isDir = info.isDir();
    const QMimeType mime = isDir ? kinds.mimeTypeForName(QStringLiteral("inode/directory"))
                                 : kinds.mimeTypeForFile(info, QMimeDatabase::MatchExtension);
    const bool isImage = !isDir && is_image_suffix(info.suffix());

    int childCount = 0;
    if (isDir)
    {
        const QDir dir(cleanPath);
        const QStringList entries = dir.entryList(QDir::NoDotAndDotDot | QDir::AllEntries);
        childCount = qMin(500, static_cast<int>(entries.size()));
    }

    QString snippet;
    if (!isDir && !isImage && is_text_mime(mime))
    {
        QFile file(cleanPath);
        if (file.open(QIODevice::ReadOnly))
        {
            const QByteArray raw = file.read(1800);
            if (!raw.contains('\0'))
            {
                const QString decoded = QString::fromUtf8(raw);
                const QStringList lines = decoded.split(QLatin1Char('\n'));
                snippet = lines.mid(0, 24).join(QLatin1Char('\n')).trimmed();
            }
        }
    }

    const QString modifiedText = info.lastModified().toString(QStringLiteral("d MMM yyyy, HH:mm"));
    const QString sizeText = isDir
        ? (childCount >= 500 ? QStringLiteral("500+ items") : QStringLiteral("%1 items").arg(childCount))
        : format_size(info.size());

    return QVariantMap{
        {QStringLiteral("exists"), true},
        {QStringLiteral("isDir"), isDir},
        {QStringLiteral("name"), info.fileName().isEmpty() ? cleanPath : info.fileName()},
        {QStringLiteral("path"), info.absoluteFilePath()},
        {QStringLiteral("parentDir"), info.absolutePath()},
        {QStringLiteral("sizeBytes"), info.size()},
        {QStringLiteral("sizeText"), sizeText},
        {QStringLiteral("modifiedText"), modifiedText},
        {QStringLiteral("mimeType"), mime.comment().isEmpty() ? mime.name() : mime.comment()},
        {QStringLiteral("isImage"), isImage},
        {QStringLiteral("textSnippet"), snippet},
        {QStringLiteral("childCount"), childCount},
    };
}
