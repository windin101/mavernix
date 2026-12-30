#include "dynamic-wallpaper-controller.hpp"

#include <QDateTime>

#include <cmath>

DynamicWallpaperController::DynamicWallpaperController(QObject* parent) : QObject(parent)
{
    m_timer.setInterval(30000);
    m_timer.setSingleShot(false);
    connect(&m_timer, &QTimer::timeout, this, &DynamicWallpaperController::evaluate);
}

void DynamicWallpaperController::setSource(const QString& source)
{
    const QString cleaned = source.trimmed();
    if (cleaned == m_source)
    {
        return;
    }
    m_source = cleaned;
    emit sourceChanged();
    reloadSet();
}

void DynamicWallpaperController::setMode(const QString& mode)
{
    QString cleaned = mode.trimmed().toLower();
    if (cleaned.isEmpty())
    {
        cleaned = QStringLiteral("dynamic");
    }
    if (cleaned == m_mode)
    {
        return;
    }
    m_mode = cleaned;
    emit modeChanged();
    updateTimerState();
    evaluate();
}

void DynamicWallpaperController::setLatitude(double lat)
{
    if (std::isnan(lat) && std::isnan(m_latitude))
    {
        return;
    }
    if (lat == m_latitude)
    {
        return;
    }
    m_latitude = lat;
    emit locationChanged();
    evaluate();
}

void DynamicWallpaperController::setLongitude(double lon)
{
    if (std::isnan(lon) && std::isnan(m_longitude))
    {
        return;
    }
    if (lon == m_longitude)
    {
        return;
    }
    m_longitude = lon;
    emit locationChanged();
    evaluate();
}

void DynamicWallpaperController::reloadSet()
{
    const bool wasActive = m_set.isValid();
    const QString prevName = m_set.name;
    const int prevCount = static_cast<int>(m_set.frames.size());

    m_set = m_source.isEmpty() ? DynamicWallpaper::DynamicWallpaperSet{} : DynamicWallpaper::resolveDynamicSource(m_source);

    if (wasActive != m_set.isValid() || prevName != m_set.name || prevCount != m_set.frames.size())
    {
        emit activeChanged();
    }
    updateTimerState();
    evaluate();
}

void DynamicWallpaperController::updateTimerState()
{
    const bool shouldRun = m_set.isValid() && m_mode == QLatin1String("dynamic");
    if (shouldRun && !m_timer.isActive())
    {
        m_timer.start();
    }
    else if (!shouldRun && m_timer.isActive())
    {
        m_timer.stop();
    }
}

void DynamicWallpaperController::evaluate()
{
    const bool hasLocation = DynamicWallpaper::isValidLocation(m_latitude, m_longitude);
    const bool newSolar = m_set.isValid() && hasLocation && m_set.kind != QLatin1String("h24");
    if (newSolar != m_usingSolar)
    {
        m_usingSolar = newSolar;
        emit usingSolarChanged();
    }

    QString resolved;
    if (m_set.isValid())
    {
        const int idx = DynamicWallpaper::selectFrameIndex(
            m_set, m_mode, QDateTime::currentDateTime(), hasLocation, m_latitude, m_longitude);
        resolved = m_set.framePath(idx);
    }

    if (resolved != m_currentImage)
    {
        m_currentImage = resolved;
        emit currentImageChanged();
    }
}
