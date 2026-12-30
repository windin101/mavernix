// QML-facing controller for dynamic wallpapers (auto-grouped sibling sets and
// imported Apple .heic dynamic packs). Re-evaluates the active frame every
// 30 seconds while active and in "dynamic" mode, emitting currentImageChanged
// only when the resolved image file path actually changes.

#pragma once

#include <QObject>
#include <QString>
#include <QTimer>

#include <limits>

#include "dynamic-wallpaper.hpp"

class DynamicWallpaperController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString source READ source WRITE setSource NOTIFY sourceChanged)
    Q_PROPERTY(QString mode READ mode WRITE setMode NOTIFY modeChanged)
    Q_PROPERTY(double latitude READ latitude WRITE setLatitude NOTIFY locationChanged)
    Q_PROPERTY(double longitude READ longitude WRITE setLongitude NOTIFY locationChanged)
    Q_PROPERTY(bool active READ active NOTIFY activeChanged)
    Q_PROPERTY(QString currentImage READ currentImage NOTIFY currentImageChanged)
    Q_PROPERTY(bool usingSolar READ usingSolar NOTIFY usingSolarChanged)
    Q_PROPERTY(QString displayName READ displayName NOTIFY activeChanged)
    Q_PROPERTY(int frameCount READ frameCount NOTIFY activeChanged)

  public:
    explicit DynamicWallpaperController(QObject* parent = nullptr);

    QString source() const { return m_source; }
    void setSource(const QString& source);

    QString mode() const { return m_mode; }
    void setMode(const QString& mode);

    double latitude() const { return m_latitude; }
    void setLatitude(double lat);

    double longitude() const { return m_longitude; }
    void setLongitude(double lon);

    bool active() const { return m_set.isValid(); }
    QString currentImage() const { return m_currentImage; }
    bool usingSolar() const { return m_usingSolar; }
    QString displayName() const { return m_set.name; }
    int frameCount() const { return static_cast<int>(m_set.frames.size()); }

  signals:
    void sourceChanged();
    void modeChanged();
    void locationChanged();
    void activeChanged();
    void currentImageChanged();
    void usingSolarChanged();

  private:
    void reloadSet();
    void evaluate();
    void updateTimerState();

    QString m_source;
    QString m_mode = QStringLiteral("dynamic");
    double m_latitude = std::numeric_limits<double>::quiet_NaN();
    double m_longitude = std::numeric_limits<double>::quiet_NaN();
    DynamicWallpaper::DynamicWallpaperSet m_set;
    QString m_currentImage;
    bool m_usingSolar = false;
    QTimer m_timer;
};
