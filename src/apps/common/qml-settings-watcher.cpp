#include "qml-settings-watcher.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>

QmlSettingsWatcher::QmlSettingsWatcher(QObject* parent)
    : QObject(parent),
      m_settingsPath(qEnvironmentVariable("DESKTOP_SHELL_SETTINGS").trimmed())
{
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(150);
    connect(&m_debounce, &QTimer::timeout, this, &QmlSettingsWatcher::reload);
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this](const QString&) {
        m_debounce.start();
    });
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString&) {
        m_debounce.start();
    });

    m_valid = loadFromDisk();
    ensureWatched();
}

void QmlSettingsWatcher::ensureWatched()
{
    const QStringList files = m_watcher.files();
    if (!files.isEmpty())
    {
        m_watcher.removePaths(files);
    }
    const QStringList dirs = m_watcher.directories();
    if (!dirs.isEmpty())
    {
        m_watcher.removePaths(dirs);
    }
    if (m_settingsPath.isEmpty())
    {
        return;
    }
    const QFileInfo fi(m_settingsPath);
    if (fi.dir().exists())
    {
        m_watcher.addPath(fi.dir().absolutePath());
    }
    if (fi.exists())
    {
        m_watcher.addPath(fi.absoluteFilePath());
    }
}

bool QmlSettingsWatcher::loadFromDisk()
{
    if (m_settingsPath.isEmpty())
    {
        return false;
    }
    QFile file(m_settingsPath);
    if (!file.open(QIODevice::ReadOnly))
    {
        return false;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject())
    {
        return false;
    }
    m_settings = doc.object().toVariantMap();
    return true;
}

void QmlSettingsWatcher::reload()
{
    if (loadFromDisk())
    {
        m_valid = true;
        emit settingsChanged();
    }
    ensureWatched();
}
