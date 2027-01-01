#include "window-state.hpp"

#include <algorithm>

#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QScreen>
#include <QStandardPaths>
#include <QTimer>
#include <QWidget>

namespace MavernixWindowState
{

namespace
{

constexpr int kDebounceMs = 350;
constexpr int kMinFallbackWidth = 200;
constexpr int kMinFallbackHeight = 160;

QString resolvePath(const QString& pathOverride)
{
    return pathOverride.isEmpty() ? defaultWindowStatePath() : pathOverride;
}

QJsonObject readRootObject(const QString& path)
{
    QFile file(path);
    if (!file.exists() || !file.open(QIODevice::ReadOnly))
    {
        return {};
    }
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject())
    {
        return {};
    }
    return doc.object();
}

class WindowStateFilter : public QObject
{
  public:
    WindowStateFilter(QWidget* window, QString appKey, QSize initialNormalSize, bool initialMaximized,
                      QString pathOverride)
        : QObject(window), m_window(window), m_appKey(std::move(appKey)), m_normalSize(initialNormalSize),
          m_maximized(initialMaximized), m_pathOverride(std::move(pathOverride)), m_timer(new QTimer(this))
    {
        m_timer->setSingleShot(true);
        m_timer->setInterval(kDebounceMs);
        connect(m_timer, &QTimer::timeout, this, [this]() { flush(); });
        m_window->installEventFilter(this);
    }

  protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (watched != m_window || !m_window)
        {
            return false;
        }

        switch (event->type())
        {
        case QEvent::Resize:
            if (!m_window->isMaximized() && !m_window->isFullScreen())
            {
                const QSize s = m_window->size();
                if (s.width() > 0 && s.height() > 0)
                {
                    m_normalSize = s;
                    m_timer->start();
                }
            }
            break;
        case QEvent::WindowStateChange:
            if (!m_window->isFullScreen())
            {
                m_maximized = m_window->isMaximized();
                m_timer->start();
            }
            break;
        case QEvent::Close:
            m_timer->stop();
            if (!m_window->isFullScreen())
            {
                m_maximized = m_window->isMaximized();
                if (!m_maximized && m_window->width() > 0 && m_window->height() > 0)
                {
                    m_normalSize = m_window->size();
                }
            }
            flush();
            break;
        default:
            break;
        }

        return false;
    }

  private:
    void flush()
    {
        if (m_normalSize.width() > 0 && m_normalSize.height() > 0)
        {
            saveWindowState(m_appKey, m_normalSize.width(), m_normalSize.height(), m_maximized, m_pathOverride);
        }
    }

    QWidget* m_window = nullptr;
    QString m_appKey;
    QSize m_normalSize;
    bool m_maximized = false;
    QString m_pathOverride;
    QTimer* m_timer = nullptr;
};

} // namespace

QString defaultWindowStatePath()
{
    const QString cfg = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
    return cfg + QStringLiteral("/mavernix/window-state.json");
}

WindowGeometryState loadWindowState(const QString& appKey, const QString& pathOverride)
{
    WindowGeometryState state;
    if (appKey.isEmpty())
    {
        return state;
    }

    const QJsonObject root = readRootObject(resolvePath(pathOverride));
    const QJsonValue entryVal = root.value(appKey);
    if (!entryVal.isObject())
    {
        return state;
    }

    const QJsonObject obj = entryVal.toObject();
    const int w = obj.value(QStringLiteral("width")).toInt(0);
    const int h = obj.value(QStringLiteral("height")).toInt(0);
    if (w <= 0 || h <= 0)
    {
        return state;
    }

    state.width = w;
    state.height = h;
    state.maximized = obj.value(QStringLiteral("maximized")).toBool(false);
    state.found = true;
    return state;
}

bool saveWindowState(const QString& appKey, int width, int height, bool maximized, const QString& pathOverride)
{
    if (appKey.isEmpty() || width <= 0 || height <= 0)
    {
        return false;
    }

    const QString path = resolvePath(pathOverride);
    const QString parentDir = QFileInfo(path).absolutePath();
    if (!QDir().mkpath(parentDir))
    {
        return false;
    }

    QJsonObject root = readRootObject(path);
    QJsonObject entry;
    entry.insert(QStringLiteral("width"), width);
    entry.insert(QStringLiteral("height"), height);
    entry.insert(QStringLiteral("maximized"), maximized);
    root.insert(appKey, entry);

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        return false;
    }

    const QByteArray data = QJsonDocument(root).toJson(QJsonDocument::Indented);
    if (file.write(data) != data.size())
    {
        file.cancelWriting();
        return false;
    }

    if (!file.commit())
    {
        return false;
    }

    QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    return true;
}

QSize clampWindowSize(QSize desired, QSize minimum, QSize available)
{
    const int minW = std::max(0, minimum.width());
    const int minH = std::max(0, minimum.height());
    int w = std::max(desired.width(), minW);
    int h = std::max(desired.height(), minH);

    if (available.isValid() && available.width() > 0 && available.height() > 0)
    {
        if (available.width() >= minW)
        {
            w = std::min(w, available.width());
        }
        else
        {
            w = std::max(std::min(desired.width(), available.width()),
                         std::min(kMinFallbackWidth, available.width()));
        }

        if (available.height() >= minH)
        {
            h = std::min(h, available.height());
        }
        else
        {
            h = std::max(std::min(desired.height(), available.height()),
                         std::min(kMinFallbackHeight, available.height()));
        }
    }

    return QSize(std::max(1, w), std::max(1, h));
}

void restoreAndAttachWindowState(QWidget* window, const QString& appKey, QSize defaultSize,
                                 const QString& pathOverride)
{
    if (!window || appKey.isEmpty())
    {
        return;
    }

    const WindowGeometryState loaded = loadWindowState(appKey, pathOverride);
    const QSize target = loaded.found ? QSize(loaded.width, loaded.height) : defaultSize;

    QSize available;
    if (QScreen* screen = window->screen() ? window->screen() : QGuiApplication::primaryScreen())
    {
        available = screen->availableGeometry().size();
    }

    const QSize clamped = clampWindowSize(target, window->minimumSize(), available);
    window->resize(clamped);

    const bool startMaximized = loaded.found && loaded.maximized;
    if (startMaximized)
    {
        window->setWindowState(window->windowState() | Qt::WindowMaximized);
    }

    new WindowStateFilter(window, appKey, clamped, startMaximized, pathOverride);
}

} // namespace MavernixWindowState
