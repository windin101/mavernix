"""Syncs the active Mavernix wallpaper, user avatar, era, dark mode, accent
colour, font, and clock format into the SDDM greeter's readable directory.

    python3 sync_greeter.py [SHELL_SETTINGS.json] [--greeter-dir DIR]

Because home directories are often mode 0700, SDDM cannot read wallpapers or
~/.face directly inside $HOME. When --greeter-dir (default
/var/lib/mavernix-greeter) exists and is writable by the user, this copies
the active assets there with mode 0644 and writes theme.conf.user atomically.
If the directory does not exist or is not writable, it exits 0 silently.
"""

import argparse
import json
import os
import pwd
import shutil
import stat
import sys
import tempfile
from pathlib import Path

DEFAULT_GREETER_DIR = Path("/var/lib/mavernix-greeter")
MODERN_PREFIXES = ("big-sur", "monterey", "sonoma", "sequoia", "tahoe", "golden-gate")
ALLOWED_WALLPAPER_EXTS = {".png", ".jpg", ".jpeg", ".webp", ".svg", ".bmp", ".avif"}
MAX_ASSET_BYTES = 64 * 1024 * 1024


def sanitize_ini_value(value):
    return str(value).replace("\r", "").replace("\n", "")


def atomic_write_text(path, text, mode=0o644):
    fd, tmp_name = tempfile.mkstemp(prefix=f".{path.name}.tmp.", dir=str(path.parent))
    try:
        os.fchmod(fd, mode)
        with os.fdopen(fd, "w", encoding="utf-8") as handle:
            handle.write(text)
            handle.flush()
            os.fsync(handle.fileno())
        os.replace(tmp_name, path)
    except Exception:
        if os.path.exists(tmp_name):
            os.unlink(tmp_name)
        raise


def atomic_copy(src, dst, mode=0o644):
    src_fd = os.open(str(src), os.O_RDONLY | os.O_NOFOLLOW | os.O_CLOEXEC)
    try:
        st = os.fstat(src_fd)
        if not stat.S_ISREG(st.st_mode) or st.st_size > MAX_ASSET_BYTES:
            raise OSError(f"Refusing to copy unsafe or oversized asset: {src}")
        fd, tmp_name = tempfile.mkstemp(prefix=f".{dst.name}.tmp.", dir=str(dst.parent))
        try:
            os.fchmod(fd, mode)
            with os.fdopen(src_fd, "rb") as src_f, os.fdopen(fd, "wb") as dst_f:
                src_fd = -1
                shutil.copyfileobj(src_f, dst_f)
                dst_f.flush()
                os.fsync(dst_f.fileno())
            os.replace(tmp_name, dst)
        except Exception:
            if os.path.exists(tmp_name):
                os.unlink(tmp_name)
            raise
    finally:
        if src_fd >= 0:
            os.close(src_fd)


def file_sig(path):
    st = path.stat()
    return [str(path), st.st_mtime_ns, st.st_size]


def load_json(path):
    try:
        data = json.loads(path.read_text())
        return data if isinstance(data, dict) else {}
    except (OSError, ValueError):
        return {}


def _is_within(path, root):
    try:
        path.relative_to(root)
        return True
    except ValueError:
        return False


def _pick_dynamic_pack_frame(pack_dir, dark):
    """Selects a valid image file inside a dynamic wallpaper pack directory."""
    pack_root = pack_dir.resolve()
    metadata_path = pack_root / "metadata.json"
    if metadata_path.is_file():
        meta = load_json(metadata_path)
        preferred = []
        if dark:
            preferred += [meta.get("night"), meta.get("dark")]
        else:
            preferred += [meta.get("day"), meta.get("light")]
        frames = meta.get("frames")
        if isinstance(frames, list) and frames:
            mid = frames[len(frames) // 2]
            for entry in (mid, frames[0]):
                if isinstance(entry, dict):
                    preferred.append(entry.get("file") or entry.get("image") or entry.get("path"))
                elif isinstance(entry, str):
                    preferred.append(entry)
        for rel in preferred:
            if not isinstance(rel, str) or not rel:
                continue
            cand = (pack_root / rel).resolve()
            try:
                if (_is_within(cand, pack_root) and cand.is_file()
                        and cand.suffix.lower() in ALLOWED_WALLPAPER_EXTS
                        and cand.stat().st_size <= MAX_ASSET_BYTES):
                    return cand
            except OSError:
                continue

    try:
        for entry in sorted(pack_root.iterdir()):
            cand = entry.resolve()
            if (_is_within(cand, pack_root) and cand.is_file()
                    and cand.suffix.lower() in ALLOWED_WALLPAPER_EXTS
                    and cand.stat().st_size <= MAX_ASSET_BYTES):
                return cand
    except OSError:
        pass
    return None


def resolve_wallpaper(settings, choices):
    theme_dir = str(settings.get("theme_directory", ""))
    theme_bg = settings.get("theme", {}).get("desktop", {}).get("background", {})
    if not isinstance(theme_bg, dict):
        theme_bg = {}

    desktop_choices = choices.get("desktop")
    if isinstance(desktop_choices, dict) and "picture" in desktop_choices:
        chosen = str(desktop_choices.get("picture") or "")
    else:
        chosen = str(settings.get("config", {}).get("desktop", {}).get("picture") or "")

    desktop = str(settings.get("desktop") or "")
    controls = settings.get("theme", {}).get("controls")
    dark = (isinstance(controls, dict) and bool(controls.get("dark", False))) or desktop.endswith("-dark")

    data_home = os.environ.get("XDG_DATA_HOME")
    trusted_roots = []
    for root in (
        Path(theme_dir) if theme_dir else None,
        (Path(data_home) / "mavernix") if data_home else None,
        Path.home() / ".local" / "share" / "mavernix",
        Path("/usr/share/mavernix"),
        Path("/usr/local/share/mavernix"),
    ):
        if root is None:
            continue
        try:
            trusted_roots.append(root.resolve())
        except OSError:
            continue

    raw_path = chosen or str(theme_bg.get("image") or "")
    resolved = None
    if raw_path:
        candidate = Path(raw_path)
        if not candidate.is_absolute() and theme_dir:
            candidate = Path(theme_dir) / candidate
        elif chosen and candidate.is_absolute():
            try:
                trusted_roots.append(candidate.parent.resolve())
            except OSError:
                pass
        try:
            target = candidate.resolve(strict=True)
            if any(_is_within(target, root) for root in trusted_roots):
                if target.is_dir():
                    resolved = _pick_dynamic_pack_frame(target, dark)
                elif (target.is_file()
                      and target.suffix.lower() in ALLOWED_WALLPAPER_EXTS
                      and target.stat().st_size <= MAX_ASSET_BYTES):
                    resolved = target
        except OSError:
            resolved = None

    bg_color = theme_bg.get("color")
    if not bg_color:
        gradient = theme_bg.get("gradient")
        if isinstance(gradient, list) and gradient:
            bg_color = gradient[0]
    if not isinstance(bg_color, str) or not bg_color:
        bg_color = "#1b2638"

    return resolved, bg_color


def resolve_face(settings):
    account = pwd.getpwuid(os.getuid())
    home = Path(os.environ.get("HOME") or account.pw_dir)
    candidates = [
        home / ".face",
        home / ".face.icon",
        Path("/var/lib/AccountsService/icons") / account.pw_name,
    ]
    configured = settings.get("user", {}).get("picture")
    if configured:
        candidates.insert(0, Path(configured))
    for candidate in candidates:
        try:
            if (not candidate.is_symlink() and candidate.is_file()
                    and candidate.stat().st_size <= MAX_ASSET_BYTES):
                return candidate
        except OSError:
            continue
    return None


def sync(settings_path, greeter_dir):
    greeter_dir = Path(greeter_dir)
    if not greeter_dir.is_dir() or not os.access(greeter_dir, os.W_OK):
        return 0

    settings = load_json(Path(settings_path))
    if not settings:
        return 0

    choices_file = settings.get("user_choices_file")
    choices = load_json(Path(choices_file)) if choices_file else {}

    meta_path = greeter_dir / ".sync-meta.json"
    meta = load_json(meta_path)
    new_meta = {}

    # Wallpaper
    wp_src, bg_color = resolve_wallpaper(settings, choices)
    wp_dst_str = ""
    if wp_src is not None:
        raw_ext = wp_src.suffix.lower()
        if raw_ext in ALLOWED_WALLPAPER_EXTS:
            ext = raw_ext
            wp_dst = greeter_dir / f"wallpaper{ext}"
            sig = file_sig(wp_src)
            if not wp_dst.is_file() or meta.get("wallpaper") != sig or meta.get("wallpaper_file") != wp_dst.name:
                atomic_copy(wp_src, wp_dst, 0o644)
            for old in greeter_dir.glob("wallpaper.*"):
                if old.name != wp_dst.name and old.is_file():
                    try:
                        old.unlink()
                    except OSError:
                        pass
            wp_dst_str = str(wp_dst)
            new_meta["wallpaper"] = sig
            new_meta["wallpaper_file"] = wp_dst.name
        else:
            wp_src = None
    if wp_src is None:
        for old in greeter_dir.glob("wallpaper.*"):
            if old.is_file():
                try:
                    old.unlink()
                except OSError:
                    pass

    # User face avatar
    face_src = resolve_face(settings)
    face_dst = greeter_dir / "face"
    face_dst_str = ""
    if face_src is not None:
        sig = file_sig(face_src)
        if not face_dst.is_file() or meta.get("face") != sig:
            atomic_copy(face_src, face_dst, 0o644)
        face_dst_str = str(face_dst)
        new_meta["face"] = sig
    elif face_dst.is_file():
        try:
            face_dst.unlink()
        except OSError:
            pass

    # Theme metadata
    desktop = str(settings.get("desktop") or "")
    theme = settings.get("theme") if isinstance(settings.get("theme"), dict) else {}
    controls = theme.get("controls") if isinstance(theme.get("controls"), dict) else {}
    fonts = theme.get("fonts") if isinstance(theme.get("fonts"), dict) else {}
    interface_font = fonts.get("interface") if isinstance(fonts.get("interface"), dict) else {}

    era = "modern" if any(desktop.startswith(prefix) for prefix in MODERN_PREFIXES) else "classic"
    dark = bool(controls.get("dark", False)) or desktop.endswith("-dark")
    accent = str(controls.get("highlight_color") or "#007aff")
    font = str(interface_font.get("family") or "Sans")

    panel_choices = choices.get("panel") if isinstance(choices.get("panel"), dict) else {}
    clock_format = str(
        panel_choices.get("clock_format")
        or settings.get("config", {}).get("panel", {}).get("clock_format")
        or "ddd d MMM h:mm AP"
    )

    lines = [
        "[General]",
        f"wallpaper={sanitize_ini_value(wp_dst_str)}",
        f"bgColor={sanitize_ini_value(bg_color)}",
        f"face={sanitize_ini_value(face_dst_str)}",
        f"desktop={sanitize_ini_value(desktop)}",
        f"era={sanitize_ini_value(era)}",
        f"dark={'true' if dark else 'false'}",
        f"accent={sanitize_ini_value(accent)}",
        f"font={sanitize_ini_value(font)}",
        f"clockFormat={sanitize_ini_value(clock_format)}",
        "",
    ]
    atomic_write_text(greeter_dir / "theme.conf.user", "\n".join(lines), 0o644)
    atomic_write_text(meta_path, json.dumps(new_meta, indent=2) + "\n", 0o644)
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument(
        "settings",
        nargs="?",
        default=os.environ.get("DESKTOP_SHELL_SETTINGS") or f"/run/user/{os.getuid()}/mavernix/shell.json",
        help="path to shell.json",
    )
    parser.add_argument(
        "--greeter-dir",
        type=Path,
        default=DEFAULT_GREETER_DIR,
        help="greeter asset directory (default: /var/lib/mavernix-greeter)",
    )
    args = parser.parse_args()
    try:
        return sync(args.settings, args.greeter_dir)
    except OSError as error:
        print(f"sync_greeter: {error}", file=sys.stderr)
        return 0


if __name__ == "__main__":
    raise SystemExit(main())
