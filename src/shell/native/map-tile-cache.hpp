// Slippy-map tile fetcher, disk cache, and compositor for the Find My widget.

#pragma once

#include <QHash>
#include <QImage>
#include <QList>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPair>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

namespace MapTileUtil
{

struct TileCoord
{
    int x = 0;
    int y = 0;
    double fracX = 0.0;
    double fracY = 0.0;
};

struct Viewport
{
    double centerLat = 0.0;
    double centerLon = 0.0;
    int zoom = 14;
};

TileCoord latLonToTile(double lat, double lon, int zoom);
double haversineKm(double lat1, double lon1, double lat2, double lon2);
Viewport chooseViewport(const QList<QPair<double, double>>& points, int viewWidth, int viewHeight,
                        int minZoom = 3, int maxZoom = 15);
QString tileUrlForStyle(const QString& style, int z, int x, int y);

} // namespace MapTileUtil

class MapTileCache : public QObject
{
    Q_OBJECT
    Q_PROPERTY(double centerLat READ centerLat WRITE setCenterLat NOTIFY centerLatChanged)
    Q_PROPERTY(double centerLon READ centerLon WRITE setCenterLon NOTIFY centerLonChanged)
    Q_PROPERTY(int zoom READ zoom WRITE setZoom NOTIFY zoomChanged)
    Q_PROPERTY(bool dark READ dark WRITE setDark NOTIFY darkChanged)
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    Q_PROPERTY(int mapWidth READ mapWidth WRITE setMapWidth NOTIFY mapWidthChanged)
    Q_PROPERTY(int mapHeight READ mapHeight WRITE setMapHeight NOTIFY mapHeightChanged)
    Q_PROPERTY(QString imageSource READ imageSource NOTIFY imageSourceChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(bool ready READ ready NOTIFY readyChanged)

  public:
    explicit MapTileCache(QObject* parent = nullptr);

    double centerLat() const { return m_centerLat; }
    void setCenterLat(double value);

    double centerLon() const { return m_centerLon; }
    void setCenterLon(double value);

    int zoom() const { return m_zoom; }
    void setZoom(int value);

    bool dark() const { return m_dark; }
    void setDark(bool value);

    bool active() const { return m_active; }
    void setActive(bool value);

    int mapWidth() const { return m_mapWidth; }
    void setMapWidth(int value);

    int mapHeight() const { return m_mapHeight; }
    void setMapHeight(int value);

    QString imageSource() const { return m_imageSource; }
    bool loading() const { return m_loading; }
    bool ready() const { return m_ready; }

    Q_INVOKABLE QVariantMap projectPoint(double lat, double lon) const;
    Q_INVOKABLE QVariantMap fitPoints(const QVariantList& points, int minZoom = 3, int maxZoom = 15) const;
    Q_INVOKABLE double distanceKm(double lat1, double lon1, double lat2, double lon2) const;
    Q_INVOKABLE void refresh();

  signals:
    void centerLatChanged();
    void centerLonChanged();
    void zoomChanged();
    void darkChanged();
    void activeChanged();
    void mapWidthChanged();
    void mapHeightChanged();
    void imageSourceChanged();
    void loadingChanged();
    void readyChanged();

  private:
    struct TileRequest
    {
        int x = 0;
        int y = 0;
        int drawX = 0;
        int drawY = 0;
        QString key;
    };

    void scheduleRefresh();
    void fetchTile(int reqBatchId, const QString& style, int z, int x, int y, const QString& key);
    void finalizeBatch();
    QString cacheDir() const;
    QString tileCachePath(const QString& style, int z, int x, int y) const;
    void setLoading(bool value);
    void setReady(bool value);

    double m_centerLat = 0.0;
    double m_centerLon = 0.0;
    int m_zoom = 14;
    bool m_dark = true;
    bool m_active = false;
    int m_mapWidth = 160;
    int m_mapHeight = 160;
    QString m_imageSource;
    bool m_loading = false;
    bool m_ready = false;
    bool m_toggleSlot = false;

    QNetworkAccessManager m_manager;
    QTimer m_debounceTimer;
    int m_batchId = 0;
    int m_pending = 0;
    QString m_batchStyle;
    bool m_batchDark = true;
    int m_batchZoom = 14;
    int m_batchWidth = 160;
    int m_batchHeight = 160;
    QList<TileRequest> m_batchTiles;
    QHash<QString, QImage> m_batchImages;
    quint64 m_instanceId = 0;
};
