// Local application usage tracker for the Screen Time widget.
// Accumulates focused seconds per appId while unlocked and not idle,
// persisted to ~/.local/share/mavernix/screen-time.json.

#pragma once

#include <QDate>
#include <QMap>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>

namespace ScreenTimeUtil
{

QString friendlyAppName(const QString& appId);
QString formatDuration(int totalSeconds);
QMap<QString, QMap<QString, int>> pruneOldDays(
    const QMap<QString, QMap<QString, int>>& history, const QDate& today, int keepDays = 14);

} // namespace ScreenTimeUtil

class ScreenTime : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString currentAppId READ currentAppId WRITE setCurrentAppId NOTIFY currentAppIdChanged)
    Q_PROPERTY(bool paused READ paused WRITE setPaused NOTIFY pausedChanged)
    Q_PROPERTY(int todayTotalSeconds READ todayTotalSeconds NOTIFY updated)
    Q_PROPERTY(QString todayTotalFormatted READ todayTotalFormatted NOTIFY updated)
    Q_PROPERTY(QVariantList todayApps READ todayApps NOTIFY updated)
    Q_PROPERTY(QVariantList dailyTotals READ dailyTotals NOTIFY updated)

  public:
    explicit ScreenTime(QObject* parent = nullptr);
    ~ScreenTime() override;

    QString currentAppId() const { return activeAppId; }
    void setCurrentAppId(const QString& appId);

    bool paused() const { return isPaused; }
    void setPaused(bool value);

    int todayTotalSeconds() const;
    QString todayTotalFormatted() const;
    QVariantList todayApps() const;
    QVariantList dailyTotals() const;

    // For unit tests: overrides the JSON storage path and reloads immediately.
    void setStoragePath(const QString& path);
    void flushNow();

    Q_INVOKABLE void resetToday();
    // Helper used by tests or tick handler to credit seconds directly.
    void recordSeconds(const QString& appId, int seconds, const QDate& day = QDate::currentDate());

  signals:
    void currentAppIdChanged();
    void pausedChanged();
    void updated();

  private:
    void load();
    void save();
    void tick();

    QString storagePath;
    QString activeAppId;
    bool isPaused = false;
    bool dirty = false;

    QTimer tickTimer;
    QTimer saveTimer;
    QMap<QString, QMap<QString, int>> history;
};
