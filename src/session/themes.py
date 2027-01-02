"""Finds a theme by name, and puts together a theme that builds on another.

A theme may say `based_on = "NAME"` (docs/themes/README.md): it is that theme
with its own keys laid over, as with desktop configs. The programs that read
a theme (the compositor's window frames, the shell, the toolkit themes) all
expect one folder with one theme.toml, so such a theme is put together into
one: the joined theme.toml, and links to the files of every theme in the
chain, the upper theme's file where both have one. A picture named by the
base theme is then found beside the upper theme's file, by the same path.

Tables are joined key by key; a value written inline (a fill, a font) is
taken whole from the upper theme, or `{ image = … }` over `{ color = … }`
would keep both. Which is which, TOML does not keep once read: the theme
format's list of tables (theme-keys.json, made from docs/themes/) says.
"""

import copy
import hashlib
import json
import os
import re
import shutil
import sys
import tomllib
from pathlib import Path

from paths import DATA_DIR, THEMES_DIR
from toml_text import toml_text

SAFE_NAME_RE = re.compile(r"^[A-Za-z0-9._-]+$")


def is_safe_name(name):
    return isinstance(name, str) and bool(SAFE_NAME_RE.fullmatch(name)) and name not in (".", "..")

ACCENT_COLORS = {
    "blue": ("#007aff", "#0a84ff"),
    "purple": ("#953d96", "#bf5af2"),
    "pink": ("#f74f9e", "#ff375f"),
    "red": ("#e0383e", "#ff453a"),
    "orange": ("#f7821b", "#ff9f0a"),
    "yellow": ("#d69800", "#e0a800"),
    "green": ("#62ba46", "#30d158"),
    "graphite": ("#8e8e93", "#98989d"),
}


def apply_accent_color(theme, accent_name):
    """Returns a copy of `theme` with macOS accent colors applied."""
    name = (accent_name or "").strip().lower()
    if not name or name == "default" or name not in ACCENT_COLORS:
        return theme

    is_dark = bool(theme.get("controls", {}).get("dark", False)) or (
        "dark" in str(theme.get("theme", {}).get("name", "")).lower()
    )
    hex_color = ACCENT_COLORS[name][1 if is_dark else 0]
    out = copy.deepcopy(theme)

    controls = out.get("controls")
    if isinstance(controls, dict):
        controls["highlight_color"] = hex_color
        selected_item = controls.get("selected_item")
        if isinstance(selected_item, dict):
            selected_item["fill"] = [hex_color]

    menu = out.get("menu")
    if isinstance(menu, dict):
        old_hl = menu.get("highlight")
        if isinstance(old_hl, dict) and "radius" in old_hl:
            menu["highlight"] = {"color": hex_color, "radius": old_hl["radius"]}
        else:
            menu["highlight"] = {"color": hex_color}

    search = out.get("search")
    if isinstance(search, dict) and "highlight" in search:
        old_shl = search.get("highlight")
        if isinstance(old_shl, dict) and "radius" in old_shl:
            search["highlight"] = {"color": hex_color, "radius": old_shl["radius"]}
        else:
            search["highlight"] = {"color": hex_color}

    window = out.get("window")
    if isinstance(window, dict) and isinstance(window.get("snap_preview"), dict):
        window["snap_preview"]["border_color"] = hex_color
        window["snap_preview"]["color"] = hex_color + "33"

    overview = out.get("window_overview")
    if isinstance(overview, dict) and isinstance(overview.get("selection"), dict):
        border = overview["selection"].get("border")
        if isinstance(border, dict):
            border["color"] = hex_color + "eb"

    desktop = out.get("desktop")
    if isinstance(desktop, dict) and isinstance(desktop.get("icons"), dict):
        icons = desktop["icons"]
        if isinstance(icons.get("name"), dict) and isinstance(icons["name"].get("picked_background"), dict):
            picked = icons["name"]["picked_background"]
            picked["color"] = hex_color
        if isinstance(icons.get("band"), dict):
            icons["band"]["border_color"] = hex_color
            icons["band"]["color"] = hex_color + "40"

    dialog = out.get("dialog")
    if isinstance(dialog, dict) and isinstance(dialog.get("button_default"), dict):
        if "color" in dialog["button_default"]:
            dialog["button_default"]["color"] = hex_color

    lock = out.get("lock")
    if isinstance(lock, dict) and isinstance(lock.get("field"), dict):
        lock["field"]["focus_rings"] = [hex_color]

    app_store = out.get("app_store")
    if isinstance(app_store, dict):
        if isinstance(app_store.get("progress_bar"), dict) and "color" in app_store["progress_bar"]:
            app_store["progress_bar"]["color"] = hex_color
        if isinstance(app_store.get("button_confirm"), dict) and "color" in app_store["button_confirm"]:
            app_store["button_confirm"]["color"] = hex_color
        badge_text = app_store.get("badge_text_color")
        if isinstance(badge_text, str) and badge_text.lower() != "#ffffff":
            app_store["badge_text_color"] = hex_color

    panel = out.get("panel")
    if isinstance(panel, dict) and "title_highlight" in panel:
        old_th = panel.get("title_highlight")
        is_glass = False
        if isinstance(old_th, dict):
            col = old_th.get("color", "")
            if isinstance(col, str) and len(col) == 9 and col.startswith("#"):
                try:
                    alpha = int(col[7:9], 16)
                    if alpha < 0x80:
                        is_glass = True
                except ValueError:
                    pass
        if not is_glass:
            if isinstance(old_th, dict) and "radius" in old_th:
                panel["title_highlight"] = {"color": hex_color, "radius": old_th["radius"]}
            else:
                panel["title_highlight"] = {"color": hex_color}

    about = out.get("about")
    if isinstance(about, dict):
        about["accent_color"] = hex_color

    help_search = out.get("help_search")
    if isinstance(help_search, dict):
        help_search["focus_border_color"] = hex_color

    return out


def apply_font_family(theme, font_family):
    """Returns a copy of `theme` with all [fonts] families replaced by `font_family`."""
    family = (font_family or "").strip()
    if not family or family.lower() == "default":
        return theme
    out = copy.deepcopy(theme)
    fonts = out.get("fonts")
    if isinstance(fonts, dict):
        for spec in fonts.values():
            if isinstance(spec, dict) and "family" in spec:
                spec["family"] = family
    return out


THEME_FILE = "theme.toml"
FORMAT_KEYS_FILE = DATA_DIR / "theme-keys.json"

# Icon themes tried, in order, when the one a theme names is not installed.
# hicolor is the base every system has; it holds only programs' own icons.
FALLBACK_ICON_THEMES = ["Adwaita", "breeze", "Papirus", "hicolor"]


def fail(message):
    sys.exit(f"themes: {message}")


def user_themes_dir():
    """The user's own themes, which come before the installed ones."""
    data_home = os.environ.get("XDG_DATA_HOME") or Path.home() / ".local" / "share"
    return Path(data_home) / "mavernix" / "themes"


def user_theme_overrides_dir():
    """Per-theme asset overrides (e.g. locally generated logos), layered above
    each matching theme in a chain without shadowing its theme.toml."""
    data_home = os.environ.get("XDG_DATA_HOME") or Path.home() / ".local" / "share"
    return Path(data_home) / "mavernix" / "theme-overrides"


def asset_layers_for_chain(chain):
    """Interleaves any user asset override directory right before each theme
    folder in `chain`, so overrides win over their own theme while child
    themes (and child overrides) still win over base themes."""
    overrides_root = user_theme_overrides_dir()
    layers = []
    for folder in chain:
        if is_safe_name(folder.name):
            override = overrides_root / folder.name
            if override.is_dir() and not override.is_symlink():
                layers.append(override)
        layers.append(folder)
    return layers


def theme_folders():
    """Where themes are looked for: the user's own first, then the installed ones."""
    return [user_themes_dir(), THEMES_DIR]


def joined_themes_dir():
    """Where themes built on another are put together; made anew at every start."""
    cache_home = os.environ.get("XDG_CACHE_HOME") or Path.home() / ".cache"
    return Path(cache_home) / "mavernix" / "joined-themes"


def theme_directory(name):
    """The folder of the theme called `name` as installed, or None if there is none."""
    if not is_safe_name(name):
        return None
    for parent in theme_folders():
        candidate = parent / name
        if (candidate / THEME_FILE).is_file():
            return candidate
    return None


def read_theme(folder):
    try:
        with open(folder / THEME_FILE, "rb") as file:
            return tomllib.load(file)
    except tomllib.TOMLDecodeError as error:
        fail(f"{folder / THEME_FILE}: {error}")


def resolve_base_name(based_on, _seen=None):
    """Resolve `based_on` (a theme name string or fallback list of names)
    to the first available theme name, or the last candidate if none exist."""
    if based_on is None:
        return None
    if isinstance(based_on, str):
        return based_on
    if isinstance(based_on, list):
        candidates = [item for item in based_on if isinstance(item, str) and item]
        if not candidates:
            return None
        for item in candidates:
            if theme_available(item, _seen=_seen):
                return item
        return candidates[-1]
    return None


def theme_chain(name):
    """The folders of the theme and of every theme below it, the theme's own first."""
    chain = []
    while name is not None:
        folder = theme_directory(name)
        if folder is None:
            searched = " or ".join(str(parent) for parent in theme_folders())
            below = f' (below "{chain[-1].name}")' if chain else ""
            fail(f'theme "{name}"{below} not found in {searched}')
        if folder in chain:
            fail(f"{folder / THEME_FILE} is based on itself, through based_on")
        chain.append(folder)
        name = resolve_base_name(read_theme(folder).get("based_on"))
    return chain


def theme_available(name, _seen=None):
    """Whether the theme called `name`, and every theme it is based on, is there."""
    seen = set(_seen) if _seen is not None else set()
    while name is not None:
        folder = theme_directory(name)
        if folder is None or folder in seen:
            return False
        seen.add(folder)
        name = resolve_base_name(read_theme(folder).get("based_on"), _seen=seen)
    return True


def format_tables():
    try:
        format_keys = json.loads(FORMAT_KEYS_FILE.read_text())
    except FileNotFoundError:
        fail(f"{FORMAT_KEYS_FILE} is missing; it is made when the desktop is built")
    return set(format_keys["tables"])


def joined(base, upper, tables, path=""):
    """`upper` laid over `base`: the tables in `tables` key by key, anything else whole."""
    result = dict(base)
    for key, value in upper.items():
        dotted = f"{path}.{key}" if path else key
        if dotted in tables and isinstance(value, dict) and isinstance(result.get(key), dict):
            result[key] = joined(result[key], value, tables, dotted)
        else:
            result[key] = value
    return result


def icon_theme_folders(theme_dir):
    """Where icon themes are looked for, as the icon theme specification
    lists them, the theme's own share/icons/, and every installed theme's
    share/icons/ so users can mix and match across imported eras."""
    data_home = os.environ.get("XDG_DATA_HOME") or Path.home() / ".local" / "share"
    data_dirs = (os.environ.get("XDG_DATA_DIRS") or "/usr/local/share:/usr/share").split(":")
    folders = [Path.home() / ".icons", Path(data_home) / "icons"]
    folders += [Path(folder) / "icons" for folder in data_dirs if folder]
    folders.append(Path(theme_dir) / "share" / "icons")
    seen = set()
    for folder in folders:
        try:
            seen.add(folder.resolve())
        except OSError:
            seen.add(folder)
    for parent in theme_folders():
        if not parent.is_dir():
            continue
        for candidate in sorted(parent.iterdir()):
            icons_dir = candidate / "share" / "icons"
            if not icons_dir.is_dir():
                continue
            try:
                resolved = icons_dir.resolve()
            except OSError:
                resolved = icons_dir
            if resolved not in seen:
                seen.add(resolved)
                folders.append(icons_dir)
    return folders


def link_theme_share(theme_dir, state_share):
    """Builds a merged share/ directory across the active theme and all other
    installed/imported themes (icons/ and sounds/), then atomically repoints
    `state_share` to it. Active theme entries win, then user themes, then
    system themes."""
    state_share = Path(state_share)
    state_share.parent.mkdir(parents=True, exist_ok=True)
    staging = state_share.with_name(f"{state_share.name}.d.{os.getpid()}")
    shutil.rmtree(staging, ignore_errors=True)
    staging.mkdir(parents=True, exist_ok=True)

    has_entries = False
    active_share = Path(theme_dir) / "share" if theme_dir else None
    if active_share is not None and active_share.is_dir():
        for entry in sorted(active_share.iterdir()):
            if entry.name in ("icons", "sounds") and entry.is_dir():
                sub_dir = staging / entry.name
                sub_dir.mkdir(parents=True, exist_ok=True)
                for child in sorted(entry.iterdir()):
                    target = sub_dir / child.name
                    if not target.exists() and not target.is_symlink():
                        target.symlink_to(child.resolve())
                        has_entries = True
            else:
                target = staging / entry.name
                if not target.exists() and not target.is_symlink():
                    target.symlink_to(entry.resolve())
                    has_entries = True

    for parent in theme_folders():
        if not parent.is_dir():
            continue
        for candidate in sorted(parent.iterdir()):
            share = candidate / "share"
            if not share.is_dir():
                continue
            for sub in ("icons", "sounds"):
                src_sub = share / sub
                if not src_sub.is_dir():
                    continue
                dst_sub = staging / sub
                dst_sub.mkdir(parents=True, exist_ok=True)
                for child in sorted(src_sub.iterdir()):
                    target = dst_sub / child.name
                    if not target.exists() and not target.is_symlink():
                        target.symlink_to(child.resolve())
                        has_entries = True

    if not has_entries:
        shutil.rmtree(staging, ignore_errors=True)
        if state_share.is_symlink() or state_share.is_file():
            state_share.unlink()
        elif state_share.is_dir():
            shutil.rmtree(state_share, ignore_errors=True)
    else:
        tmp_link = state_share.with_name(f"{state_share.name}.link.{os.getpid()}")
        if tmp_link.is_symlink() or tmp_link.exists():
            tmp_link.unlink()
        tmp_link.symlink_to(staging.name)
        if state_share.exists() and not state_share.is_symlink() and state_share.is_dir():
            shutil.rmtree(state_share, ignore_errors=True)
        os.replace(tmp_link, state_share)

    prefix = f"{state_share.name}.d."
    for sibling in state_share.parent.iterdir():
        if sibling.name.startswith(prefix) and sibling.name != staging.name and sibling.is_dir():
            shutil.rmtree(sibling, ignore_errors=True)


def sound_pack_folders(theme_dir):
    """Where sound packs are looked for: user sounds, system sounds, the
    theme's own share/sounds/, and every installed theme's share/sounds/."""
    data_home = os.environ.get("XDG_DATA_HOME") or Path.home() / ".local" / "share"
    data_dirs = (os.environ.get("XDG_DATA_DIRS") or "/usr/local/share:/usr/share").split(":")
    folders = [Path(data_home) / "sounds"]
    folders += [Path(folder) / "sounds" for folder in data_dirs if folder]
    if theme_dir:
        folders.append(Path(theme_dir) / "share" / "sounds")
    seen = set()
    for folder in folders:
        try:
            seen.add(folder.resolve())
        except OSError:
            seen.add(folder)
    for parent in theme_folders():
        if not parent.is_dir():
            continue
        for candidate in sorted(parent.iterdir()):
            sounds_dir = candidate / "share" / "sounds"
            if not sounds_dir.is_dir():
                continue
            try:
                resolved = sounds_dir.resolve()
            except OSError:
                resolved = sounds_dir
            if resolved not in seen:
                seen.add(resolved)
                folders.append(sounds_dir)
    return folders


def resolve_icon_theme_candidates(theme_dir, candidates):
    """Return the first installed icon theme name from `candidates`, or None."""
    if not candidates:
        return None
    folders = icon_theme_folders(theme_dir)
    for name in candidates:
        if name and any((folder / name / "index.theme").is_file() for folder in folders):
            return name
    return None


def usable_icon_theme(theme, theme_dir, chosen=None, fallbacks=None):
    """`theme` with its [icons] theme replaced by `chosen`, the one the user
    picked (the config's [icons] theme), if any, or the first installed entry
    in `fallbacks`, and by an installed one if the one wanted is missing, so
    that programs do not show empty squares."""
    folders = icon_theme_folders(theme_dir)

    def installed(name):
        return bool(name) and any((folder / name / "index.theme").is_file() for folder in folders)

    if chosen:
        theme = dict(theme, icons=dict(theme.get("icons", {}), theme=chosen))
    elif fallbacks:
        preferred = next((name for name in fallbacks if installed(name)), None)
        if preferred is not None:
            return dict(theme, icons=dict(theme.get("icons", {}), theme=preferred))

    wanted = theme.get("icons", {}).get("theme")
    if wanted is None:
        return theme

    if installed(wanted):
        return theme
    usable = next((name for name in FALLBACK_ICON_THEMES if installed(name)), "hicolor")
    print(f"themes: the icon theme \"{wanted}\" is not installed; using \"{usable}\" instead",
          file=sys.stderr)
    return dict(theme, icons=dict(theme["icons"], theme=usable))


def usable_sound_pack(theme, theme_dir, chosen=None, fallbacks=None):
    """`theme` with its [sounds] pack resolved from explicit `chosen`, then
    ordered `fallbacks`, then the theme's own pack, then freedesktop."""
    folders = sound_pack_folders(theme_dir)

    def installed(name):
        return bool(name) and any(
            (folder / name / "stereo").is_dir() or (folder / name / "index.theme").is_file()
            for folder in folders
        )

    if chosen and installed(chosen):
        return dict(theme, sounds=dict(theme.get("sounds", {}), pack=chosen))
    if not chosen and fallbacks:
        preferred = next((name for name in fallbacks if installed(name)), None)
        if preferred is not None:
            return dict(theme, sounds=dict(theme.get("sounds", {}), pack=preferred))

    wanted = theme.get("sounds", {}).get("pack")
    if wanted and installed(wanted):
        return theme
    if installed("freedesktop"):
        if wanted:
            return dict(theme, sounds=dict(theme.get("sounds", {}), pack="freedesktop"))
        return theme
    return theme


def link_files(layers, target):
    """Links into `target` what the folders in `layers` hold, the first
    layer's file where several have one. A folder that only one layer has is
    linked whole: an icon theme holds thousands of files."""
    target.mkdir(parents=True, exist_ok=True)
    names = {}
    for layer in reversed(layers):
        for entry in layer.iterdir():
            names.setdefault(entry.name, []).insert(0, entry)
    for name, entries in names.items():
        if name == THEME_FILE:
            continue
        folders = [entry for entry in entries if entry.is_dir()]
        if len(folders) > 1 and len(folders) == len(entries):
            link_files(folders, target / name)
        else:
            (target / name).symlink_to(entries[0].resolve())


def find_theme(name):
    """The folder to read the theme called `name` from; ends the program if
    the theme, or one it is based on, is missing."""
    if not is_safe_name(name):
        fail(f'theme name "{name}" contains invalid characters')
    chain = theme_chain(name)
    layers = asset_layers_for_chain(chain)
    if len(layers) == 1:
        return chain[0]

    tables = format_tables()
    theme = {}
    for folder in reversed(chain):
        theme = joined(theme, read_theme(folder), tables)
    theme.pop("based_on", None)
    joined_toml = toml_text(theme)

    hasher = hashlib.sha256()
    hasher.update(joined_toml.encode("utf-8"))
    for layer in layers:
        hasher.update(f"\0@layer\0{layer}\0".encode("utf-8"))
        for entry in sorted(layer.rglob("*")):
            rel = entry.relative_to(layer).as_posix()
            if rel == THEME_FILE:
                continue
            try:
                if entry.is_file():
                    st = entry.stat()
                    hasher.update(f"\0{rel}\0{st.st_mtime_ns}\0{st.st_size}".encode("utf-8"))
            except OSError:
                continue
    digest = hasher.hexdigest()[:12]

    cache_root = joined_themes_dir()
    folder = cache_root / digest / name
    if folder.is_dir() and (folder / THEME_FILE).is_file():
        return folder

    # Made beside the old one and then put in its place, so a program that
    # reads the theme meanwhile finds the old one whole.
    folder.parent.mkdir(parents=True, exist_ok=True)
    fresh = folder.parent / f"{name}.new.{os.getpid()}"
    shutil.rmtree(fresh, ignore_errors=True)
    link_files(layers, fresh)
    (fresh / THEME_FILE).write_text(joined_toml)
    shutil.rmtree(folder, ignore_errors=True)
    fresh.rename(folder)

    # Clean up legacy flat cache and older digests for this theme.
    legacy = cache_root / name
    if legacy.exists():
        shutil.rmtree(legacy, ignore_errors=True)
    for sibling in cache_root.iterdir():
        if sibling.name == digest or not sibling.is_dir():
            continue
        stale = sibling / name
        if stale.exists():
            shutil.rmtree(stale, ignore_errors=True)
            try:
                if not any(sibling.iterdir()):
                    sibling.rmdir()
            except OSError:
                pass

    return folder


if __name__ == "__main__" and len(sys.argv) == 4 and sys.argv[1] == "--link-share":
    link_theme_share(sys.argv[2], Path(sys.argv[3]))
