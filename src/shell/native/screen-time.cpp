#include "screen-time.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QVariantMap>

#include <algorithm>

namespace
{

constexpr int kTickSeconds = 5;
constexpr int kSaveIntervalMs = 60000;
constexpr int kKeepDays = 14;

QString defaultStoragePath()
{
    const QString dataDir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    return (dataDir.isEmpty() ? (QDir::homePath() + QStringLiteral("/.local/share")) : dataDir) +
           QStringLiteral("/mavernix/screen-time.json");
}

QString titleCaseWords(const QString& input)
{
    QString out;
    bool capitalize = true;
    for (QChar ch : input)
    {
        if (ch == QLatin1Char('-') || ch == QLatin1Char('_') || ch == QLatin1Char('.'))
        {
            if (!out.isEmpty() && !out.endsWith(QLatin1Char(' ')))
            {
                out.append(QLatin1Char(' '));
            }
            capitalize = true;
            continue;
        }
        if (ch.isSpace())
        {
            if (!out.isEmpty() && !out.endsWith(QLatin1Char(' ')))
            {
                out.append(QLatin1Char(' '));
            }
            capitalize = true;
            continue;
        }
        out.append(capitalize ? ch.toUpper() : ch);
        capitalize = false;
    }
    return out.trimmed();
}

} // namespace

namespace ScreenTimeUtil
{

QString friendlyAppName(const QString& appId)
{
    const QString trimmed = appId.trimmed();
    if (trimmed.isEmpty())
    {
        return QStringLiteral("Unknown");
    }
    const QString lower = trimmed.toLower();
    if (lower == QLatin1String("google-chrome") || lower == QLatin1String("chromium"))
    {
        return QStringLiteral("Chrome");
    }
    if (lower == QLatin1String("code") || lower == QLatin1String("code-url-handler") ||
        lower == QLatin1String("code-oss") || lower == QLatin1String("vscodium"))
    {
        return QStringLiteral("VS Code");
    }
    if (lower == QLatin1String("org.kde.konsole") || lower == QLatin1String("konsole"))
    {
        return QStringLiteral("Konsole");
    }
    if (lower == QLatin1String("mavernix-finder"))
    {
        return QStringLiteral("Finder");
    }
    if (lower == QLatin1String("org.kde.dolphin") || lower == QLatin1String("dolphin"))
    {
        return QStringLiteral("Dolphin");
    }
    if (lower == QLatin1String("firefox") || lower == QLatin1String("org.mozilla.firefox"))
    {
        return QStringLiteral("Firefox");
    }
    if (lower == QLatin1String("mavernix-settings"))
    {
        return QStringLiteral("Settings");
    }
    if (lower == QLatin1String("mavernix-about"))
    {
        return QStringLiteral("About This PC");
    }
    if (lower == QLatin1String("antigravity"))
    {
        return QStringLiteral("Antigravity");
    }

    QString stripped = trimmed;
    if (stripped.contains(QLatin1Char('.')))
    {
        stripped = stripped.section(QLatin1Char('.'), -1);
    }
    const QString pretty = titleCaseWords(stripped);
    return pretty.isEmpty() ? trimmed : pretty;
}

QString formatDuration(int totalSeconds)
{
    if (totalSeconds <= 0)
    {
        return QStringLiteral("0m");
    }
    if (totalSeconds < 60)
    {
        return QStringLiteral("<1m");
    }
    const int totalMinutes = totalSeconds / 60;
    const int hours = totalMinutes / 60;
    const int minutes = totalMinutes % 60;
    if (hours <= 0)
    {
        return QStringLiteral("%1m").arg(minutes);
    }
    if (minutes == 0)
    {
        return QStringLiteral("%1h").arg(hours);
    }
    return QStringLiteral("%1h %2m").arg(hours).arg(minutes);
}

QMap<QString, QMap<QString, int>> pruneOldDays(
    const QMap<QString, QMap<QString, int>>& history, const QDate& today, int keepDays)
{
    const QDate cutoff = today.addDays(-(keepDays - 1));
    QMap<QString, QMap<QString, int>> kept;
    for (auto it = history.cbegin(); it != history.cend(); ++it)
    {
        const QDate date = QDate::fromString(it.key(), Qt::ISODate);
        if (date.isValid() && date >= cutoff)
        {
            kept.insert(it.key(), it.value());
        }
    }
    return kept;
}

} // namespace ScreenTimeUtil

ScreenTime::ScreenTime(QObject* parent) : QObject(parent), storagePath(defaultStoragePath())
{
    load();

    tickTimer.setInterval(kTickSeconds * 1000);
    connect(&tickTimer, &QTimer::timeout, this, &ScreenTime::tick);
    tickTimer.start();

    saveTimer.setInterval(kSaveIntervalMs);
    connect(&saveTimer, &QTimer::timeout, this, [this]() {
        if (dirty)
        {
            save();
        }
    });
    saveTimer.start();
}

ScreenTime::~ScreenTime()
{
    if (dirty)
    {
        save();
    }
}

void ScreenTime::setStoragePath(const QString& path)
{
    storagePath = path;
    history.clear();
    dirty = false;
    load();
    emit updated();
}

void ScreenTime::setCurrentAppId(const QString& appId)
{
    const QString cleaned = appId.trimmed();
    if (activeAppId == cleaned)
    {
        return;
    }
    activeAppId = cleaned;
    emit currentAppIdChanged();
}

void ScreenTime::setPaused(bool value)
{
    if (isPaused == value)
    {
        return;
    }
    isPaused = value;
    emit pausedChanged();
}

int ScreenTime::todayTotalSeconds() const
{
    const QString key = QDate::currentDate().toString(Qt::ISODate);
    const auto dayMap = history.value(key);
    int total = 0;
    for (int secs : dayMap)
    {
        total += secs;
    }
    return total;
}

QString ScreenTime::todayTotalFormatted() const
{
    return ScreenTimeUtil::formatDuration(todayTotalSeconds());
}

QVariantList ScreenTime::todayApps() const
{
    const QString key = QDate::currentDate().toString(Qt::ISODate);
    const auto dayMap = history.value(key);
    int total = 0;
    QList<QPair<QString, int>> sorted;
    for (auto it = dayMap.cbegin(); it != dayMap.cend(); ++it)
    {
        if (it.value() > 0)
        {
            total += it.value();
            sorted.append({it.key(), it.value()});
        }
    }
    std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) {
        return a.second != b.second ? a.second > b.second : a.first.localeAwareCompare(b.first) < 0;
    });

    QVariantList result;
    for (const auto& pair : sorted)
    {
        QVariantMap entry;
        entry.insert(QStringLiteral("appId"), pair.first);
        entry.insert(QStringLiteral("name"), ScreenTimeUtil::friendlyAppName(pair.first));
        entry.insert(QStringLiteral("seconds"), pair.second);
        entry.insert(QStringLiteral("formatted"), ScreenTimeUtil::formatDuration(pair.second));
        entry.insert(QStringLiteral("fraction"), total > 0 ? static_cast<double>(pair.second) / total : 0.0);
        result.append(entry);
    }
    return result;
}

QVariantList ScreenTime::dailyTotals() const
{
    const QDate today = QDate::currentDate();
    QVariantList result;
    for (int offset = 6; offset >= 0; --offset)
    {
        const QDate day = today.addDays(-offset);
        const QString key = day.toString(Qt::ISODate);
        const auto dayMap = history.value(key);
        int total = 0;
        for (int secs : dayMap)
        {
            total += secs;
        }
        QVariantMap entry;
        entry.insert(QStringLiteral("date"), key);
        entry.insert(QStringLiteral("dayLabel"), day.toString(QStringLiteral("ddd")));
        entry.insert(QStringLiteral("seconds"), total);
        entry.insert(QStringLiteral("formatted"), ScreenTimeUtil::formatDuration(total));
        result.append(entry);
    }
    return result;
}

void ScreenTime::recordSeconds(const QString& appId, int seconds, const QDate& day)
{
    const QString cleaned = appId.trimmed();
    if (cleaned.isEmpty() || seconds <= 0 || !day.isValid())
    {
        return;
    }
    const QString key = day.toString(Qt::ISODate);
    history[key][cleaned] += seconds;
    dirty = true;
    emit updated();
}

void ScreenTime::resetToday()
{
    const QString key = QDate::currentDate().toString(Qt::ISODate);
    history.remove(key);
    dirty = true;
    save();
    emit updated();
}

void ScreenTime::flushNow()
{
    save();
}

void ScreenTime::tick()
{
    if (isPaused || activeAppId.isEmpty())
    {
        return;
    }
    recordSeconds(activeAppId, kTickSeconds, QDate::currentDate());
}

void ScreenTime::load()
{
    if (storagePath.isEmpty())
    {
        return;
    }
    QFile file(storagePath);
    if (!file.open(QIODevice::ReadOnly))
    {
        return;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject())
    {
        return;
    }
    const QJsonObject root = doc.object();
    QMap<QString, QMap<QString, int>> parsed;
    for (auto it = root.begin(); it != root.end(); ++it)
    {
        if (!it.value().isObject())
        {
            continue;
        }
        const QJsonObject apps = it.value().toObject();
        QMap<QString, int> dayApps;
        for (auto appIt = apps.begin(); appIt != apps.end(); ++appIt)
        {
            const int secs = appIt.value().toInt();
            if (secs > 0)
            {
                dayApps.insert(appIt.key(), secs);
            }
        }
        if (!dayApps.isEmpty())
        {
            parsed.insert(it.key(), dayApps);
        }
    }
    history = ScreenTimeUtil::pruneOldDays(parsed, QDate::currentDate(), kKeepDays);
}

void ScreenTime::save()
{
    if (storagePath.isEmpty())
    {
        return;
    }
    history = ScreenTimeUtil::pruneOldDays(history, QDate::currentDate(), kKeepDays);
    const QFileInfo info(storagePath);
    QDir().mkpath(info.absolutePath());

    QJsonObject root;
    for (auto it = history.cbegin(); it != history.cend(); ++it)
    {
        QJsonObject apps;
        for (auto appIt = it.value().cbegin(); appIt != it.value().cend(); ++appIt)
        {
            apps.insert(appIt.key(), appIt.value());
        }
        root.insert(it.key(), apps);
    }

    QSaveFile out(storagePath);
    if (out.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        out.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
        if (out.commit())
        {
            dirty = false;
        }
    }
}
