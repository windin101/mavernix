#include "desktop-file-ops.hpp"

#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMimeData>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>

#include <errno.h>
#include <sys/stat.h>
#include <sys/xattr.h>

namespace
{

constexpr const char* kXattrTagsKey = "user.xdg.tags";
constexpr qint64 kMaxTagsJsonBytes = 4LL * 1024 * 1024;
constexpr ssize_t kMaxXattrBytes = 64 * 1024;

QString sanitizeTagName(const QString& raw)
{
    QString out;
    out.reserve(raw.size());
    for (const QChar ch : raw)
    {
        if (ch == QLatin1Char(',') || ch.unicode() < 0x20 || ch.unicode() == 0x7F)
        {
            continue;
        }
        out.append(ch);
    }
    return out.trimmed();
}

QJsonObject readJsonRoot(const QString& jsonPath)
{
    QFile file(jsonPath);
    if (!file.open(QIODevice::ReadOnly) || file.size() > kMaxTagsJsonBytes)
    {
        return {};
    }
    const QJsonDocument doc = QJsonDocument::fromJson(file.read(kMaxTagsJsonBytes));
    return doc.isObject() ? doc.object() : QJsonObject{};
}

bool writeJsonRootAtomic(const QString& jsonPath, const QJsonObject& root)
{
    const QString parentDir = QFileInfo(jsonPath).absolutePath();
    QDir().mkpath(parentDir);
    if (parentDir.endsWith(QStringLiteral("/mavernix")))
    {
        ::chmod(QFile::encodeName(parentDir).constData(), 0700);
    }
    QSaveFile file(jsonPath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        return false;
    }
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    if (!file.commit())
    {
        return false;
    }
    ::chmod(QFile::encodeName(jsonPath).constData(), 0600);
    return true;
}

QStringList readTagsXattr(const QString& path)
{
    const QByteArray enc = QFile::encodeName(path);
    const ssize_t needed = ::lgetxattr(enc.constData(), kXattrTagsKey, nullptr, 0);
    if (needed <= 0 || needed > kMaxXattrBytes)
    {
        return {};
    }
    QByteArray buf(static_cast<int>(needed), '\0');
    const ssize_t n = ::lgetxattr(enc.constData(), kXattrTagsKey, buf.data(), static_cast<size_t>(buf.size()));
    if (n <= 0)
    {
        return {};
    }
    buf.truncate(static_cast<int>(n));
    QStringList out;
    for (const QString& part : QString::fromUtf8(buf).split(QLatin1Char(','), Qt::SkipEmptyParts))
    {
        const QString t = sanitizeTagName(part);
        if (!t.isEmpty() && !out.contains(t))
        {
            out.append(t);
        }
    }
    return out;
}

void writeTagsXattrBestEffort(const QString& path, const QStringList& tags)
{
    const QByteArray enc = QFile::encodeName(path);
    if (tags.isEmpty())
    {
        ::lremovexattr(enc.constData(), kXattrTagsKey);
        return;
    }
    const QByteArray val = tags.join(QLatin1Char(',')).toUtf8();
    if (val.size() <= kMaxXattrBytes)
    {
        ::lsetxattr(enc.constData(), kXattrTagsKey, val.constData(), static_cast<size_t>(val.size()), 0);
    }
}

QStringList tagsFromJsonObj(const QJsonObject& root, const QString& cleanedPath)
{
    QStringList out;
    const QJsonValue v = root.value(cleanedPath);
    if (v.isArray())
    {
        for (const QJsonValue& item : v.toArray())
        {
            const QString t = sanitizeTagName(item.toString());
            if (!t.isEmpty() && !out.contains(t))
            {
                out.append(t);
            }
        }
    }
    return out;
}

} // namespace

DesktopFileOps::DesktopFileOps(QObject* parent) : QObject(parent)
{
    const QString cfg = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
    m_tagsJsonPath = QDir(cfg).filePath(QStringLiteral("mavernix/finder-tags.json"));
}

QStringList DesktopFileOps::tagsForPath(const QString& path) const
{
    const QString cleaned = QDir::cleanPath(path);
    const QJsonObject root = readJsonRoot(m_tagsJsonPath);
    QStringList tags = tagsFromJsonObj(root, cleaned);
    for (const QString& xt : readTagsXattr(cleaned))
    {
        if (!tags.contains(xt))
        {
            tags.append(xt);
        }
    }
    return tags;
}

bool DesktopFileOps::toggleTag(const QStringList& paths, const QString& tagName)
{
    const QString cleanTag = sanitizeTagName(tagName);
    if (paths.isEmpty() || cleanTag.isEmpty())
    {
        return false;
    }

    QJsonObject root = readJsonRoot(m_tagsJsonPath);
    bool allHave = true;
    for (const QString& raw : paths)
    {
        const QString cleaned = QDir::cleanPath(raw);
        QStringList cur = tagsFromJsonObj(root, cleaned);
        for (const QString& xt : readTagsXattr(cleaned))
        {
            if (!cur.contains(xt))
            {
                cur.append(xt);
            }
        }
        if (!cur.contains(cleanTag, Qt::CaseInsensitive))
        {
            allHave = false;
            break;
        }
    }

    for (const QString& raw : paths)
    {
        const QString cleaned = QDir::cleanPath(raw);
        QStringList cur = tagsFromJsonObj(root, cleaned);
        for (const QString& xt : readTagsXattr(cleaned))
        {
            if (!cur.contains(xt))
            {
                cur.append(xt);
            }
        }
        if (allHave)
        {
            QStringList next;
            for (const QString& t : cur)
            {
                if (t.compare(cleanTag, Qt::CaseInsensitive) != 0)
                {
                    next.append(t);
                }
            }
            cur = next;
        }
        else if (!cur.contains(cleanTag, Qt::CaseInsensitive))
        {
            cur.append(cleanTag);
        }

        if (cur.isEmpty())
        {
            root.remove(cleaned);
        }
        else
        {
            QJsonArray arr;
            for (const QString& t : cur)
            {
                arr.append(t);
            }
            root.insert(cleaned, arr);
        }
        writeTagsXattrBestEffort(cleaned, cur);
    }

    const bool ok = writeJsonRootAtomic(m_tagsJsonPath, root);
    if (ok)
    {
        emit tagsChanged();
    }
    return ok;
}

void DesktopFileOps::copyPathsToClipboard(const QStringList& paths)
{
    if (paths.isEmpty())
    {
        return;
    }
    auto* mime = new QMimeData();
    QList<QUrl> urls;
    for (const QString& p : paths)
    {
        urls.append(QUrl::fromLocalFile(p));
    }
    mime->setUrls(urls);
    mime->setText(paths.join(QLatin1Char('\n')));
    if (QClipboard* cb = QGuiApplication::clipboard())
    {
        cb->setMimeData(mime);
    }
    else
    {
        delete mime;
    }
}

QStringList DesktopFileOps::clipboardFilePaths() const
{
    QStringList out;
    const QClipboard* cb = QGuiApplication::clipboard();
    if (!cb || !cb->mimeData() || !cb->mimeData()->hasUrls())
    {
        return out;
    }
    for (const QUrl& url : cb->mimeData()->urls())
    {
        if (url.isLocalFile())
        {
            const QString local = url.toLocalFile();
            if (!local.isEmpty() && QFileInfo::exists(local))
            {
                out.append(local);
            }
        }
    }
    return out;
}

void DesktopFileOps::pasteClipboardTo(const QString& targetDir)
{
    const QStringList files = clipboardFilePaths();
    if (files.isEmpty() || targetDir.isEmpty())
    {
        return;
    }
    QStringList args = {QStringLiteral("copy-into"), targetDir};
    args.append(files);
    QProcess::startDetached(QStringLiteral("mavernix-file-action"), args);
}
