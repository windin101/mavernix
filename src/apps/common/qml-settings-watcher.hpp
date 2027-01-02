#pragma once

#include <QFileSystemWatcher>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantMap>

class QmlSettingsWatcher : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantMap settings READ settings NOTIFY settingsChanged)

  public:
    explicit QmlSettingsWatcher(QObject* parent = nullptr);

    const QVariantMap& settings() const { return m_settings; }
    bool isValid() const { return m_valid; }
    QString settingsPath() const { return m_settingsPath; }
    void reload();

  signals:
    void settingsChanged();

  private:
    void ensureWatched();
    bool loadFromDisk();

    QString m_settingsPath;
    QFileSystemWatcher m_watcher;
    QTimer m_debounce;
    QVariantMap m_settings;
    bool m_valid = false;
};
