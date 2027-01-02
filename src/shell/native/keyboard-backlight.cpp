#include "keyboard-backlight.hpp"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QtGlobal>

namespace
{
const QString UPOWER_SERVICE = QStringLiteral("org.freedesktop.UPower");
const QString KBD_PATH = QStringLiteral("/org/freedesktop/UPower/KbdBacklight");
const QString KBD_IFACE = QStringLiteral("org.freedesktop.UPower.KbdBacklight");
} // namespace

KeyboardBacklight::KeyboardBacklight(QObject* parent) : QObject(parent)
{
    QDBusConnection bus = QDBusConnection::systemBus();
    if (!bus.isConnected())
    {
        return;
    }

    QDBusMessage maxCall = QDBusMessage::createMethodCall(UPOWER_SERVICE, KBD_PATH, KBD_IFACE,
        QStringLiteral("GetMaxBrightness"));
    auto* maxWatcher = new QDBusPendingCallWatcher(bus.asyncCall(maxCall), this);
    connect(maxWatcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher* w) {
        const QDBusPendingReply<int> reply = *w;
        w->deleteLater();
        if (reply.isError() || reply.value() <= 0)
        {
            return;
        }
        maxBrightness = reply.value();

        QDBusConnection bus = QDBusConnection::systemBus();
        QDBusMessage curCall = QDBusMessage::createMethodCall(UPOWER_SERVICE, KBD_PATH, KBD_IFACE,
            QStringLiteral("GetBrightness"));
        auto* curWatcher = new QDBusPendingCallWatcher(bus.asyncCall(curCall), this);
        connect(curWatcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher* cw) {
            const QDBusPendingReply<int> curReply = *cw;
            cw->deleteLater();
            if (curReply.isError())
            {
                return;
            }
            currentBrightness = qBound(0, curReply.value(), maxBrightness);
            isAvailable = true;
            emit changed();
        });

        bus.connect(UPOWER_SERVICE, KBD_PATH, KBD_IFACE, QStringLiteral("BrightnessChanged"),
            this, SLOT(onBrightnessChanged(int)));
    });
}

bool KeyboardBacklight::available() const
{
    return isAvailable;
}

double KeyboardBacklight::level() const
{
    if (!isAvailable || maxBrightness <= 0)
    {
        return 0.0;
    }
    return static_cast<double>(currentBrightness) / static_cast<double>(maxBrightness);
}

void KeyboardBacklight::setTo(double value)
{
    if (!isAvailable || maxBrightness <= 0)
    {
        return;
    }
    const int target = qBound(0, qRound(value * maxBrightness), maxBrightness);
    if (target == currentBrightness)
    {
        return;
    }
    currentBrightness = target;
    emit changed();

    QDBusMessage call = QDBusMessage::createMethodCall(UPOWER_SERVICE, KBD_PATH, KBD_IFACE,
        QStringLiteral("SetBrightness"));
    call << target;
    QDBusConnection::systemBus().asyncCall(call);
}

void KeyboardBacklight::onBrightnessChanged(int brightness)
{
    if (!isAvailable || maxBrightness <= 0)
    {
        return;
    }
    const int clamped = qBound(0, brightness, maxBrightness);
    if (clamped != currentBrightness)
    {
        currentBrightness = clamped;
        emit changed();
    }
}
