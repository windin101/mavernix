#include "finder-tags.hpp"
#include "finder-thumbs.hpp"

#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMouseEvent>
#include <QPainter>
#include <QSaveFile>
#include <QStandardPaths>

#include <errno.h>
#include <sys/stat.h>
#include <sys/xattr.h>

namespace
{

constexpr const char* kXattrTagsKey = "user.xdg.tags";
constexpr const char* kDefinitionsKey = "_definitions";
constexpr const char* kFavoritesKey = "_favorites";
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
    if (!file.open(QIODevice::ReadOnly))
    {
        return {};
    }
    if (file.size() > kMaxTagsJsonBytes)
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

void ensureTagVisibleInDefinitions(const QString& jsonPath, const QString& tagName)
{
    const QString trimmed = tagName.trimmed();
    if (trimmed.isEmpty())
    {
        return;
    }
    QVector<FinderTagDef> defs = loadTagDefinitions(jsonPath);
    bool changed = false;
    bool found = false;
    for (FinderTagDef& d : defs)
    {
        if (d.name.compare(trimmed, Qt::CaseInsensitive) == 0)
        {
            found = true;
            if (!d.visibleInSidebar)
            {
                d.visibleInSidebar = true;
                changed = true;
            }
            break;
        }
    }
    if (!found)
    {
        FinderTagDef added;
        added.name = trimmed;
        added.color = finderTagColor(trimmed);
        added.hasColor = false;
        added.visibleInSidebar = true;
        defs.append(added);
        changed = true;
    }
    if (changed)
    {
        saveTagDefinitions(jsonPath, defs);
    }
}

bool isIgnorableXattrError(int err)
{
    return err == ENOTSUP || err == EOPNOTSUPP || err == EACCES || err == EROFS || err == EPERM || err == ENODATA;
}

QStringList readTagsXattr(const QString& path)
{
    if (!isThumbnailEligiblePath(path))
    {
        return {};
    }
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
    const QString raw = QString::fromUtf8(buf);
    QStringList out;
    for (const QString& part : raw.split(QLatin1Char(','), Qt::SkipEmptyParts))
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
    if (!isThumbnailEligiblePath(path))
    {
        return;
    }
    QStringList cleanTags;
    for (const QString& raw : tags)
    {
        const QString t = sanitizeTagName(raw);
        if (!t.isEmpty() && !cleanTags.contains(t))
        {
            cleanTags.append(t);
        }
    }
    const QByteArray enc = QFile::encodeName(path);
    if (cleanTags.isEmpty())
    {
        if (::lremovexattr(enc.constData(), kXattrTagsKey) != 0)
        {
            Q_UNUSED(isIgnorableXattrError(errno));
        }
        return;
    }
    const QByteArray val = cleanTags.join(QLatin1Char(',')).toUtf8();
    if (val.size() > kMaxXattrBytes)
    {
        return;
    }
    if (::lsetxattr(enc.constData(), kXattrTagsKey, val.constData(), static_cast<size_t>(val.size()), 0) != 0)
    {
        Q_UNUSED(isIgnorableXattrError(errno));
    }
}

} // namespace

const QVector<FinderTagDef>& finderTagPalette()
{
    static const QVector<FinderTagDef> kPalette = {
        {QStringLiteral("Red"),    QColor(0xff, 0x3b, 0x30), true, true},
        {QStringLiteral("Orange"), QColor(0xff, 0x95, 0x00), true, true},
        {QStringLiteral("Yellow"), QColor(0xff, 0xcc, 0x00), true, true},
        {QStringLiteral("Green"),  QColor(0x34, 0xc7, 0x59), true, true},
        {QStringLiteral("Blue"),   QColor(0x00, 0x7a, 0xff), true, true},
        {QStringLiteral("Purple"), QColor(0xaf, 0x52, 0xde), true, true},
        {QStringLiteral("Grey"),   QColor(0x8e, 0x8e, 0x93), true, true},
    };
    return kPalette;
}

QColor finderTagColor(const QString& tagName)
{
    for (const FinderTagDef& def : finderTagPalette())
    {
        if (def.name.compare(tagName, Qt::CaseInsensitive) == 0)
        {
            return def.color;
        }
    }
    return QColor(0x8e, 0x8e, 0x93);
}

QColor finderTagColorForDefs(const QString& tagName,
                             const QVector<FinderTagDef>& defs,
                             bool* hasColorOut)
{
    for (const FinderTagDef& def : defs)
    {
        if (def.name.compare(tagName, Qt::CaseInsensitive) == 0)
        {
            if (hasColorOut) *hasColorOut = def.hasColor;
            return def.color;
        }
    }
    if (hasColorOut) *hasColorOut = true;
    return finderTagColor(tagName);
}

QVector<FinderTagDef> loadTagDefinitions(const QString& jsonPath)
{
    const QJsonObject root = readJsonRoot(jsonPath);
    const QJsonArray arr = root.value(QLatin1String(kDefinitionsKey)).toArray();
    if (arr.isEmpty())
    {
        return finderTagPalette();
    }
    QVector<FinderTagDef> defs;
    for (const QJsonValue& v : arr)
    {
        const QJsonObject obj = v.toObject();
        const QString name = obj.value(QStringLiteral("name")).toString().trimmed();
        if (name.isEmpty())
        {
            continue;
        }
        FinderTagDef d;
        d.name = name;
        const QColor c(obj.value(QStringLiteral("color")).toString());
        d.color = c.isValid() ? c : finderTagColor(name);
        d.hasColor = obj.value(QStringLiteral("has_color")).toBool(true);
        d.visibleInSidebar = obj.value(QStringLiteral("visible_in_sidebar")).toBool(true);
        defs.append(d);
    }
    return defs.isEmpty() ? finderTagPalette() : defs;
}

bool saveTagDefinitions(const QString& jsonPath, const QVector<FinderTagDef>& defs)
{
    QJsonObject root = readJsonRoot(jsonPath);
    QJsonArray arr;
    for (const FinderTagDef& d : defs)
    {
        const QString cleanName = sanitizeTagName(d.name);
        if (cleanName.isEmpty())
        {
            continue;
        }
        QJsonObject obj;
        obj.insert(QStringLiteral("name"), cleanName);
        obj.insert(QStringLiteral("color"), d.color.name(QColor::HexRgb));
        obj.insert(QStringLiteral("has_color"), d.hasColor);
        obj.insert(QStringLiteral("visible_in_sidebar"), d.visibleInSidebar);
        arr.append(obj);
    }
    root.insert(QLatin1String(kDefinitionsKey), arr);
    return writeJsonRootAtomic(jsonPath, root);
}

QStringList loadFavoriteTagNames(const QString& jsonPath)
{
    const QJsonObject root = readJsonRoot(jsonPath);
    if (!root.contains(QLatin1String(kFavoritesKey)))
    {
        QStringList defaults;
        for (const FinderTagDef& d : finderTagPalette())
        {
            defaults.append(d.name);
        }
        return defaults;
    }
    QStringList out;
    const QJsonArray arr = root.value(QLatin1String(kFavoritesKey)).toArray();
    for (const QJsonValue& v : arr)
    {
        const QString name = v.toString().trimmed();
        if (!name.isEmpty() && !out.contains(name, Qt::CaseInsensitive) && out.size() < 7)
        {
            out.append(name);
        }
    }
    return out;
}

bool saveFavoriteTagNames(const QString& jsonPath, const QStringList& names)
{
    QJsonObject root = readJsonRoot(jsonPath);
    QJsonArray arr;
    QStringList seen;
    for (const QString& raw : names)
    {
        const QString name = raw.trimmed();
        if (!name.isEmpty() && !seen.contains(name, Qt::CaseInsensitive) && arr.size() < 7)
        {
            seen.append(name);
            arr.append(name);
        }
    }
    root.insert(QLatin1String(kFavoritesKey), arr);
    return writeJsonRootAtomic(jsonPath, root);
}

QVector<FinderTagDef> resolveFavoriteTagDefs(const QString& jsonPath)
{
    const QVector<FinderTagDef> defs = loadTagDefinitions(jsonPath);
    const QStringList favNames = loadFavoriteTagNames(jsonPath);
    QVector<FinderTagDef> out;
    for (const QString& name : favNames)
    {
        for (const FinderTagDef& d : defs)
        {
            if (d.name.compare(name, Qt::CaseInsensitive) == 0)
            {
                out.append(d);
                break;
            }
        }
    }
    return out;
}

QString finderTagsJsonPath()
{
    const QString cfg = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
    return QDir(cfg.isEmpty() ? QDir::homePath() + QStringLiteral("/.config") : cfg)
        .filePath(QStringLiteral("mavernix/finder-tags.json"));
}

QMap<QString, QStringList> loadAllTags(const QString& jsonPath)
{
    QMap<QString, QStringList> out;
    const QJsonObject root = readJsonRoot(jsonPath);
    for (auto it = root.cbegin(); it != root.cend(); ++it)
    {
        if (it.key() == QLatin1String(kDefinitionsKey) || it.key() == QLatin1String(kFavoritesKey))
        {
            continue;
        }
        const QString key = QDir::cleanPath(it.key());
        QStringList tags;
        for (const QJsonValue& v : it.value().toArray())
        {
            const QString t = v.toString().trimmed();
            if (!t.isEmpty() && !tags.contains(t))
            {
                tags.append(t);
            }
        }
        if (!key.isEmpty() && !tags.isEmpty())
        {
            out.insert(key, tags);
        }
    }
    return out;
}

bool saveAllTags(const QString& jsonPath, const QMap<QString, QStringList>& map)
{
    const QJsonObject existing = readJsonRoot(jsonPath);
    QJsonObject root;
    if (existing.contains(QLatin1String(kDefinitionsKey)))
    {
        root.insert(QLatin1String(kDefinitionsKey), existing.value(QLatin1String(kDefinitionsKey)));
    }
    if (existing.contains(QLatin1String(kFavoritesKey)))
    {
        root.insert(QLatin1String(kFavoritesKey), existing.value(QLatin1String(kFavoritesKey)));
    }
    for (auto it = map.cbegin(); it != map.cend(); ++it)
    {
        if (it.value().isEmpty())
        {
            continue;
        }
        QJsonArray arr;
        for (const QString& t : it.value())
        {
            arr.append(t);
        }
        root.insert(QDir::cleanPath(it.key()), arr);
    }
    return writeJsonRootAtomic(jsonPath, root);
}

QStringList tagsForPath(const QString& path, const QMap<QString, QStringList>& index)
{
    const QString cleaned = QDir::cleanPath(path);
    auto it = index.find(cleaned);
    if (it != index.end())
    {
        return it.value();
    }
    return readTagsXattr(cleaned);
}

bool toggleTagForPaths(const QString& jsonPath,
                       const QStringList& paths,
                       const QString& tagName,
                       bool* nowAddedOut)
{
    const QString tag = sanitizeTagName(tagName);
    if (paths.isEmpty() || tag.isEmpty())
    {
        return false;
    }
    QMap<QString, QStringList> map = loadAllTags(jsonPath);

    bool allHave = true;
    for (const QString& raw : paths)
    {
        const QString p = QDir::cleanPath(raw);
        if (!tagsForPath(p, map).contains(tag, Qt::CaseInsensitive))
        {
            allHave = false;
            break;
        }
    }

    const bool adding = !allHave;
    for (const QString& raw : paths)
    {
        const QString p = QDir::cleanPath(raw);
        QStringList cur = tagsForPath(p, map);
        cur.removeAll(tag);
        if (adding)
        {
            cur.append(tag);
        }
        if (cur.isEmpty())
        {
            map.remove(p);
        }
        else
        {
            map.insert(p, cur);
        }
        writeTagsXattrBestEffort(p, cur);
    }
    if (nowAddedOut)
    {
        *nowAddedOut = adding;
    }
    const bool ok = saveAllTags(jsonPath, map);
    if (ok && adding)
    {
        ensureTagVisibleInDefinitions(jsonPath, tag);
    }
    return ok;
}

bool setTagsForPath(const QString& jsonPath, const QString& path, const QStringList& tags)
{
    const QString p = QDir::cleanPath(path);
    if (p.isEmpty())
    {
        return false;
    }
    QStringList clean;
    for (const QString& t : tags)
    {
        const QString tr = t.trimmed();
        if (!tr.isEmpty() && !clean.contains(tr))
        {
            clean.append(tr);
        }
    }
    QMap<QString, QStringList> map = loadAllTags(jsonPath);
    if (clean.isEmpty())
    {
        map.remove(p);
    }
    else
    {
        map.insert(p, clean);
    }
    writeTagsXattrBestEffort(p, clean);
    const bool ok = saveAllTags(jsonPath, map);
    if (ok)
    {
        for (const QString& t : clean)
        {
            ensureTagVisibleInDefinitions(jsonPath, t);
        }
    }
    return ok;
}

QStringList pathsForTag(const QString& jsonPath, const QString& tagName)
{
    QStringList out;
    const QString tag = tagName.trimmed();
    if (tag.isEmpty())
    {
        return out;
    }
    const QMap<QString, QStringList> map = loadAllTags(jsonPath);
    for (auto it = map.cbegin(); it != map.cend(); ++it)
    {
        if (it.value().contains(tag, Qt::CaseInsensitive) && QFileInfo::exists(it.key()))
        {
            out.append(it.key());
        }
    }
    return out;
}

QStringList allTaggedPaths(const QString& jsonPath)
{
    QStringList out;
    const QMap<QString, QStringList> map = loadAllTags(jsonPath);
    for (auto it = map.cbegin(); it != map.cend(); ++it)
    {
        if (!it.value().isEmpty() && QFileInfo::exists(it.key()))
        {
            out.append(it.key());
        }
    }
    return out;
}

void updateTagPathOnRename(const QString& jsonPath, const QString& oldPath, const QString& newPath)
{
    const QString cleanedOld = QDir::cleanPath(oldPath);
    const QString cleanedNew = QDir::cleanPath(newPath);
    if (cleanedOld.isEmpty() || cleanedNew.isEmpty() || cleanedOld == cleanedNew)
    {
        return;
    }
    QMap<QString, QStringList> map = loadAllTags(jsonPath);
    bool changed = false;
    const QString oldPrefix = cleanedOld + QLatin1Char('/');
    QMap<QString, QStringList> updated;
    for (auto it = map.cbegin(); it != map.cend(); ++it)
    {
        if (it.key() == cleanedOld)
        {
            updated.insert(cleanedNew, it.value());
            changed = true;
        }
        else if (it.key().startsWith(oldPrefix))
        {
            updated.insert(cleanedNew + it.key().mid(cleanedOld.size()), it.value());
            changed = true;
        }
        else
        {
            updated.insert(it.key(), it.value());
        }
    }
    if (changed)
    {
        saveAllTags(jsonPath, updated);
    }
}

FinderTagRowWidget::FinderTagRowWidget(const QStringList& activeTags,
                                       const FinderThemeSpec& spec,
                                       const QVector<FinderTagDef>& displayTags,
                                       QWidget* parent)
    : QWidget(parent),
      m_activeTags(activeTags),
      m_theme(spec),
      m_displayTags(displayTags.isEmpty() ? finderTagPalette() : displayTags)
{
    setMouseTracking(true);
    setAttribute(Qt::WA_NoSystemBackground, true);
    setFixedSize(210, 44);
}

QSize FinderTagRowWidget::sizeHint() const
{
    return QSize(210, 44);
}

QRectF FinderTagRowWidget::dotRect(int index) const
{
    constexpr qreal kDot = 16.0;
    constexpr qreal kGap = 11.0;
    const int n = static_cast<int>(m_displayTags.size());
    const qreal totalW = n * kDot + qMax(0, n - 1) * kGap;
    const qreal startX = (width() - totalW) / 2.0;
    return QRectF(startX + index * (kDot + kGap), 6.0, kDot, kDot);
}

int FinderTagRowWidget::hitTestDot(const QPoint& pos) const
{
    const int n = static_cast<int>(m_displayTags.size());
    for (int i = 0; i < n; ++i)
    {
        if (dotRect(i).adjusted(-4, -4, 4, 4).contains(pos))
        {
            return i;
        }
    }
    return -1;
}

void FinderTagRowWidget::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    for (int i = 0; i < m_displayTags.size(); ++i)
    {
        const FinderTagDef& def = m_displayTags[i];
        const QRectF r = dotRect(i);
        const bool active = m_activeTags.contains(def.name, Qt::CaseInsensitive);
        const bool hovered = (i == m_hoverIndex);

        if (hovered)
        {
            p.setPen(QPen(m_theme.menuText, 1.5));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(r.adjusted(-2.5, -2.5, 2.5, 2.5));
        }

        if (def.hasColor)
        {
            p.setPen(QPen(def.color.darker(120), 0.8));
            p.setBrush(def.color);
            p.drawEllipse(r);
        }
        else
        {
            p.setPen(QPen(m_theme.menuDisabledText, 1.5));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(r.adjusted(1.0, 1.0, -1.0, -1.0));
        }

        if (active)
        {
            p.setPen(Qt::NoPen);
            p.setBrush(def.hasColor ? QColor(Qt::white) : m_theme.menuText);
            p.drawEllipse(QRectF(r.center().x() - 3.0, r.center().y() - 3.0, 6.0, 6.0));
        }
    }

    QString caption = QStringLiteral("Tags");
    if (m_hoverIndex >= 0 && m_hoverIndex < m_displayTags.size())
    {
        const QString name = m_displayTags[m_hoverIndex].name;
        const bool active = m_activeTags.contains(name, Qt::CaseInsensitive);
        caption = active ? QStringLiteral("Remove “%1”").arg(name)
                         : QStringLiteral("Add “%1”").arg(name);
    }

    QFont f = font();
    f.setPixelSize(11);
    p.setFont(f);
    p.setPen(m_theme.menuDisabledText);
    p.drawText(QRect(0, 25, width(), 16), Qt::AlignCenter, caption);
}

void FinderTagRowWidget::mouseMoveEvent(QMouseEvent* event)
{
    const int hit = hitTestDot(event->pos());
    if (hit != m_hoverIndex)
    {
        m_hoverIndex = hit;
        update();
    }
    setCursor(hit >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
    QWidget::mouseMoveEvent(event);
}

void FinderTagRowWidget::leaveEvent(QEvent* event)
{
    if (m_hoverIndex != -1)
    {
        m_hoverIndex = -1;
        update();
    }
    unsetCursor();
    QWidget::leaveEvent(event);
}

void FinderTagRowWidget::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton)
    {
        const int hit = hitTestDot(event->pos());
        if (hit >= 0 && hit < m_displayTags.size())
        {
            emit tagClicked(m_displayTags[hit].name);
            return;
        }
    }
    QWidget::mouseReleaseEvent(event);
}
