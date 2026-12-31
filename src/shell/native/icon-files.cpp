#include "icon-files.hpp"
#include "live-calendar-icon.hpp"

#include <QDate>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QImage>
#include <QImageReader>
#include <QList>
#include <QMutex>
#include <QPointer>
#include <QStandardPaths>
#include <QtMath>
#include <QPainter>
#include <QtGui/private/qiconloader_p.h>

#include <algorithm>
#include <cstring>
#include <optional>

// GLib uses `signals` as a member name, which Qt's keyword macro breaks.
#undef signals
#include <cairo.h>
#include <librsvg/rsvg.h>

static const int default_side = 128;

static bool is_drawing(const QString& file)
{
    return file.endsWith(QLatin1String(".svg"), Qt::CaseInsensitive) ||
           file.endsWith(QLatin1String(".svgz"), Qt::CaseInsensitive);
}

static bool is_allowed_svg_path(const QString& rawPath)
{
    const QFileInfo fi(rawPath);
    const QString canon = fi.canonicalFilePath();
    if (canon.isEmpty() || !fi.isFile())
    {
        return false;
    }
    QStringList roots = {
        QStringLiteral("/usr/share"),
        QStringLiteral("/usr/local/share"),
        QDir::homePath() + QStringLiteral("/.local/share"),
        QDir::homePath() + QStringLiteral("/.cache/mavernix"),
    };
    const QString xdgRuntime = QString::fromLocal8Bit(qgetenv("XDG_RUNTIME_DIR"));
    if (!xdgRuntime.isEmpty())
    {
        roots << (xdgRuntime + QStringLiteral("/mavernix"));
    }
    const QString xdgCache = QString::fromLocal8Bit(qgetenv("XDG_CACHE_HOME"));
    if (!xdgCache.isEmpty())
    {
        roots << (xdgCache + QStringLiteral("/mavernix"));
    }
    const QString xdgData = QString::fromLocal8Bit(qgetenv("XDG_DATA_HOME"));
    if (!xdgData.isEmpty())
    {
        roots << xdgData;
    }
    for (const QString& r : roots)
    {
        const QString rc = QFileInfo(r).canonicalFilePath();
        if (!rc.isEmpty() && (canon == rc || canon.startsWith(rc + QLatin1Char('/'))))
        {
            return true;
        }
    }
    return false;
}

// A file that cannot be drawn gives a transparent image and a warning.
static QImage draw_with_librsvg(const QString& file, int side)
{
    const int safeSide = std::clamp(side, 1, 1024);
    QImage drawn(safeSide, safeSide, QImage::Format_ARGB32_Premultiplied);
    if (drawn.isNull())
    {
        return {};
    }
    drawn.fill(Qt::transparent);

    GError* error = nullptr;
    RsvgHandle* drawing = rsvg_handle_new_from_file(file.toLocal8Bit().constData(), &error);
    if (drawing == nullptr)
    {
        qWarning("svg-icon: cannot read %s: %s", qPrintable(file), error != nullptr ? error->message : "unknown error");
        if (error != nullptr)
        {
            g_error_free(error);
        }
        return drawn;
    }

    // cairo's ARGB32 has the same layout as Qt's premultiplied ARGB.
    cairo_surface_t* surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, safeSide, safeSide);
    if (cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS)
    {
        cairo_surface_destroy(surface);
        g_object_unref(drawing);
        return drawn;
    }
    cairo_t* painter = cairo_create(surface);
    const RsvgRectangle whole{0, 0, double(safeSide), double(safeSide)};
    if (!rsvg_handle_render_document(drawing, painter, &whole, &error))
    {
        qWarning("svg-icon: cannot draw %s: %s", qPrintable(file), error != nullptr ? error->message : "unknown error");
        if (error != nullptr)
        {
            g_error_free(error);
        }
    }
    cairo_destroy(painter);
    cairo_surface_flush(surface);

    const unsigned char* rows = cairo_image_surface_get_data(surface);
    const int row_bytes = cairo_image_surface_get_stride(surface);
    if (rows != nullptr && row_bytes >= safeSide * 4)
    {
        for (int row = 0; row < safeSide; row++)
        {
            std::memcpy(drawn.scanLine(row), rows + size_t(row) * size_t(row_bytes), size_t(safeSide) * 4);
        }
    }
    cairo_surface_destroy(surface);
    g_object_unref(drawing);
    return drawn;
}

// --- The files of each icon ------------------------------------------------------
//
// Found by IconFiles::sourceFor on the main thread, and read by the
// providers on whichever thread Qt runs them. Shared by every IconFiles, so
// never emptied (another one's address may still need an entry): a lookup
// after a change of theme or of the icon folders replaces the entry.

namespace
{
struct IconFile
{
    QString path;
    // The side it is drawn at, in pixels; 0 for a drawing, good at any size.
    int side = 0;
};

QMutex files_lock;
QHash<QString, QList<IconFile>> files_by_name;

void remember_files(const QString& name, const QThemeIconInfo& info)
{
    // A file in a folder like 22x22@2 is drawn for a 22-pixel icon on a
    // screen of twice the density, often as a small, plain symbol, not as a
    // 44-pixel icon: so it is kept only for screens of that density. (The
    // densest screen's; the providers do not know which screen asks.)
    const int screen_scale = qMax(1, qCeil(qGuiApp->devicePixelRatio()));
    QList<IconFile> files;
    for (const auto& entry : info.entries)
    {
        if (entry->dir.scale > 1 && entry->dir.scale != screen_scale)
        {
            continue;
        }
        const bool scalable = entry->dir.type == QIconDirInfo::Scalable || is_drawing(entry->filename);
        files.append({entry->filename, scalable ? 0 : entry->dir.size * entry->dir.scale});
    }
    const QMutexLocker locker(&files_lock);
    files_by_name.insert(name, files);
}

// The file to draw at `side`: one of exactly that size, else a drawing, else
// the smallest one larger (shrinking keeps it sharp), else the largest. Null
// if the icon was never looked up.
std::optional<IconFile> best_file(const QString& name, int side)
{
    QList<IconFile> files;
    {
        const QMutexLocker locker(&files_lock);
        files = files_by_name.value(name);
    }
    std::optional<IconFile> drawing, larger, largest;
    for (const IconFile& file : files)
    {
        if (file.side == side)
        {
            return file;
        }
        if (file.side == 0)
        {
            drawing = file;
        }
        else if (file.side > side && (!larger || file.side < larger->side))
        {
            larger = file;
        }
        else if (!largest || file.side > largest->side)
        {
            largest = file;
        }
    }
    return drawing ? drawing : (larger ? larger : largest);
}

// A picture file at `wanted` size, keeping its proportions. QImage, not
// QPixmap: QPixmap::load goes through QPixmapCache, which is for the main
// thread only. An .icns or .ico file holds the icon at several sizes, the
// first often the smallest: the smallest at least as large as wanted is
// taken, else the largest.
QImage read_scaled(const QString& path, const QSize& wanted)
{
    const int side = qMax(wanted.width(), wanted.height());
    QImageReader reader(path);
    const int count = qMax(1, reader.imageCount());
    QImage read;
    for (int index = 0; index < count; index++)
    {
        if ((index > 0) && !reader.jumpToImage(index))
        {
            break;
        }
        const QImage picture = reader.read();
        if (picture.isNull())
        {
            continue;
        }
        const int picture_side = qMax(picture.width(), picture.height());
        const int read_side = qMax(read.width(), read.height());
        // Large enough and smaller than the one so far, or larger while none is large enough.
        const bool better = read.isNull() || ((picture_side >= side) ? (read_side < side || picture_side < read_side)
                                                                     : (read_side < side && picture_side > read_side));
        if (better)
        {
            read = picture;
        }
    }

    if (read.isNull() || read.size() == wanted)
    {
        return read;
    }
    return read.scaled(wanted, Qt::KeepAspectRatio, Qt::SmoothTransformation);
}
} // namespace

static const int settle_ms = 1500;

namespace
{
class TodayClock
{
  public:
    static TodayClock& instance()
    {
        static TodayClock clock;
        return clock;
    }

    QString key() const
    {
        return currentKey;
    }

    void attach(IconFiles* target)
    {
        watchers.append(QPointer<IconFiles>(target));
        if (!timer.isActive())
        {
            timer.start();
        }
    }

  private:
    TodayClock() : currentKey(QDate::currentDate().toString(QStringLiteral("yyyy-MM-dd")))
    {
        timer.setInterval(60000);
        QObject::connect(&timer, &QTimer::timeout, &timer, [this]() { check(); });
    }

    void check()
    {
        const QString now = QDate::currentDate().toString(QStringLiteral("yyyy-MM-dd"));
        if (now == currentKey)
        {
            return;
        }
        currentKey = now;
        for (int i = watchers.size() - 1; i >= 0; --i)
        {
            if (IconFiles* w = watchers.at(i).data())
            {
                emit w->todayKeyChanged();
            }
            else
            {
                watchers.removeAt(i);
            }
        }
        if (watchers.isEmpty())
        {
            timer.stop();
        }
    }

    QString currentKey;
    QTimer timer;
    QList<QPointer<IconFiles>> watchers;
};
} // namespace

IconFiles::IconFiles(QObject* parent) : QObject(parent)
{
    settle.setSingleShot(true);
    settle.setInterval(settle_ms);
    connect(&settle, &QTimer::timeout, this, &IconFiles::foldersChanged);
    connect(&folders, &QFileSystemWatcher::directoryChanged, &settle, qOverload<>(&QTimer::start));
    connect(&folders, &QFileSystemWatcher::fileChanged, &settle, qOverload<>(&QTimer::start));
    watchFolders();
    TodayClock::instance().attach(this);
}

int IconFiles::revision() const
{
    return currentRevision;
}

QString IconFiles::todayKey() const
{
    return TodayClock::instance().key();
}

void IconFiles::watchFolders()
{
    // Installing an icon rewrites icon-theme.cache in the theme's folder.
    QStringList wanted;
    for (const QString& folder : QIcon::themeSearchPaths())
    {
        wanted << folder;
        for (const QString& theme : {QIcon::themeName(), QStringLiteral("hicolor")})
        {
            wanted << folder + QLatin1Char('/') + theme;
        }
    }
    for (const QString& folder : wanted)
    {
        if (QFileInfo(folder).isDir() && !folders.directories().contains(folder))
        {
            folders.addPath(folder);
        }
    }
}

void IconFiles::foldersChanged()
{
    // Setting the search paths, even unchanged, makes Qt drop its cache.
    QIcon::setThemeSearchPaths(QIcon::themeSearchPaths());
    found.clear();
    watchFolders();
    currentRevision += 1;
    emit revisionChanged();
}

QString IconFiles::sourceFor(const QString& name, int revision)
{
    if (name.isEmpty())
    {
        return QString();
    }

    if (QIcon::themeName() != forTheme)
    {
        found.clear();
        forTheme = QIcon::themeName();
    }
    const auto known = found.constFind(name);
    if (known != found.constEnd())
    {
        return known.value();
    }

    // If every size is an SVG, one file serves all sizes.
    QString drawing;
    bool has_icon = false;
    if (name.startsWith(QLatin1Char('/')))
    {
        has_icon = QFileInfo::exists(name);
        drawing = is_drawing(name) ? name : QString();
    }
    else
    {
        const QThemeIconInfo info = QIconLoader::instance()->loadIcon(name);
        has_icon = !info.entries.empty();
        remember_files(name, info);
        for (const auto& entry : info.entries)
        {
            if (!is_drawing(entry->filename))
            {
                drawing.clear();
                break;
            }
            drawing = entry->filename;
        }
    }

    QString address;
    if (has_icon && !drawing.isEmpty())
    {
        address = QStringLiteral("image://svg-icon/") + drawing;
    }
    else if (has_icon)
    {
        address = QStringLiteral("image://theme-icon/%1/%2").arg(revision).arg(name);
    }
    found.insert(name, address);
    return address;
}

bool IconFiles::isThemeOwn(const QString& name, int)
{
    if (name.isEmpty() || name.startsWith(QLatin1Char('/')))
    {
        return false;
    }
    const QString folder = QLatin1Char('/') + QIcon::themeName() + QLatin1Char('/');
    const QThemeIconInfo info = QIconLoader::instance()->loadIcon(name);
    for (const auto& entry : info.entries)
    {
        if (!entry->filename.contains(folder))
        {
            return false;
        }
    }
    return !info.entries.empty();
}

ThemeIconProvider::ThemeIconProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}

QImage ThemeIconProvider::requestImage(const QString& address, QSize* size, const QSize& requested_size)
{
    // "<revision>/<name>"; a name may be a file's path, with slashes.
    const QString name = address.section(QLatin1Char('/'), 1);
    // Items ask once before they have a size.
    const QSize wanted = (requested_size.width() > 0 && requested_size.height() > 0)
                             ? requested_size
                             : QSize(default_side, default_side);
    const QImage drawn = picture(name, wanted);
    if (size != nullptr)
    {
        *size = drawn.size();
    }
    return drawn;
}

QImage ThemeIconProvider::picture(const QString& name, const QSize& wanted)
{
    const int side = qMax(wanted.width(), wanted.height());
    if (name == QLatin1String("__live_calendar__"))
    {
        return LiveCalendarIcon::render(QDate::currentDate(), side > 0 ? side : default_side);
    }
    QString path = name;
    if (!name.startsWith(QLatin1Char('/')))
    {
        const std::optional<IconFile> file = best_file(name, side);
        if (!file)
        {
            return QImage();
        }
        path = file->path;
    }
    // Not Qt's SVG reader, which ignores clip paths.
    return is_drawing(path) ? draw_with_librsvg(path, side) : read_scaled(path, wanted);
}

SvgIconProvider::SvgIconProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}

QImage SvgIconProvider::requestImage(const QString& path, QSize* size, const QSize& requested_size)
{
    // Qt passes the path without its leading slash.
    const QString file = path.startsWith(QLatin1Char('/')) ? path : QLatin1Char('/') + path;
    if (!is_allowed_svg_path(file))
    {
        return {};
    }
    const int asked = qMax(requested_size.width(), requested_size.height());
    const int side = asked > 0 ? std::clamp(asked, 1, 1024) : default_side;
    const QImage drawn = draw_with_librsvg(file, side);
    if (size != nullptr)
    {
        *size = drawn.size();
    }
    return drawn;
}

FittedIconProvider::FittedIconProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}

// The side of the smallest square around the parts at least this opaque.
static const int shape_alpha = 24;

static int shape_side(const QImage& image)
{
    int left = image.width(), right = -1, top = image.height(), bottom = -1;
    for (int y = 0; y < image.height(); y++)
    {
        const QRgb* row = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        for (int x = 0; x < image.width(); x++)
        {
            if (qAlpha(row[x]) >= shape_alpha)
            {
                left = qMin(left, x);
                right = qMax(right, x);
                top = qMin(top, y);
                bottom = qMax(bottom, y);
            }
        }
    }
    return right < 0 ? 0 : qMax(right - left + 1, bottom - top + 1);
}

QImage FittedIconProvider::requestImage(const QString& address, QSize* size, const QSize& requested_size)
{
    // "<fill>/<revision>/<name>"; a name may be a file's path, with slashes.
    const double fill = address.section(QLatin1Char('/'), 0, 0).toDouble();
    const QString name = address.section(QLatin1Char('/'), 2);
    const int side = qMax(requested_size.width(), requested_size.height()) > 0
                         ? qMax(requested_size.width(), requested_size.height())
                         : default_side;
    QImage drawn =
        ThemeIconProvider::picture(name, QSize(side, side)).convertToFormat(QImage::Format_ARGB32_Premultiplied);

    const int shape = shape_side(drawn);
    const int square = qMax(drawn.width(), drawn.height());
    if ((fill > 0) && (shape > 0) && (square > 0) && (double(shape) / square > fill))
    {
        const double shrink = fill * square / shape;
        QImage fitted(drawn.size(), QImage::Format_ARGB32_Premultiplied);
        fitted.fill(Qt::transparent);
        QPainter painter(&fitted);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        const QSizeF smaller = QSizeF(drawn.size()) * shrink;
        const QPointF corner((drawn.width() - smaller.width()) / 2, (drawn.height() - smaller.height()) / 2);
        painter.drawImage(QRectF(corner, smaller), drawn);
        painter.end();
        drawn = fitted;
    }
    if (size != nullptr)
    {
        *size = drawn.size();
    }
    return drawn;
}
