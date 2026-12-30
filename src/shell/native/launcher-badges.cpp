#include "launcher-badges.hpp"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMetaType>
#include <QDBusVariant>
#include <QRegularExpression>

#include <algorithm>

namespace
{

const QString LAUNCHER_INTERFACE = QStringLiteral("com.canonical.Unity.LauncherEntry");
const QString LAUNCHER_SIGNAL = QStringLiteral("Update");
const QString APPLICATION_SCHEME = QStringLiteral("application://");
const QString DESKTOP_SUFFIX = QStringLiteral(".desktop");
const qint64 MAX_BADGE_COUNT = 999999;
constexpr int kMaxBadgeEntries = 256;

QVariant unwrapDbusVariant(const QVariant& value)
{
    if (value.userType() == qMetaTypeId<QDBusVariant>())
    {
        return value.value<QDBusVariant>().variant();
    }
    return value;
}

int clampedUnread(const QString& digits)
{
    bool ok = false;
    const qlonglong value = digits.toLongLong(&ok);
    if (!ok || value <= 0)
    {
        return 0;
    }
    return static_cast<int>(std::min<qlonglong>(value, MAX_BADGE_COUNT));
}

} // namespace

namespace LauncherBadgesUtil
{

QString normalizeAppKey(const QString& raw)
{
    QString key = raw.trimmed();
    if (key.startsWith(APPLICATION_SCHEME, Qt::CaseInsensitive))
    {
        key.remove(0, APPLICATION_SCHEME.size());
    }
    if (key.endsWith(DESKTOP_SUFFIX, Qt::CaseInsensitive))
    {
        key.chop(DESKTOP_SUFFIX.size());
    }
    key = key.trimmed().toLower();
    return key;
}

void applyUpdate(BadgeState& state, const QVariantMap& props)
{
    if (props.contains(QStringLiteral("count")))
    {
        const QVariant v = unwrapDbusVariant(props.value(QStringLiteral("count")));
        state.count = std::max<qint64>(0, v.toLongLong());
    }
    if (props.contains(QStringLiteral("count-visible")))
    {
        const QVariant v = unwrapDbusVariant(props.value(QStringLiteral("count-visible")));
        state.countVisible = v.toBool();
    }
    if (props.contains(QStringLiteral("progress")))
    {
        const QVariant v = unwrapDbusVariant(props.value(QStringLiteral("progress")));
        state.progress = std::clamp(v.toDouble(), 0.0, 1.0);
    }
    if (props.contains(QStringLiteral("progress-visible")))
    {
        const QVariant v = unwrapDbusVariant(props.value(QStringLiteral("progress-visible")));
        state.progressVisible = v.toBool();
    }
    if (props.contains(QStringLiteral("urgent")))
    {
        const QVariant v = unwrapDbusVariant(props.value(QStringLiteral("urgent")));
        state.urgent = v.toBool();
    }
}

int parseTitleUnread(const QString& title)
{
    if (title.isEmpty())
    {
        return 0;
    }

    static const QRegularExpression leadingParen(QStringLiteral("^\\s*\\((\\d+)\\+?\\)\\s*"));
    QRegularExpressionMatch match = leadingParen.match(title);
    if (match.hasMatch())
    {
        return clampedUnread(match.captured(1));
    }

    static const QRegularExpression unreadSuffix(QStringLiteral("\\b(\\d+)\\+?\\s+unread\\b"),
                                                 QRegularExpression::CaseInsensitiveOption);
    match = unreadSuffix.match(title);
    if (match.hasMatch())
    {
        return clampedUnread(match.captured(1));
    }

    static const QRegularExpression appParen(QStringLiteral("\\b(?:inbox|mailcraft)\\s*\\((\\d+)\\+?\\)"),
                                             QRegularExpression::CaseInsensitiveOption);
    match = appParen.match(title);
    if (match.hasMatch())
    {
        return clampedUnread(match.captured(1));
    }

    return 0;
}

} // namespace LauncherBadgesUtil

LauncherBadges::LauncherBadges(QObject* parent)
    : QObject(parent), m_watcher(QString(), QDBusConnection::sessionBus(), QDBusServiceWatcher::WatchForUnregistration)
{
    connect(&m_watcher, &QDBusServiceWatcher::serviceUnregistered, this, [this](const QString& service) {
        clearSender(service);
        m_watcher.removeWatchedService(service);
    });

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected())
    {
        return;
    }

    bus.connect(QString(), QString(), LAUNCHER_INTERFACE, LAUNCHER_SIGNAL, this, SLOT(onLauncherUpdate(QDBusMessage)));
}

int LauncherBadges::revision() const
{
    return m_revision;
}

bool LauncherBadges::hasEntry(const QStringList& keys, int) const
{
    for (const QString& raw : keys)
    {
        const QString key = LauncherBadgesUtil::normalizeAppKey(raw);
        if (!key.isEmpty() && m_entries.contains(key))
        {
            return true;
        }
    }
    return false;
}

int LauncherBadges::badgeCount(const QStringList& keys, int) const
{
    for (const QString& raw : keys)
    {
        const QString key = LauncherBadgesUtil::normalizeAppKey(raw);
        if (key.isEmpty())
        {
            continue;
        }
        const auto it = m_entries.constFind(key);
        if (it != m_entries.cend())
        {
            if (it->countVisible && it->count > 0)
            {
                return static_cast<int>(std::min<qint64>(it->count, MAX_BADGE_COUNT));
            }
            return 0;
        }
    }
    return 0;
}

double LauncherBadges::badgeProgress(const QStringList& keys, int) const
{
    for (const QString& raw : keys)
    {
        const QString key = LauncherBadgesUtil::normalizeAppKey(raw);
        if (key.isEmpty())
        {
            continue;
        }
        const auto it = m_entries.constFind(key);
        if (it != m_entries.cend())
        {
            return it->progressVisible ? it->progress : -1.0;
        }
    }
    return -1.0;
}

int LauncherBadges::parseTitleUnread(const QString& title) const
{
    return LauncherBadgesUtil::parseTitleUnread(title);
}

QString LauncherBadges::normalizeKey(const QString& raw) const
{
    return LauncherBadgesUtil::normalizeAppKey(raw);
}

void LauncherBadges::applyLauncherUpdate(const QString& appUri, const QVariantMap& properties, const QString& sender)
{
    const QString key = LauncherBadgesUtil::normalizeAppKey(appUri);
    if (key.isEmpty())
    {
        return;
    }
    if (!m_entries.contains(key) && m_entries.size() >= kMaxBadgeEntries)
    {
        return;
    }

    LauncherBadgesUtil::BadgeState& state = m_entries[key];
    LauncherBadgesUtil::applyUpdate(state, properties);
    if (!sender.isEmpty())
    {
        state.sender = sender;
        if (QDBusConnection::sessionBus().isConnected())
        {
            m_watcher.addWatchedService(sender);
        }
    }

    m_revision += 1;
    emit changed();
}

void LauncherBadges::clearSender(const QString& sender)
{
    if (sender.isEmpty())
    {
        return;
    }

    bool removed = false;
    for (auto it = m_entries.begin(); it != m_entries.end();)
    {
        if (it->sender == sender)
        {
            it = m_entries.erase(it);
            removed = true;
        }
        else
        {
            ++it;
        }
    }
    if (removed)
    {
        m_revision += 1;
        emit changed();
    }
}

void LauncherBadges::onLauncherUpdate(const QDBusMessage& message)
{
    const QList<QVariant> args = message.arguments();
    if (args.size() < 2)
    {
        return;
    }

    const QString appUri = args.at(0).toString();
    QVariantMap props = qdbus_cast<QVariantMap>(args.at(1));
    if (props.isEmpty())
    {
        props = args.at(1).toMap();
    }

    QVariantMap unwrapped;
    for (auto it = props.cbegin(); it != props.cend(); ++it)
    {
        unwrapped.insert(it.key(), unwrapDbusVariant(it.value()));
    }

    applyLauncherUpdate(appUri, unwrapped, message.service());
}
