#include "window-state.hpp"

#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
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
constexpr qint64 kMaxWindowStateBytes = 1024 * 1024;
constexpr int kMinLoadedDim = 100;
constexpr int kMaxLoadedDim = 16384;

QString resolvePath(const QString& pathOverride)
{
    return pathOverride.isEmpty() ? defaultWindowStatePath() : pathOverride;
}

QJsonObject readRootObject(const QString& path)
{
    const QByteArray encoded = QFile::encodeName(path);
    const int fd = ::open(encoded.constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
    {
        return {};
    }

    struct stat st{};
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0 ||
        st.st_size > kMaxWindowStateBytes)
    {
        ::close(fd);
        return {};
    }

    QByteArray raw;
    raw.reserve(static_cast<int>(st.st_size));
    char buf[8192];
    for (;;)
    {
        const ssize_t n = ::read(fd, buf, sizeof(buf));
        if (n > 0)
        {
            if (raw.size() + static_cast<qint64>(n) > kMaxWindowStateBytes)
            {
                ::close(fd);
                return {};
            }
            raw.append(buf, static_cast<int>(n));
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
        ::close(fd);
        return {};
    }
    ::close(fd);

    const QJsonDocument doc = QJsonDocument::fromJson(raw);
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
    QString cfg = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
    if (cfg.isEmpty())
    {
        cfg = QDir::homePath() + QStringLiteral("/.config");
    }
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

    state.width = std::clamp(w, kMinLoadedDim, kMaxLoadedDim);
    state.height = std::clamp(h, kMinLoadedDim, kMaxLoadedDim);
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

    if (parentDir.endsWith(QStringLiteral("/mavernix")))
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

    QLockFile lock(path + QStringLiteral(".lock"));
    lock.setStaleLockTime(5000);
    if (!lock.tryLock(500))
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

    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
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
    const int desiredW = (desired.width() <= 0) ? std::max(minW, kMinFallbackWidth) : desired.width();
    const int desiredH = (desired.height() <= 0) ? std::max(minH, kMinFallbackHeight) : desired.height();
    int w = std::max(desiredW, minW);
    int h = std::max(desiredH, minH);

    if (available.isValid() && available.width() > 0 && available.height() > 0)
    {
        if (available.width() >= minW)
        {
            w = std::min(w, available.width());
        }
        else
        {
            w = std::max(std::min(desiredW, available.width()),
                         std::min(kMinFallbackWidth, available.width()));
        }

        if (available.height() >= minH)
        {
            h = std::min(h, available.height());
        }
        else
        {
            h = std::max(std::min(desiredH, available.height()),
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
