// Dock notification badges and progress bars: listens for
// com.canonical.Unity.LauncherEntry D-Bus Update signals and provides pure
// helpers for key normalization and email unread-title parsing.

#pragma once

#include <QDBusMessage>
#include <QDBusServiceWatcher>
#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace LauncherBadgesUtil
{

struct BadgeState
{
    qint64 count = 0;
    bool countVisible = false;
    double progress = 0.0;
    bool progressVisible = false;
    bool urgent = false;
    QString sender;
};

QString normalizeAppKey(const QString& raw);
void applyUpdate(BadgeState& state, const QVariantMap& props);
int parseTitleUnread(const QString& title);

} // namespace LauncherBadgesUtil

class LauncherBadges : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int revision READ revision NOTIFY changed)

  public:
    explicit LauncherBadges(QObject* parent = nullptr);

    int revision() const;

    Q_INVOKABLE bool hasEntry(const QStringList& keys, int revision = 0) const;
    Q_INVOKABLE int badgeCount(const QStringList& keys, int revision = 0) const;
    Q_INVOKABLE double badgeProgress(const QStringList& keys, int revision = 0) const;
    Q_INVOKABLE int parseTitleUnread(const QString& title) const;
    Q_INVOKABLE QString normalizeKey(const QString& raw) const;
    Q_INVOKABLE void applyLauncherUpdate(const QString& appUri, const QVariantMap& properties,
                                         const QString& sender = QString());
    Q_INVOKABLE void clearSender(const QString& sender);

  signals:
    void changed();

  private slots:
    void onLauncherUpdate(const QDBusMessage& message);

  private:
    QHash<QString, LauncherBadgesUtil::BadgeState> m_entries;
    QDBusServiceWatcher m_watcher;
    int m_revision = 0;
};
