"""Writes the theme's colour scheme, icon theme and font, and the config's
window buttons, where GTK reads them.

    python write_interface_settings.py SHELL-SETTINGS.json [--window-buttons-only]

GTK, the portal and others read these from dconf. start-desktop points
DCONF_PROFILE at a database of this session's own ("mavernix"), so Plasma's
choices do not show here and Plasma's store is not touched.

The button layout must be written: left out, GTK header bars get the
schema's default of a close button only. It comes from [gtk] button_side and
button_order, falling back to [window]. `--window-buttons-only` writes it
alone, for mavernix-reconfigure.

Without `gsettings` it changes nothing.
"""

import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

INTERFACE_SCHEMA = "org.gnome.desktop.interface"
WINDOW_BUTTONS_SCHEMA = "org.gnome.desktop.wm.preferences"
SOUND_SCHEMA = "org.gnome.desktop.sound"

BUTTON_SIDES = ("left", "right")

LIGHT_SCHEME = "prefer-light"
DARK_SCHEME = "prefer-dark"

# dconf's service is started on demand; if it hangs, the desktop must start anyway.
WRITE_TIME_LIMIT_SECONDS = 5

# Theme sizes are pixels; GTK font sizes are points at 96 pixels per inch.
POINTS_PER_PIXEL = 72 / 96


def say(message):
    print(f"write_interface_settings: {message}", file=sys.stderr)


def button_layout(config):
    """GTK's layout string, e.g. "close,minimize,maximize:" (left side) or
    ":minimize,maximize,close" (right). None for an unknown side."""
    gtk = config.get("gtk", {})
    window = config.get("window", {})
    side = gtk.get("button_side", window.get("button_side", "left"))
    buttons = gtk.get("button_order", window.get("button_order", ["close", "minimize", "maximize"]))
    if side not in BUTTON_SIDES:
        say(f'button_side is "{side}"; it must be "left" or "right", GTK programs keep their own layout')
        return None
    listed = ",".join(buttons)
    return f"{listed}:" if side == "left" else f":{listed}"


def wanted_window_button_values(config):
    """The keys of org.gnome.desktop.wm.preferences the config decides."""
    layout = button_layout(config)
    return {} if layout is None else {"button-layout": layout}


def wanted_interface_values(theme, config=None, gtk_theme_name="DesktopTheme"):
    """The org.gnome.desktop.interface values the theme decides."""
    values = {}
    # A theme without [controls] leaves applications alone.
    controls = theme.get("controls")
    if controls is not None:
        values["color-scheme"] = DARK_SCHEME if controls.get("dark", False) else LIGHT_SCHEME
        if config is None or config.get("gtk", {}).get("use_theme", True):
            values["gtk-theme"] = gtk_theme_name or "DesktopTheme"
    icon_theme = theme.get("icons", {}).get("theme")
    if icon_theme:
        values["icon-theme"] = icon_theme
    cursors = theme.get("cursors", {})
    if cursors.get("theme"):
        values["cursor-theme"] = cursors["theme"]
    if cursors.get("size"):
        values["cursor-size"] = str(cursors["size"])
    font = theme.get("fonts", {}).get("interface")
    if font and font.get("family") and font.get("size"):
        points = round(font["size"] * POINTS_PER_PIXEL, 2)
        values["font-name"] = f"{font['family']} {points:g}"
    return values


# Keys a theme may leave out that must not keep the last desktop's value:
# the session's database outlives a switch.
RESET_WHEN_UNSET = ["gtk-theme", "cursor-theme", "cursor-size"]


def wanted_sound_values(theme):
    """The org.gnome.desktop.sound values the theme decides: its sound pack, if any."""
    pack = theme.get("sounds", {}).get("pack")
    if not pack:
        return {}
    return {"theme-name": pack, "event-sounds": "true"}


# The sound keys belong to the theme too: a theme without a pack resets
# them, so the last theme's pack does not stay.
SOUND_KEYS = ["theme-name", "event-sounds"]


def reset_values(schema, keys):
    for key in keys:
        try:
            subprocess.run(["gsettings", "reset", schema, key], capture_output=True,
                           timeout=WRITE_TIME_LIMIT_SECONDS)
        except subprocess.TimeoutExpired:
            return


def write_values(schema, values):
    """Sets each key; False when dconf times out, so the caller can stop."""
    for key, value in values.items():
        try:
            result = subprocess.run(["gsettings", "set", schema, key, value], capture_output=True,
                                    text=True, timeout=WRITE_TIME_LIMIT_SECONDS)
        except subprocess.TimeoutExpired:
            say(f"setting {key} took longer than {WRITE_TIME_LIMIT_SECONDS} s; is dconf's service "
                "running (ca.desrt.dconf on the session bus)? GTK programs keep the user's own settings")
            return False
        if result.returncode != 0:
            say(f"could not set {key} to {value}: {result.stderr.strip()}")
    return True


def format_xsettings_string(value):
    cleaned = str(value).replace("\r", "").replace("\n", "")
    escaped = cleaned.replace("\\", "\\\\").replace('"', '\\"')
    return f'"{escaped}"'


def xsettings_config_text(theme, config, gtk_theme_name="DesktopTheme"):
    """Config file text for xsettingsd so X11 GTK programs match the session."""
    interface = wanted_interface_values(theme, config, gtk_theme_name=gtk_theme_name)
    sounds = wanted_sound_values(theme)
    layout = button_layout(config)
    lines = []
    if "gtk-theme" in interface:
        lines.append(f"Net/ThemeName {format_xsettings_string(interface['gtk-theme'])}")
    if "icon-theme" in interface:
        lines.append(f"Net/IconThemeName {format_xsettings_string(interface['icon-theme'])}")
    if "theme-name" in sounds:
        lines.append(f"Net/SoundThemeName {format_xsettings_string(sounds['theme-name'])}")
        lines.append("Net/EnableEventSounds 1")
    if "font-name" in interface:
        lines.append(f"Gtk/FontName {format_xsettings_string(interface['font-name'])}")
    if "cursor-theme" in interface:
        lines.append(f"Gtk/CursorThemeName {format_xsettings_string(interface['cursor-theme'])}")
    if "cursor-size" in interface and str(interface["cursor-size"]).isdigit():
        lines.append(f"Gtk/CursorThemeSize {int(interface['cursor-size'])}")
    if layout is not None:
        lines.append(f"Gtk/DecorationLayout {format_xsettings_string(layout)}")
    return "\n".join(lines) + "\n" if lines else ""


def write_xsettings_file(path, theme, config, gtk_theme_name="DesktopTheme"):
    """Writes xsettingsd.conf atomically for the session."""
    target = Path(path)
    target.parent.mkdir(parents=True, exist_ok=True)
    text = xsettings_config_text(theme, config, gtk_theme_name=gtk_theme_name)
    fd, tmp_name = tempfile.mkstemp(dir=target.parent, prefix=f".{target.name}.")
    try:
        with os.fdopen(fd, "w", encoding="utf-8") as file:
            file.write(text)
        os.replace(tmp_name, target)
    except Exception:
        try:
            os.unlink(tmp_name)
        except OSError:
            pass
        raise


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("settings", type=Path, help="shell settings JSON file")
    parser.add_argument("--window-buttons-only", action="store_true",
                        help="only update the window button layout in dconf")
    parser.add_argument("--xsettings-file", type=Path, default=None,
                        help="write an xsettingsd config file for X11 GTK programs")
    parser.add_argument("--gtk-theme-name", default="DesktopTheme",
                        help="GTK theme name to write (versioned variant for live reloads)")
    arguments = parser.parse_args()

    with open(arguments.settings) as file:
        settings = json.load(file)

    if arguments.xsettings_file is not None:
        write_xsettings_file(arguments.xsettings_file, settings["theme"], settings["config"],
                             gtk_theme_name=arguments.gtk_theme_name)

    if shutil.which("gsettings") is None:
        say("gsettings is not installed (package glib2); GTK programs keep the user's own settings")
        return
    if not arguments.window_buttons_only:
        wanted = wanted_interface_values(settings["theme"], settings["config"],
                                         gtk_theme_name=arguments.gtk_theme_name)
        if not write_values(INTERFACE_SCHEMA, wanted):
            return
        reset_values(INTERFACE_SCHEMA, [key for key in RESET_WHEN_UNSET if key not in wanted])
        sounds = wanted_sound_values(settings["theme"])
        if not write_values(SOUND_SCHEMA, sounds):
            return
        reset_values(SOUND_SCHEMA, [key for key in SOUND_KEYS if key not in sounds])
    write_values(WINDOW_BUTTONS_SCHEMA, wanted_window_button_values(settings["config"]))


if __name__ == "__main__":
    main()
