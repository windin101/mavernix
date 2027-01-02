"""[theme_schedule]: one desktop by day and another at night, by the clock.

    [theme_schedule]
    enabled = true
    day = "sea-lion"
    night = "sea-lion-dark"
    night_from = "19:00"
    day_from = "07:00"

pick_desktop.py starts the one for the time of login; the shell
(ThemeSchedule.qml) switches when the time comes, with a warning first.
The shell has the same rule in JavaScript; keep the two alike.
"""

import datetime
import math
import re

MINUTES_A_DAY = 24 * 60
# As the shell reads them: "7:30" or "19:30", nothing else.
TIME_OF_DAY = re.compile(r"([0-9]{1,2}):([0-9]{2})")


def _norm360(deg):
    r = math.fmod(deg, 360.0)
    return r + 360.0 if r < 0.0 else r


def _norm180(deg):
    r = _norm360(deg)
    return r - 360.0 if r > 180.0 else r


def solar_altitude_deg(dt_utc, lat, lon):
    """Solar altitude in degrees, matching DynamicWallpaper::computeSolarPosition."""
    if dt_utc.tzinfo is not None:
        dt_utc = dt_utc.astimezone(datetime.timezone.utc)
    frac_day = (dt_utc.hour * 3600.0 + dt_utc.minute * 60.0 + dt_utc.second + dt_utc.microsecond / 1e6) / 86400.0
    jd = dt_utc.date().toordinal() + 1721424.5 + frac_day
    n = jd - 2451545.0

    mean_lon = _norm360(280.460 + 0.9856474 * n)
    mean_anom = math.radians(_norm360(357.528 + 0.9856003 * n))
    ecl_lon = math.radians(_norm360(mean_lon + 1.915 * math.sin(mean_anom) + 0.020 * math.sin(2.0 * mean_anom)))
    obliq = math.radians(23.439 - 0.0000004 * n)

    ra = math.atan2(math.cos(obliq) * math.sin(ecl_lon), math.cos(ecl_lon))
    dec = math.asin(max(-1.0, min(1.0, math.sin(obliq) * math.sin(ecl_lon))))

    gmst_hours = math.fmod(18.697374558 + 24.06570982441908 * n, 24.0)
    if gmst_hours < 0.0:
        gmst_hours += 24.0
    hour_angle = math.radians(_norm180(gmst_hours * 15.0 + lon - math.degrees(ra)))
    lat_rad = math.radians(lat)
    sin_alt = max(-1.0, min(1.0, math.sin(lat_rad) * math.sin(dec) + math.cos(lat_rad) * math.cos(dec) * math.cos(hour_angle)))
    return math.degrees(math.asin(sin_alt))


def _valid_coords(lat, lon):
    try:
        flat, flon = float(lat), float(lon)
    except (TypeError, ValueError):
        return None
    if math.isfinite(flat) and math.isfinite(flon) and -90.0 <= flat <= 90.0 and -180.0 <= flon <= 180.0:
        return (flat, flon)
    return None


def resolve_coords(config):
    """Find (lat, lon) from theme_schedule, desktop.dynamic_*, or first weather widget."""
    if not isinstance(config, dict):
        return None
    sched = config.get("theme_schedule", {})
    if isinstance(sched, dict):
        c = _valid_coords(sched.get("latitude"), sched.get("longitude"))
        if c is not None:
            return c
    desktop = config.get("desktop", {})
    if isinstance(desktop, dict):
        c = _valid_coords(desktop.get("dynamic_latitude"), desktop.get("dynamic_longitude"))
        if c is not None:
            return c
    widgets = config.get("desktop_widgets", {}).get("items", []) if isinstance(config.get("desktop_widgets"), dict) else []
    if isinstance(widgets, list):
        for item in widgets:
            if isinstance(item, dict) and item.get("type") == "weather":
                cfg = item.get("config", {})
                if isinstance(cfg, dict):
                    c = _valid_coords(cfg.get("latitude"), cfg.get("longitude"))
                    if c is not None:
                        return c
    return None


def solar_sunrise_sunset_minutes(dt_local, lat, lon):
    """Return (sunrise_min, sunset_min) for dt_local's calendar day, or (None, None)."""
    valid = _valid_coords(lat, lon)
    if valid is None:
        return (None, None)
    flat, flon = valid
    tz = dt_local.tzinfo or datetime.datetime.now().astimezone().tzinfo
    start = datetime.datetime(dt_local.year, dt_local.month, dt_local.day, 0, 0, tzinfo=tz)
    horizon = -0.833
    sunrise = None
    sunset = None
    prev_alt = solar_altitude_deg(start.astimezone(datetime.timezone.utc), flat, flon) - horizon
    for m in range(1, MINUTES_A_DAY + 1):
        cur_dt = start + datetime.timedelta(minutes=m)
        alt = solar_altitude_deg(cur_dt.astimezone(datetime.timezone.utc), flat, flon) - horizon
        if sunrise is None and prev_alt < 0.0 <= alt:
            sunrise = m % MINUTES_A_DAY
        elif sunset is None and prev_alt >= 0.0 > alt:
            sunset = m % MINUTES_A_DAY
        prev_alt = alt
    if sunrise is None or sunset is None or sunrise == sunset:
        return (None, None)
    return (sunrise, sunset)


def minutes_of(text):
    """"19:30" -> 1170; None if it is not a time of day."""
    match = TIME_OF_DAY.fullmatch(str(text))
    if match is None:
        return None
    hours, minutes = int(match[1]), int(match[2])
    if hours > 23 or minutes > 59:
        return None
    return hours * 60 + minutes


def _effective_times(schedule, now=None, coords=None):
    if schedule.get("mode") == "solar" and coords is not None:
        dt = now or datetime.datetime.now().astimezone()
        sunrise, sunset = solar_sunrise_sunset_minutes(dt, coords[0], coords[1])
        if sunrise is not None and sunset is not None:
            return (sunset, sunrise)
    night_from = minutes_of(schedule.get("night_from", "19:00"))
    day_from = minutes_of(schedule.get("day_from", "07:00"))
    return (night_from, day_from)


def is_night(schedule, minutes, now=None, coords=None):
    """Whether `minutes` past midnight fall in the schedule's night, which may
    run past midnight. Never, if the times are not two different ones."""
    night_from, day_from = _effective_times(schedule, now=now, coords=coords)
    if night_from is None or day_from is None or night_from == day_from:
        return False
    if night_from < day_from:
        return night_from <= minutes < day_from
    return minutes >= night_from or minutes < day_from


def wanted_desktop(schedule, minutes, now=None, coords=None):
    """The desktop the schedule wants at `minutes` past midnight; None when it
    is off or does not hold, as the shell's `works`: two different desktops
    and two different times of day."""
    if not isinstance(schedule, dict) or schedule.get("enabled") is not True:
        return None
    day, night = schedule.get("day"), schedule.get("night")
    if not isinstance(day, str) or not isinstance(night, str) or not day or not night or day == night:
        return None
    night_from, day_from = _effective_times(schedule, now=now, coords=coords)
    if night_from is None or day_from is None or night_from == day_from:
        return None
    return night if is_night(schedule, minutes % MINUTES_A_DAY, now=now, coords=coords) else day
