#include "map-tile-cache.hpp"

#include <QColor>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>
#include <QPainterPath>
#include <QRectF>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>

namespace
{

constexpr double kPi = 3.14159265358979323846;
constexpr double kTileSize = 256.0;
constexpr double kMaxLat = 85.05112878;
constexpr double kEarthRadiusKm = 6371.0;
constexpr qint64 kCacheTtlSecs = 24 * 60 * 60;
constexpr int kTransferTimeoutMs = 8000;
constexpr int kMaxMapDimension = 2048;
constexpr qint64 kMaxTileBytes = 1 * 1024 * 1024;
std::atomic<quint64> g_nextInstanceId{1};

int normalizeTileX(int x, int n)
{
    int r = x % n;
    return r < 0 ? r + n : r;
}

} // namespace

namespace MapTileUtil
{

TileCoord latLonToTile(double lat, double lon, int zoom)
{
    const int z = std::clamp(zoom, 1, 18);
    const int n = 1 << z;
    const double clampedLat = std::clamp(lat, -kMaxLat, kMaxLat);

    double wrappedLon = std::fmod(lon + 180.0, 360.0);
    if (wrappedLon < 0.0)
    {
        wrappedLon += 360.0;
    }

    const double xFloat = (wrappedLon / 360.0) * n;
    const double latRad = clampedLat * kPi / 180.0;
    const double yFloat = (1.0 - std::log(std::tan(latRad) + 1.0 / std::cos(latRad)) / kPi) * 0.5 * n;

    const double xFloor = std::floor(xFloat);
    const double yFloor = std::floor(yFloat);

    TileCoord out;
    out.x = normalizeTileX(static_cast<int>(xFloor), n);
    out.y = std::clamp(static_cast<int>(yFloor), 0, n - 1);
    out.fracX = xFloat - xFloor;
    out.fracY = yFloat - yFloor;
    return out;
}

double haversineKm(double lat1, double lon1, double lat2, double lon2)
{
    const double dLat = (lat2 - lat1) * kPi / 180.0;
    const double dLon = (lon2 - lon1) * kPi / 180.0;
    const double rLat1 = lat1 * kPi / 180.0;
    const double rLat2 = lat2 * kPi / 180.0;

    const double sinLat = std::sin(dLat * 0.5);
    const double sinLon = std::sin(dLon * 0.5);
    const double a = sinLat * sinLat + std::cos(rLat1) * std::cos(rLat2) * sinLon * sinLon;
    const double c = 2.0 * std::atan2(std::sqrt(a), std::sqrt(std::max(0.0, 1.0 - a)));
    return kEarthRadiusKm * c;
}

Viewport chooseViewport(const QList<QPair<double, double>>& points, int viewWidth, int viewHeight,
                        int minZoom, int maxZoom)
{
    const int lo = std::clamp(minZoom, 1, 18);
    const int hi = std::clamp(maxZoom, lo, 18);

    Viewport vp;
    if (points.isEmpty())
    {
        vp.centerLat = 0.0;
        vp.centerLon = 0.0;
        vp.zoom = 2;
        return vp;
    }

    if (points.size() == 1)
    {
        vp.centerLat = std::clamp(points[0].first, -kMaxLat, kMaxLat);
        vp.centerLon = points[0].second;
        vp.zoom = std::clamp(14, lo, hi);
        return vp;
    }

    double minLat = points[0].first;
    double maxLat = points[0].first;
    double minLon = points[0].second;
    double maxLon = points[0].second;
    for (int i = 1; i < points.size(); ++i)
    {
        minLat = std::min(minLat, points[i].first);
        maxLat = std::max(maxLat, points[i].first);
        minLon = std::min(minLon, points[i].second);
        maxLon = std::max(maxLon, points[i].second);
    }

    vp.centerLat = std::clamp((minLat + maxLat) * 0.5, -kMaxLat, kMaxLat);
    vp.centerLon = (minLon + maxLon) * 0.5;
    vp.zoom = lo;

    const double maxSpanX = std::max(32.0, viewWidth * 0.65);
    const double maxSpanY = std::max(32.0, viewHeight * 0.65);

    for (int z = hi; z >= lo; --z)
    {
        const double worldPx = kTileSize * static_cast<double>(1 << z);
        double minPx = 0.0;
        double maxPx = 0.0;
        double minPy = 0.0;
        double maxPy = 0.0;
        for (int i = 0; i < points.size(); ++i)
        {
            const TileCoord c = latLonToTile(points[i].first, points[i].second, z);
            const double px = (static_cast<double>(c.x) + c.fracX) * kTileSize;
            const double py = (static_cast<double>(c.y) + c.fracY) * kTileSize;
            if (i == 0)
            {
                minPx = maxPx = px;
                minPy = maxPy = py;
            }
            else
            {
                minPx = std::min(minPx, px);
                maxPx = std::max(maxPx, px);
                minPy = std::min(minPy, py);
                maxPy = std::max(maxPy, py);
            }
        }
        double spanX = maxPx - minPx;
        if (spanX > worldPx * 0.5)
        {
            spanX = worldPx - spanX;
        }
        const double spanY = maxPy - minPy;
        if (spanX <= maxSpanX && spanY <= maxSpanY)
        {
            vp.zoom = z;
            break;
        }
    }

    return vp;
}

QString tileUrlForStyle(const QString& style, int z, int x, int y)
{
    Q_UNUSED(style);
    return QStringLiteral("https://tile.openstreetmap.org/%1/%2/%3.png").arg(z).arg(x).arg(y);
}

} // namespace MapTileUtil

MapTileCache::MapTileCache(QObject* parent) : QObject(parent), m_instanceId(g_nextInstanceId.fetch_add(1))
{
    m_debounceTimer.setSingleShot(true);
    m_debounceTimer.setInterval(120);
    connect(&m_debounceTimer, &QTimer::timeout, this, &MapTileCache::refresh);
}

void MapTileCache::setCenterLat(double value)
{
    if (std::abs(m_centerLat - value) < 1e-7)
    {
        return;
    }
    m_centerLat = value;
    emit centerLatChanged();
    scheduleRefresh();
}

void MapTileCache::setCenterLon(double value)
{
    if (std::abs(m_centerLon - value) < 1e-7)
    {
        return;
    }
    m_centerLon = value;
    emit centerLonChanged();
    scheduleRefresh();
}

void MapTileCache::setZoom(int value)
{
    const int clamped = std::clamp(value, 1, 18);
    if (m_zoom == clamped)
    {
        return;
    }
    m_zoom = clamped;
    emit zoomChanged();
    scheduleRefresh();
}

void MapTileCache::setDark(bool value)
{
    if (m_dark == value)
    {
        return;
    }
    m_dark = value;
    emit darkChanged();
    scheduleRefresh();
}

void MapTileCache::setActive(bool value)
{
    if (m_active == value)
    {
        return;
    }
    m_active = value;
    emit activeChanged();
    if (m_active)
    {
        scheduleRefresh();
    }
}

void MapTileCache::setMapWidth(int value)
{
    const int clamped = std::clamp(value, 0, kMaxMapDimension);
    if (m_mapWidth == clamped)
    {
        return;
    }
    m_mapWidth = clamped;
    emit mapWidthChanged();
    scheduleRefresh();
}

void MapTileCache::setMapHeight(int value)
{
    const int clamped = std::clamp(value, 0, kMaxMapDimension);
    if (m_mapHeight == clamped)
    {
        return;
    }
    m_mapHeight = clamped;
    emit mapHeightChanged();
    scheduleRefresh();
}

void MapTileCache::scheduleRefresh()
{
    if (m_active && m_mapWidth > 0 && m_mapHeight > 0)
    {
        m_debounceTimer.start();
    }
}

QVariantMap MapTileCache::projectPoint(double lat, double lon) const
{
    const int n = 1 << m_zoom;
    const double worldPx = kTileSize * static_cast<double>(n);

    const MapTileUtil::TileCoord center = MapTileUtil::latLonToTile(m_centerLat, m_centerLon, m_zoom);
    const MapTileUtil::TileCoord pt = MapTileUtil::latLonToTile(lat, lon, m_zoom);

    const double cx = (static_cast<double>(center.x) + center.fracX) * kTileSize;
    const double cy = (static_cast<double>(center.y) + center.fracY) * kTileSize;
    const double px = (static_cast<double>(pt.x) + pt.fracX) * kTileSize;
    const double py = (static_cast<double>(pt.y) + pt.fracY) * kTileSize;

    double dx = px - cx;
    if (dx > worldPx * 0.5)
    {
        dx -= worldPx;
    }
    else if (dx < -worldPx * 0.5)
    {
        dx += worldPx;
    }

    const double outX = static_cast<double>(m_mapWidth) * 0.5 + dx;
    const double outY = static_cast<double>(m_mapHeight) * 0.5 + (py - cy);
    const bool vis = outX >= -16.0 && outX <= m_mapWidth + 16.0 && outY >= -16.0 && outY <= m_mapHeight + 16.0;

    return {
        {QStringLiteral("x"), outX},
        {QStringLiteral("y"), outY},
        {QStringLiteral("visible"), vis},
    };
}

QVariantMap MapTileCache::fitPoints(const QVariantList& points, int minZoom, int maxZoom) const
{
    QList<QPair<double, double>> coords;
    coords.reserve(points.size());
    for (const QVariant& item : points)
    {
        const QVariantMap map = item.toMap();
        bool okLat = false;
        bool okLon = false;
        const double lat = map.value(QStringLiteral("lat")).toDouble(&okLat);
        const double lon = map.value(QStringLiteral("lon")).toDouble(&okLon);
        if (okLat && okLon && std::isfinite(lat) && std::isfinite(lon))
        {
            coords.append({lat, lon});
        }
    }

    const MapTileUtil::Viewport vp =
        MapTileUtil::chooseViewport(coords, std::max(1, m_mapWidth), std::max(1, m_mapHeight), minZoom, maxZoom);
    return {
        {QStringLiteral("centerLat"), vp.centerLat},
        {QStringLiteral("centerLon"), vp.centerLon},
        {QStringLiteral("zoom"), vp.zoom},
    };
}

double MapTileCache::distanceKm(double lat1, double lon1, double lat2, double lon2) const
{
    return MapTileUtil::haversineKm(lat1, lon1, lat2, lon2);
}

QString MapTileCache::cacheDir() const
{
    QString base = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation);
    if (base.isEmpty())
    {
        base = QDir::homePath() + QStringLiteral("/.cache");
    }
    return base + QStringLiteral("/mavernix/map-tiles");
}

QString MapTileCache::tileCachePath(const QString& style, int z, int x, int y) const
{
    return QStringLiteral("%1/%2/%3/%4/%5.png").arg(cacheDir(), style).arg(z).arg(x).arg(y);
}

void MapTileCache::setLoading(bool value)
{
    if (m_loading == value)
    {
        return;
    }
    m_loading = value;
    emit loadingChanged();
}

void MapTileCache::setReady(bool value)
{
    if (m_ready == value)
    {
        return;
    }
    m_ready = value;
    emit readyChanged();
}

void MapTileCache::refresh()
{
    if (!m_active || m_mapWidth <= 0 || m_mapHeight <= 0)
    {
        return;
    }

    m_batchId += 1;
    const int currentBatch = m_batchId;
    m_batchStyle = QStringLiteral("osm");
    m_batchDark = m_dark;
    m_batchZoom = m_zoom;
    m_batchWidth = m_mapWidth;
    m_batchHeight = m_mapHeight;
    m_batchTiles.clear();
    m_batchImages.clear();
    m_pending = 0;

    const int n = 1 << m_batchZoom;
    const MapTileUtil::TileCoord center = MapTileUtil::latLonToTile(m_centerLat, m_centerLon, m_batchZoom);
    const double centerPx = (static_cast<double>(center.x) + center.fracX) * kTileSize;
    const double centerPy = (static_cast<double>(center.y) + center.fracY) * kTileSize;

    const double leftPx = centerPx - static_cast<double>(m_batchWidth) * 0.5;
    const double topPy = centerPy - static_cast<double>(m_batchHeight) * 0.5;
    const double rightPx = centerPx + static_cast<double>(m_batchWidth) * 0.5;
    const double bottomPy = centerPy + static_cast<double>(m_batchHeight) * 0.5;

    const int minTileX = static_cast<int>(std::floor(leftPx / kTileSize));
    const int maxTileX = static_cast<int>(std::floor((rightPx - 0.001) / kTileSize));
    const int minTileY = std::clamp(static_cast<int>(std::floor(topPy / kTileSize)), 0, n - 1);
    const int maxTileY = std::clamp(static_cast<int>(std::floor((bottomPy - 0.001) / kTileSize)), 0, n - 1);

    const qint64 nowSecs = QDateTime::currentSecsSinceEpoch();

    for (int ty = minTileY; ty <= maxTileY; ++ty)
    {
        for (int txRaw = minTileX; txRaw <= maxTileX; ++txRaw)
        {
            const int tx = normalizeTileX(txRaw, n);
            const QString key = QStringLiteral("%1/%2/%3").arg(m_batchZoom).arg(tx).arg(ty);

            TileRequest req;
            req.x = tx;
            req.y = ty;
            req.drawX = static_cast<int>(std::round(static_cast<double>(txRaw) * kTileSize - leftPx));
            req.drawY = static_cast<int>(std::round(static_cast<double>(ty) * kTileSize - topPy));
            req.key = key;
            m_batchTiles.append(req);

            if (m_batchImages.contains(key))
            {
                continue;
            }

            const QString path = tileCachePath(m_batchStyle, m_batchZoom, tx, ty);
            const QFileInfo fi(path);
            if (fi.exists() && fi.size() > 0 && (nowSecs - fi.lastModified().toSecsSinceEpoch()) < kCacheTtlSecs)
            {
                QImage img;
                if (img.load(path))
                {
                    m_batchImages.insert(key, img);
                    continue;
                }
            }

            m_batchImages.insert(key, QImage());
            m_pending += 1;
            fetchTile(currentBatch, m_batchStyle, m_batchZoom, tx, ty, key);
        }
    }

    if (m_pending == 0)
    {
        setLoading(false);
        finalizeBatch();
    }
    else
    {
        setLoading(true);
    }
}

void MapTileCache::fetchTile(int reqBatchId, const QString& style, int z, int x, int y, const QString& key)
{
    const QString urlStr = MapTileUtil::tileUrlForStyle(style, z, x, y);
    QNetworkRequest req{QUrl(urlStr)};
    req.setRawHeader("User-Agent", "Mavernix-Shell/0.8.2");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(kTransferTimeoutMs);

    QNetworkReply* reply = m_manager.get(req);
    auto buf = std::make_shared<QByteArray>();
    auto tooLarge = std::make_shared<bool>(false);
    connect(reply, &QNetworkReply::readyRead, this, [reply, buf, tooLarge]() {
        if (*tooLarge)
        {
            return;
        }
        const QVariant lenVar = reply->header(QNetworkRequest::ContentLengthHeader);
        if (lenVar.isValid() && lenVar.toLongLong() > kMaxTileBytes)
        {
            *tooLarge = true;
            buf->clear();
            reply->abort();
            return;
        }
        buf->append(reply->readAll());
        if (buf->size() > kMaxTileBytes)
        {
            *tooLarge = true;
            buf->clear();
            reply->abort();
        }
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, reqBatchId, style, z, x, y, key, buf, tooLarge]() {
        if (!*tooLarge)
        {
            buf->append(reply->readAll());
            if (buf->size() > kMaxTileBytes)
            {
                *tooLarge = true;
                buf->clear();
            }
        }
        const bool ok = !*tooLarge && (reply->error() == QNetworkReply::NoError) && !buf->isEmpty();
        reply->deleteLater();

        if (reqBatchId != m_batchId)
        {
            return;
        }

        QImage img;
        if (ok && img.loadFromData(*buf))
        {
            const QString savePath = tileCachePath(style, z, x, y);
            QDir().mkpath(QFileInfo(savePath).absolutePath());
            QSaveFile f(savePath);
            if (f.open(QIODevice::WriteOnly))
            {
                if (f.write(*buf) == buf->size())
                {
                    f.commit();
                }
                else
                {
                    f.cancelWriting();
                }
            }
            m_batchImages.insert(key, img);
        }

        m_pending -= 1;
        if (m_pending <= 0)
        {
            finalizeBatch();
        }
    });
}

void MapTileCache::finalizeBatch()
{
    setLoading(false);

    int loadedCount = 0;
    for (const TileRequest& tile : m_batchTiles)
    {
        if (!m_batchImages.value(tile.key).isNull())
        {
            loadedCount += 1;
        }
    }

    if (loadedCount == 0)
    {
        setReady(false);
        return;
    }

    QImage raw(m_batchWidth, m_batchHeight, QImage::Format_ARGB32);
    raw.fill(QColor(232, 236, 239));

    QPainter rawPainter(&raw);
    for (const TileRequest& tile : m_batchTiles)
    {
        const QImage img = m_batchImages.value(tile.key);
        if (!img.isNull())
        {
            rawPainter.drawImage(tile.drawX, tile.drawY, img);
        }
    }
    rawPainter.end();

    if (m_batchDark)
    {
        for (int y = 0; y < raw.height(); ++y)
        {
            QRgb* line = reinterpret_cast<QRgb*>(raw.scanLine(y));
            for (int x = 0; x < raw.width(); ++x)
            {
                const int a = qAlpha(line[x]);
                const int r = 255 - qRed(line[x]);
                const int g = 255 - qGreen(line[x]);
                const int b = 255 - qBlue(line[x]);
                QColor col(r, g, b, a);
                int h = 0;
                int s = 0;
                int l = 0;
                col.getHsl(&h, &s, &l);
                if (h >= 0)
                {
                    h = (h + 180) % 360;
                }
                s = std::clamp(static_cast<int>(s * 0.72), 0, 255);
                l = std::clamp(static_cast<int>(l * 0.90 + 14), 0, 255);
                col.setHsl(h, s, l, a);
                line[x] = col.rgba();
            }
        }
    }

    QImage canvas(m_batchWidth, m_batchHeight, QImage::Format_ARGB32_Premultiplied);
    canvas.fill(Qt::transparent);

    QPainter painter(&canvas);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    QPainterPath clipPath;
    clipPath.addRoundedRect(QRectF(0.0, 0.0, m_batchWidth, m_batchHeight), 14.0, 14.0);
    painter.setClipPath(clipPath);
    painter.drawImage(0, 0, raw);
    painter.end();

    const QString dir = cacheDir();
    QDir().mkpath(dir);
    m_toggleSlot = !m_toggleSlot;
    const QString slot = m_toggleSlot ? QStringLiteral("a") : QStringLiteral("b");
    const QString outPath =
        QStringLiteral("%1/composed-%2-%3.png").arg(dir).arg(m_instanceId).arg(slot);

    if (canvas.save(outPath, "PNG"))
    {
        m_imageSource = QUrl::fromLocalFile(outPath).toString();
        emit imageSourceChanged();
        setReady(true);
    }
    else
    {
        setReady(false);
    }
}
