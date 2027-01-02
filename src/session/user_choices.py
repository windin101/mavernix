"""The user's own changes to a desktop config, and laying them over it.

The shell writes what the user changes to $XDG_CONFIG_HOME/mavernix/NAME.json,
holding only what differs, shaped like the config:

    { "dock": { "groups": [["foot", "featherpad"]] } }

A config with `based_on = "sea-lion"` is laid over sea-lion.toml and shares its
choices file, so the user's settings survive switching between the two.
"""

import json
import os
import sys
import tomllib
from pathlib import Path

from paths import CONFIG_DIR


def settings_home():
    """The folder that holds what the user has chosen about the desktop."""
    config_home = os.environ.get("XDG_CONFIG_HOME") or os.path.expanduser("~/.config")
    return Path(config_home) / "mavernix"


def default_desktop_path():
    """One line naming the desktop that starts by default."""
    return settings_home() / "desktop"


def read_config_file(config_path):
    """One desktop config file, as it is written (without its base)."""
    try:
        with open(config_path, "rb") as file:
            return tomllib.load(file)
    except OSError as error:
        sys.exit(f"user_choices: cannot read the desktop config {config_path}: {error.strerror}")
    except tomllib.TOMLDecodeError as error:
        sys.exit(f"user_choices: {config_path} is not valid TOML: {error}")


def user_config_dir():
    """Desktops the Theme Installer added, for this user only."""
    data_home = os.environ.get("XDG_DATA_HOME") or Path.home() / ".local" / "share"
    return Path(data_home) / "mavernix" / "config"


def find_desktop_config(name, beside=None):
    """The config file of the desktop called `name`, or None: next to
    `beside` if given, then the user's own, then the installed ones."""
    if (not isinstance(name, str) or not name or "/" in name or "\\" in name
            or name in (".", "..") or ".." in name):
        return None
    folders = [user_config_dir(), CONFIG_DIR]
    if beside is not None:
        folders.insert(0, Path(beside).parent)
    for folder in folders:
        candidate = folder / f"{name}.toml"
        if candidate.is_file():
            return candidate
    return None


def desktop_names():
    """Every desktop there is a config for."""
    return sorted({path.stem for folder in (user_config_dir(), CONFIG_DIR) for path in folder.glob("*.toml")})


def resolve_config_base(based_on, beside=None):
    """Resolve `based_on` (string or fallback list) to `(name, path)`.

    Returns `(None, None)` when there is no base. For a list, returns the
    first candidate whose config file exists; if none exists, returns the
    last candidate name with `None` path so callers can report it.
    """
    if based_on is None:
        return None, None
    if isinstance(based_on, str):
        return based_on, find_desktop_config(based_on, beside=beside)
    if isinstance(based_on, list):
        candidates = [item for item in based_on if isinstance(item, str) and item]
        if not candidates:
            return None, None
        for item in candidates:
            found = find_desktop_config(item, beside=beside)
            if found is not None:
                return item, found
        return candidates[-1], None
    return None, None


def desktop_available(name):
    """Whether the desktop `name` has a valid config chain and theme."""
    from themes import theme_available

    config_path = find_desktop_config(name)
    if config_path is None:
        return False

    seen = set()
    chain = []
    current = config_path
    while current is not None:
        resolved = current.resolve()
        if resolved in seen:
            return False
        seen.add(resolved)
        try:
            with open(current, "rb") as file:
                data = tomllib.load(file)
        except (OSError, tomllib.TOMLDecodeError):
            return False
        chain.append(data)
        base_name, base_path = resolve_config_base(data.get("based_on"), beside=current)
        if base_name is None:
            current = None
        elif base_path is None:
            return False
        else:
            current = base_path

    merged = {}
    for layer in reversed(chain):
        own = {key: value for key, value in layer.items() if key != "based_on"}
        merged = laid_over(merged, own)
    theme = merged.get("theme")
    return theme is not None and theme_available(theme)


def base_of(config_path, config):
    """The config file a config is based on, or None."""
    name, base = resolve_config_base(config.get("based_on"), beside=config_path)
    if name is None:
        return None
    if base is None:
        sys.exit(f"user_choices: {config_path} is based on \"{name}\", but there is no desktop of that name")
    return base


def root_config_path(config_path):
    """The config at the bottom of a chain of based_on, the one with no base."""
    path = Path(config_path)
    seen = {path.resolve()}
    while True:
        base = base_of(path, read_config_file(path))
        if base is None:
            return path
        if base.resolve() in seen:
            sys.exit(f"user_choices: {config_path} is based on itself, through based_on")
        seen.add(base.resolve())
        path = base


def load_desktop_config(config_path):
    """A desktop config with what it is based on under it (see the top)."""
    # Exits on a looping chain, which would otherwise recurse forever.
    root_config_path(config_path)
    config = read_config_file(config_path)
    base = base_of(config_path, config)
    own_keys = {key: value for key, value in config.items() if key != "based_on"}
    if base is None:
        return own_keys
    return laid_over(load_desktop_config(base), own_keys)


def choices_path(config_path):
    """Where the user's changes to the desktop config at `config_path` are kept.

    A desktop based on another keeps them in that other desktop's file.
    """
    return settings_home() / (root_config_path(config_path).stem + ".json")


def desktops_sharing_choices(config_path):
    """The desktops that keep their user's changes in the same file as the
    one at `config_path` (based on the same one), itself included; one with
    a broken chain of based_on is left out."""
    own = choices_path(config_path)
    names = []
    for name in desktop_names():
        try:
            path = find_desktop_config(name)
            if path is not None and choices_path(path) == own:
                names.append(name)
        except SystemExit:
            pass
    return names


def laid_over(defaults, changes):
    """Returns `defaults` with `changes` laid over it.

    A table in both is joined key by key; anything else in `changes`, a list
    included, takes the place of what `defaults` had.
    """
    result = dict(defaults)
    for key, changed in changes.items():
        if isinstance(changed, dict) and isinstance(result.get(key), dict):
            result[key] = laid_over(result[key], changed)
        else:
            result[key] = changed
    return result


def with_user_choices(config, config_path):
    """Returns the desktop config with the user's changes, if any, laid over it.

    A damaged file is reported and skipped rather than stopping the desktop.
    """
    path = choices_path(config_path)
    if not path.is_file():
        return config
    try:
        with open(path) as file:
            changes = json.load(file)
        if not isinstance(changes, dict):
            raise ValueError("it does not hold a table")
    except (OSError, ValueError) as error:
        print(
            f"user_choices: leaving out {path}: {error}. "
            "The desktop starts with its defaults; delete or repair the file.",
            file=sys.stderr,
        )
        return config
    return laid_over(config, changes)


# Visual override keys cleared when switching between distinct theme families
# (Option 1). Machine/workflow keys (dock.groups, display.screens, idle,
# hot_corners, app_icons, desktop_widgets, commands, shortcuts, etc.) survive.
VISUAL_OVERRIDE_KEYS = {
    "desktop": ("picture", "dynamic_source", "dynamic_mode"),
    "appearance": ("accent", "font", "glass_opacity", "icon_style", "icon_style_tone"),
    "blur": ("panel", "dock", "panel_opacity", "dock_opacity", "offset",
             "menu_bar", "dock_shelf", "overlays", "saturation",
             "method", "iterations", "degrade"),
    "panel": ("translucent_menu_bar", "right"),
    "icons": ("programs", "dock_and_menu_bar"),
    "sounds": ("pack",),
    "settings": ("layout",),
    "dock": ("window_reflections", "window_reflection_opacity"),
}


def desktop_family(name):
    """The family name of a desktop (strips trailing '-dark')."""
    return name[:-5] if name.endswith("-dark") else name


def reset_visual_overrides_for_switch(old_config_path, new_config_path):
    """Remove visual-override keys from the shared choices JSON when switching
    between different theme families. Preserves overrides when switching within
    the same family (e.g. Light <-> Dark). Returns True if the file changed."""
    old_name = Path(old_config_path).stem
    new_name = Path(new_config_path).stem
    if desktop_family(old_name) == desktop_family(new_name):
        return False

    path = choices_path(new_config_path)
    if not path.is_file():
        return False
    try:
        with open(path) as file:
            data = json.load(file)
        if not isinstance(data, dict):
            return False
    except (OSError, ValueError):
        return False

    changed = False
    for table, keys in VISUAL_OVERRIDE_KEYS.items():
        section = data.get(table)
        if not isinstance(section, dict):
            continue
        for key in keys:
            if key in section:
                del section[key]
                changed = True
        if not section:
            del data[table]
            changed = True

    if not changed:
        return False

    tmp = path.with_name(f"{path.name}.tmp.{os.getpid()}")
    with open(tmp, "w") as file:
        json.dump(data, file, indent=2)
        file.write("\n")
    os.replace(tmp, path)
    return True


if __name__ == "__main__" and len(sys.argv) == 4 and sys.argv[1] == "--reset-visual-on-switch":
    reset_visual_overrides_for_switch(Path(sys.argv[2]), Path(sys.argv[3]))
