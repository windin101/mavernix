#!/usr/bin/env python3
"""Import macOS 27 (Golden Gate) PNG icons from zagnut531/macOS-27-Icons into
local freedesktop icon themes:

    ~/.local/share/icons/GoldenGate        (inherits WhiteSur-light,Adwaita,hicolor)
    ~/.local/share/icons/GoldenGate-dark   (inherits GoldenGate,WhiteSur-dark,Adwaita,hicolor)

The downloaded PNGs are copyrighted Apple artwork and must stay outside git.
"""

from __future__ import annotations

import argparse
import os
import re
import shutil
import subprocess
import tempfile
from pathlib import Path
from urllib.parse import urlparse

from PIL import Image

DEFAULT_CLONE_URL = "https://github.com/zagnut531/macOS-27-Icons.git"
OVERLAY_ORDER = [
    "Beta 1",
    "Beta 2",
    "Beta 3",
    "Beta 4",
    "Beta 5",
    "Beta 6",
    "Beta 7 (Xcode)",
    "27.2",
    "27.3",
    "Apple apps",
    "Creator Studio",
]
SIZES = (48, 128, 256)

# Normalized Apple PNG stem -> list of (category, freedesktop icon names).
ICON_MAP: dict[str, list[tuple[str, list[str]]]] = {
    "finder": [
        ("apps", ["org.kde.dolphin", "system-file-manager", "file-manager", "finder", "nautilus", "thunar", "nemo", "pcmanfm"]),
    ],
    "mail": [
        ("apps", ["mailcraft", "mavernix-mail", "internet-mail", "mail-client", "thunderbird", "org.gnome.Evolution", "kmail"]),
    ],
    "calendar": [
        ("apps", ["mavernix-calendar", "office-calendar", "calendar", "org.gnome.Calendar", "korganizer"]),
    ],
    "contacts": [
        ("apps", ["mavernix-contacts", "addressbook", "x-office-address-book", "contacts", "org.gnome.Contacts", "kaddressbook"]),
    ],
    "reminders": [
        ("apps", ["mavernix-reminders", "gnome-todo", "reminders", "view-pim-tasks", "task-due"]),
    ],
    "notes": [
        ("apps", ["mavernix-notes", "accessories-notes", "notes", "accessories-text-editor", "knotes"]),
    ],
    "news": [
        ("apps", ["mavernix-news", "internet-news-reader", "news"]),
    ],
    "system settings": [
        ("apps", ["mavernix-settings", "preferences-system", "system-settings", "systemsettings", "gnome-control-center", "preferences-desktop"]),
    ],
    "settings": [
        ("apps", ["mavernix-settings", "preferences-system", "system-settings", "systemsettings", "gnome-control-center", "preferences-desktop"]),
    ],
    "app store": [
        ("apps", ["mavernix-app-store", "system-software-install", "org.gnome.Software", "discover", "software-store"]),
    ],
    "terminal": [
        ("apps", ["org.kde.konsole", "foot", "utilities-terminal", "terminal", "alacritty", "kitty", "org.gnome.Terminal", "xfce4-terminal", "mavernix-terminal", "com.apple.Terminal"]),
    ],
    "safari": [
        ("apps", ["web-browser", "internet-web-browser", "safari", "org.gnome.Epiphany", "com.apple.Safari"]),
    ],
    "maps": [
        ("apps", ["mavernix-maps", "maps", "org.gnome.Maps"]),
    ],
    "calculator": [
        ("apps", ["accessories-calculator", "org.gnome.Calculator", "kcalc", "mavernix-calculator"]),
    ],
    "clock": [
        ("apps", ["preferences-system-time", "org.gnome.clocks", "clock"]),
    ],
    "music": [
        ("apps", ["multimedia-audio-player", "org.kde.elisa", "elisa", "rhythmbox", "bandstand", "audio-player"]),
    ],
    "photos": [
        ("apps", ["multimedia-photo-manager", "org.kde.gwenview", "shotwell", "org.gnome.Loupe", "eog"]),
    ],
    "preview": [
        ("apps", ["org.kde.okular", "okular", "gwenview", "evince", "org.gnome.Papers", "document-viewer", "image-viewer"]),
    ],
    "textedit": [
        ("apps", ["mavernix-textedit", "org.kde.kate", "kate", "org.kde.kwrite", "kwrite", "featherpad", "org.gnome.TextEditor"]),
    ],
    "messages": [
        ("apps", ["internet-chat", "chat", "im-message", "com.apple.iChat", "com.apple.MobileSMS"]),
    ],
    "facetime": [
        ("apps", ["camera-video", "video-display", "kamoso"]),
    ],
    "books": [
        ("apps", ["accessories-dictionary", "calibre", "book"]),
    ],
    "activity monitor": [
        ("apps", ["utilities-system-monitor", "org.kde.plasma-systemmonitor", "gnome-system-monitor", "tmog-task-manager"]),
    ],
    "disk utility": [
        ("apps", ["org.gnome.DiskUtility", "drive-harddisk", "partitionmanager", "gparted"]),
    ],
    "system information": [
        ("apps", ["mavernix-about", "help-about", "hwinfo", "dialog-information", "computer"]),
    ],
    "screenshot": [
        ("apps", ["applets-screenshooter", "org.kde.spectacle", "spectacle", "accessories-screenshot"]),
    ],
    "console": [
        ("apps", ["utilities-log-viewer", "ksystemlog"]),
    ],
    "font book": [
        ("apps", ["preferences-desktop-font", "font-manager"]),
    ],
    "spotlight": [
        ("apps", ["system-search", "edit-find"]),
    ],
    "mission control": [
        ("apps", ["preferences-system-windows", "preferences-dock", "view-grid"]),
    ],
    "apps": [
        ("apps", ["view-app-grid"]),
    ],
    "launchpad": [
        ("apps", ["view-app-grid"]),
    ],
    "keychain access": [
        ("apps", ["dialog-password", "seahorse", "kwalletmanager"]),
    ],
    "time machine": [
        ("apps", ["document-open-recent", "backup", "timeshift"]),
    ],
    # Common CoreServices stems (matched only if present in the repo)
    "trashicon": [
        ("places", ["user-trash"]),
    ],
    "fulltrashicon": [
        ("places", ["user-trash-full"]),
    ],
    "genericfoldericon": [
        ("places", ["folder", "inode-directory"]),
    ],
    "homefoldericon": [
        ("places", ["user-home"]),
    ],
    "desktopfoldericon": [
        ("places", ["user-desktop"]),
    ],
    "documentsfoldericon": [
        ("places", ["folder-documents"]),
    ],
    "downloadsfoldericon": [
        ("places", ["folder-download"]),
    ],
    "picturesfoldericon": [
        ("places", ["folder-pictures"]),
    ],
    "musicfoldericon": [
        ("places", ["folder-music"]),
    ],
    "moviefoldericon": [
        ("places", ["folder-videos"]),
    ],
    "applicationsfoldericon": [
        ("places", ["folder-applications"]),
    ],
    "utilitiesfoldericon": [
        ("places", ["folder-utilities"]),
    ],
}

BETA_SUFFIX_RE = re.compile(r"\s*\(beta\s*\d*\)\s*$", re.IGNORECASE)


def normalize_stem(stem: str) -> str:
    cleaned = BETA_SUFFIX_RE.sub("", stem.strip())
    return re.sub(r"\s+", " ", cleaned).lower()


def collect_sources(source_root: Path) -> dict[str, Path]:
    """Walk overlay folders oldest-to-newest so the latest icon wins."""
    resolved: dict[str, Path] = {}
    root_resolved = source_root.resolve()
    for folder_name in OVERLAY_ORDER:
        folder = source_root / folder_name
        if not folder.is_dir():
            continue
        for png in sorted(folder.rglob("*.png")):
            if png.is_symlink() or not png.resolve().is_relative_to(root_resolved):
                continue
            stem_raw = png.stem.strip()
            key = normalize_stem(stem_raw)
            # Prefer exact non-beta names if present in same layer, else latest layer wins.
            if key in resolved and BETA_SUFFIX_RE.search(stem_raw) and not BETA_SUFFIX_RE.search(resolved[key].stem):
                continue
            resolved[key] = png
    return resolved


def write_index_theme(theme_dir: Path, name: str, comment: str, inherits: list[str], dirs: list[tuple[str, int]]) -> None:
    lines = [
        "[Icon Theme]",
        f"Name={name}",
        f"Comment={comment}",
        f"Inherits={','.join(inherits)}",
        "Example=org.kde.dolphin",
        f"Directories={','.join(f'{cat}/{sz}x{sz}' for cat, sz in dirs)}",
        "",
    ]
    for cat, sz in dirs:
        context = "Applications" if cat == "apps" else ("Places" if cat == "places" else "Devices")
        lines += [
            f"[{cat}/{sz}x{sz}]",
            f"Size={sz}",
            f"Context={context}",
            "Type=Fixed",
            "",
        ]
    (theme_dir / "index.theme").write_text("\n".join(lines), encoding="utf-8")


def build_theme(source_root: Path, icons_root: Path) -> tuple[int, list[str]]:
    sources = collect_sources(source_root)
    if not sources:
        raise SystemExit(f"import_macos27_icons: no PNG files found under {source_root}")

    light_dir = icons_root / "GoldenGate"
    dark_dir = icons_root / "GoldenGate-dark"
    if light_dir.exists():
        shutil.rmtree(light_dir)
    if dark_dir.exists():
        shutil.rmtree(dark_dir)
    light_dir.mkdir(parents=True, exist_ok=True)
    dark_dir.mkdir(parents=True, exist_ok=True)

    # Track written canonical names so we don't duplicate aliases or resize twice.
    used_cats: set[str] = set()
    mapped_sources: list[str] = []
    written_primary: dict[tuple[str, str], Path] = {}

    # Preserve exact insertion priority so earlier entries win if two apple stems map to the same name.
    seen_targets: set[tuple[str, str]] = set()
    for apple_key, targets in ICON_MAP.items():
        src = sources.get(apple_key)
        if src is None:
            continue
        mapped_sources.append(f"{apple_key} -> {src.relative_to(source_root)}")
        with Image.open(src) as img:
            rgba = img.convert("RGBA")
            for cat, names in targets:
                fresh_names = [n for n in names if (cat, n) not in seen_targets]
                if not fresh_names:
                    continue
                used_cats.add(cat)
                primary = fresh_names[0]
                for sz in SIZES:
                    out_dir = light_dir / cat / f"{sz}x{sz}"
                    out_dir.mkdir(parents=True, exist_ok=True)
                    primary_path = out_dir / f"{primary}.png"
                    resized = rgba.resize((sz, sz), Image.Resampling.LANCZOS)
                    resized.save(primary_path, optimize=True)
                    written_primary[(cat, primary)] = primary_path
                    seen_targets.add((cat, primary))
                    for alias in fresh_names[1:]:
                        alias_path = out_dir / f"{alias}.png"
                        if alias_path.exists() or alias_path.is_symlink():
                            alias_path.unlink()
                        os.symlink(primary_path.name, alias_path)
                        seen_targets.add((cat, alias))

    # Also inspect CoreServices PNG stems for diagnostics.
    coreservices_found = sorted(
        str(p.relative_to(source_root))
        for p in source_root.rglob("*.png")
        if "CoreServices" in p.parts
    )

    dirs = [(cat, sz) for cat in sorted(used_cats) for sz in SIZES]
    write_index_theme(
        light_dir,
        name="GoldenGate",
        comment="macOS 27 (Golden Gate) local icon theme",
        inherits=["WhiteSur-light", "Adwaita", "hicolor"],
        dirs=dirs,
    )
    write_index_theme(
        dark_dir,
        name="GoldenGate-dark",
        comment="macOS 27 (Golden Gate) local dark icon theme",
        inherits=["WhiteSur-dark", "Adwaita", "hicolor"],
        dirs=dirs,
    )
    # Symlink category folders so GoldenGate-dark inherits WhiteSur-dark directly
    # (freedesktop lookup is depth-first, so inheriting GoldenGate would pull WhiteSur-light).
    for cat in sorted(used_cats):
        cat_link = dark_dir / cat
        if cat_link.exists() or cat_link.is_symlink():
            if cat_link.is_symlink() or cat_link.is_file():
                cat_link.unlink()
            else:
                shutil.rmtree(cat_link)
        os.symlink(f"../GoldenGate/{cat}", cat_link)
    return len(seen_targets), mapped_sources + ([f"[CoreServices found: {len(coreservices_found)} files]"] if coreservices_found else [])


def apply_aliases_to_existing(icons_root: Path) -> int:
    """Create missing symlinks from ICON_MAP in an already-installed GoldenGate theme."""
    light_dir = icons_root / "GoldenGate"
    if not light_dir.is_dir():
        raise SystemExit(f"import_macos27_icons: GoldenGate not installed at {light_dir}")
    added = 0
    for _apple_key, targets in ICON_MAP.items():
        for cat, names in targets:
            cat_dir = light_dir / cat
            if not cat_dir.is_dir():
                continue
            for sz in SIZES:
                sz_dir = cat_dir / f"{sz}x{sz}"
                if not sz_dir.is_dir():
                    continue
                # Pick an existing real PNG (or valid symlink target) in this name group.
                source_name = None
                for name in names:
                    cand = sz_dir / f"{name}.png"
                    if cand.is_file() and not cand.is_symlink():
                        source_name = cand.name
                        break
                if source_name is None:
                    for name in names:
                        cand = sz_dir / f"{name}.png"
                        if cand.exists():
                            source_name = cand.resolve().name
                            break
                if source_name is None or not (sz_dir / source_name).exists():
                    continue
                for name in names:
                    link_path = sz_dir / f"{name}.png"
                    if link_path.exists() or link_path.is_symlink():
                        continue
                    os.symlink(source_name, link_path)
                    added += 1
    subprocess.run(["gtk-update-icon-cache", "-f", "-t", str(light_dir)], capture_output=True, text=True)
    return added


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--source", type=Path, help="Local checkout of zagnut531/macOS-27-Icons")
    parser.add_argument("--clone-url", default=DEFAULT_CLONE_URL, help="Git URL to shallow-clone when --source is omitted")
    parser.add_argument(
        "--icons-dir",
        type=Path,
        default=Path(os.environ.get("XDG_DATA_HOME") or Path.home() / ".local" / "share") / "icons",
        help="Destination icon themes directory",
    )
    parser.add_argument("--keep-source", action="store_true", help="Keep temporary clone instead of removing it")
    parser.add_argument("--apply-aliases", action="store_true",
                        help="Add missing ICON_MAP symlinks to an already-installed GoldenGate theme without cloning")
    args = parser.parse_args()

    if args.apply_aliases:
        added = apply_aliases_to_existing(args.icons_dir)
        print(f"Added {added} aliases in {args.icons_dir / 'GoldenGate'}")
        return

    temp_dir: tempfile.TemporaryDirectory[str] | None = None
    source_root = args.source
    try:
        if source_root is None:
            parsed = urlparse(args.clone_url)
            if (args.clone_url.startswith("-") or parsed.scheme != "https" or not parsed.netloc):
                raise SystemExit(f"import_macos27_icons: refusing non-HTTPS clone URL: {args.clone_url!r}")
            if args.keep_source:
                source_root = Path(tempfile.mkdtemp(prefix="macos-27-icons-"))
            else:
                temp_dir = tempfile.TemporaryDirectory(prefix="macos-27-icons-")
                source_root = Path(temp_dir.name)
            print(f"Cloning {args.clone_url} into {source_root} ...")
            subprocess.run(
                ["git", "-c", "core.symlinks=false", "-c", "protocol.ext.allow=never",
                 "clone", "--depth", "1", "--", args.clone_url, str(source_root)],
                check=True,
            )

        count, details = build_theme(source_root, args.icons_dir)
        print(f"Installed GoldenGate & GoldenGate-dark into {args.icons_dir} ({count} icon entries mapped)")
        for line in details:
            print(f"  {line}")
    finally:
        if temp_dir is not None:
            temp_dir.cleanup()


if __name__ == "__main__":
    main()
