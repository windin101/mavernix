// [theme_schedule]: one desktop by day and another at night, by the clock.
// A banner says so warn_minutes ahead; a click on it switches at once. At
// the time, mavernix-switch makes the change, but not while a window is full
// screen (a game, a video): then it waits until none is.
//
// It acts only when the clock passes night_from or day_from, so a theme the
// user picks in between stays until the next one. The login starts the right
// one to begin with (src/session/theme_schedule.py, the same rule).

import QtQuick
import Quickshell
import Quickshell.Wayland

Scope {
    id: schedule

    required property var settings
    required property var choices
    property var banners: null
    property var coords: ({ lat: NaN, lon: NaN })

    function wish(key, fallback) {
        return choices.value("theme_schedule", key) ?? fallback
    }
    readonly property var words: (settings.config.theme_schedule ?? ({})).words ?? ({})

    readonly property bool enabled: wish("enabled", false) === true
    readonly property string mode: String(wish("mode", "custom") ?? "custom").trim().toLowerCase()
    readonly property string day: wish("day", "")
    readonly property string night: wish("night", "")
    readonly property var solarTimes: {
        const now = new Date()
        const _dayKey = now.getFullYear() + "-" + now.getMonth() + "-" + now.getDate()
        if (mode !== "solar" || !coords || !isFinite(coords.lat) || !isFinite(coords.lon)) {
            return null
        }
        return solarRiseSetMinutes(now, coords.lat, coords.lon)
    }
    readonly property int nightFrom: solarTimes !== null ? solarTimes.sunset : minutesOf(wish("night_from", "19:00"))
    readonly property int dayFrom: solarTimes !== null ? solarTimes.sunrise : minutesOf(wish("day_from", "07:00"))

    function norm360(deg) {
        const r = deg % 360
        return r < 0 ? r + 360 : r
    }
    function norm180(deg) {
        const r = norm360(deg)
        return r > 180 ? r - 360 : r
    }
    function solarAltitudeDeg(dateObj, lat, lon) {
        const jd = dateObj.getTime() / 86400000.0 + 2440587.5
        const n = jd - 2451545.0
        const meanLon = norm360(280.460 + 0.9856474 * n)
        const meanAnom = norm360(357.528 + 0.9856003 * n) * Math.PI / 180
        const eclLon = norm360(meanLon + 1.915 * Math.sin(meanAnom) + 0.020 * Math.sin(2 * meanAnom)) * Math.PI / 180
        const obliq = (23.439 - 0.0000004 * n) * Math.PI / 180
        const ra = Math.atan2(Math.cos(obliq) * Math.sin(eclLon), Math.cos(eclLon))
        const dec = Math.asin(Math.max(-1, Math.min(1, Math.sin(obliq) * Math.sin(eclLon))))
        let gmst = (18.697374558 + 24.06570982441908 * n) % 24
        if (gmst < 0) gmst += 24
        const ha = norm180(gmst * 15 + lon - ra * 180 / Math.PI) * Math.PI / 180
        const latR = lat * Math.PI / 180
        const sinAlt = Math.max(-1, Math.min(1, Math.sin(latR) * Math.sin(dec) + Math.cos(latR) * Math.cos(dec) * Math.cos(ha)))
        return Math.asin(sinAlt) * 180 / Math.PI
    }
    function solarRiseSetMinutes(dateLocal, lat, lon) {
        const start = new Date(dateLocal.getFullYear(), dateLocal.getMonth(), dateLocal.getDate(), 0, 0, 0, 0)
        const horizon = -0.833
        let sunrise = -1
        let sunset = -1
        let prevAlt = solarAltitudeDeg(start, lat, lon) - horizon
        for (let m = 1; m <= 1440; m++) {
            const alt = solarAltitudeDeg(new Date(start.getTime() + m * 60000), lat, lon) - horizon
            if (sunrise < 0 && prevAlt < 0 && alt >= 0) sunrise = m % 1440
            else if (sunset < 0 && prevAlt >= 0 && alt < 0) sunset = m % 1440
            prevAlt = alt
        }
        return (sunrise >= 0 && sunset >= 0 && sunrise !== sunset) ? { sunrise: sunrise, sunset: sunset } : null
    }
    readonly property int warnMinutes: Math.max(0, wish("warn_minutes", 5))
    // The schedule is kept in the running desktop's choices; a desktop that
    // keeps its own elsewhere would not know it and never switch back.
    readonly property var sharing: settings.desktops_sharing_choices ?? [day, night]
    readonly property bool works: enabled && day !== "" && night !== "" && day !== night
        && nightFrom >= 0 && dayFrom >= 0 && nightFrom !== dayFrom
        && sharing.includes(day) && sharing.includes(night)

    // The desktop running now; a switch restarts the shell with the new one.
    readonly property string running: settings.desktop ?? ""

    // "19:30" -> 1170; -1 if it is not a time of day.
    function minutesOf(text) {
        const parts = /^([0-9]{1,2}):([0-9]{2})$/.exec(String(text))
        if (parts === null || Number(parts[1]) > 23 || Number(parts[2]) > 59) {
            return -1
        }
        return Number(parts[1]) * 60 + Number(parts[2])
    }
    function isNight(minutes) {
        return nightFrom < dayFrom ? minutes >= nightFrom && minutes < dayFrom
                                   : minutes >= nightFrom || minutes < dayFrom
    }
    function wantedAt(minutes) {
        return isNight(((minutes % 1440) + 1440) % 1440) ? night : day
    }
    function minutesNow(now) {
        return now.getHours() * 60 + now.getMinutes()
    }
    // "sea-lion-dark" -> "Sea Lion Dark", as Settings shows it.
    function readable(name) {
        return name.split("-").filter(word => word !== "")
            .map(word => word[0].toUpperCase() + word.slice(1)).join(" ")
    }
    function timeOf(minutes) {
        return String(Math.floor(minutes / 60)).padStart(2, "0") + ":" + String(minutes % 60).padStart(2, "0")
    }

    // What the clock wanted at the last look; empty before the first.
    property string lastWanted: ""
    // The switch to come: { desktop, at } (ms since 1970), or null.
    property var upcoming: null
    // Its banner, taken back when the switch no longer comes.
    property var notice: null

    // Only one in front: a minimised film or one on another desktop holds nothing up.
    readonly property bool fullScreenWindow: ToplevelManager.toplevels.values.some(window =>
        window.fullscreen && window.activated)

    function forget() {
        upcoming = null
        notice?.dismiss()
        notice = null
    }

    function look() {
        if (!works) {
            lastWanted = ""
            forget()
            return
        }
        const now = new Date()
        const minutes = minutesNow(now)
        const wanted = wantedAt(minutes)

        // Ahead of a change: the banner, once.
        if (upcoming === null && warnMinutes > 0) {
            const soon = wantedAt(minutes + warnMinutes)
            if (soon !== wanted && soon !== running) {
                const change = isNight(minutes) ? dayFrom : nightFrom
                const at = new Date(now)
                at.setHours(Math.floor(change / 60), change % 60, 0, 0)
                if (at < now) {
                    at.setDate(at.getDate() + 1)
                }
                announce(soon, at.getTime(), change)
            }
        }
        // The change itself, also when the warning was missed (asleep then):
        // a banner announced before sleeping is long past, so a new one.
        if (lastWanted !== "" && wanted !== lastWanted && wanted !== running
                && (upcoming === null || upcoming.desktop !== wanted || now.getTime() - upcoming.at > 60000)) {
            if (warnMinutes > 0) {
                announce(wanted, now.getTime() + warnMinutes * 60000, minutes + warnMinutes)
            } else {
                upcoming = { desktop: wanted, at: now.getTime() }
            }
        }
        lastWanted = wanted

        if (upcoming !== null && now.getTime() >= upcoming.at) {
            // Asleep through the time, or held up by a full screen window
            // until the clock wanted the other again: that switch is past.
            if (upcoming.desktop !== wanted || upcoming.desktop === running) {
                forget()
            } else if (!fullScreenWindow) {
                switchTo(upcoming.desktop)
            }
        }
    }

    function announce(desktop, at, minutes) {
        forget()
        upcoming = { desktop: desktop, at: at }
        if (banners === null) {
            return
        }
        notice = noticeKind.createObject(schedule, {
            appName: words.app_name ?? "Settings",
            appIcon: "preferences-system",
            summary: (words.soon_title ?? "%1 at %2").replace("%1", readable(desktop)).replace("%2", timeOf(minutes % 1440)),
            body: words.soon_text ?? "Click to change it now. Open windows keep their look until reopened.",
            pressed: () => schedule.switchTo(desktop)
        })
        notice.id = -Math.floor(at / 1000)
        const shown = notice
        shown.closed.connect(() => {
            if (schedule.notice === shown) {
                schedule.notice = null
            }
        })
        banners.showOwn(shown)
    }

    function switchTo(desktop) {
        forget()
        if (desktop !== running) {
            Quickshell.execDetached(["mavernix-switch", desktop])
        }
    }

    Component {
        id: noticeKind
        ShellNotice {}
    }

    // Often enough to switch within half a minute of the time.
    Timer {
        interval: 15000
        running: schedule.works
        repeat: true
        triggeredOnStart: true
        onTriggered: schedule.look()
    }
    // Changed in Settings: what was announced may no longer hold.
    readonly property string plan: [works, mode, day, night, nightFrom, dayFrom, warnMinutes].join(" ")
    onPlanChanged: {
        lastWanted = ""
        forget()
        look()
    }
}
