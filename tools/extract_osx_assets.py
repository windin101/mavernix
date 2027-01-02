#!/usr/bin/env python3
"""Extract genuine Apple icons (.icns) and sounds (.aif/.aiff/.caf) from local
OS X disk images into ~/.local/share/icons/<Name> and ~/.local/share/sounds/<Name>.

Uses Mavernix's own theme-installer backend (make_icons.py and make_sounds.py)
with --allow-missing and writes zero copyrighted assets into the git repo.
"""

from __future__ import annotations

import argparse
import bz2
import concurrent.futures
import gzip
import lzma
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

from PIL import Image

REPO_ROOT = Path(__file__).resolve().parent.parent
BACKEND_DIR = REPO_ROOT / "src" / "apps" / "theme-installer" / "backend"
DEFAULT_OSX_DIR = Path("/mnt/storage/Software/Operating Systems/OSX")

WANTED_PATTERNS = ("*.icns", "*Info.plist", "*.aif", "*.aiff", "*.caf")

TIGER_CD1_PACKAGES = ["Essentials.pkg"]
TIGER_CD2_PACKAGES = [
    "AdditionalEssentials.pkg",
    "AddressBook.pkg",
    "Automator.pkg",
    "iCal.pkg",
    "iChat.pkg",
    "iTunes.pkg",
    "Mail.pkg",
    "MediaFiles.pkg",
    "MigrationAssistant.pkg",
    "Safari.pkg",
]

SNOW_LEOPARD_PACKAGES = [
    "BaseSystem.pkg",
    "Essentials.pkg",
    "AdditionalEssentials.pkg",
    "AddressBook.pkg",
    "Automator.pkg",
    "BootCamp.pkg",
    "BSD.pkg",
    "DVDPlayer.pkg",
    "iCal.pkg",
    "iChat.pkg",
    "iTunes.pkg",
    "Mail.pkg",
    "MediaFiles.pkg",
    "Safari.pkg",
]

LION_PACKAGES = [
    "BaseSystemBinaries.pkg",
    "BaseSystemResources.pkg",
    "BSD.pkg",
    "Essentials.pkg",
    "AdditionalEssentials.pkg",
    "AddressBook.pkg",
    "Automator.pkg",
    "BootCamp.pkg",
    "DVDPlayer.pkg",
    "iCal.pkg",
    "iChat.pkg",
    "iTunes.pkg",
    "Mail.pkg",
    "MediaFiles.pkg",
    "MigrationAssistant.pkg",
    "Safari.pkg",
]

APP_ALIASES = {
    # Native apps built for Mavernix (exact .desktop Icon= names)
    "addressbook.png": ("office-address-book.png", "mavernix-contacts.png"),
    "accessories-notes.png": ("mavernix-notes.png", "mavernix-stickies.png", "accessories-text-editor.png"),
    "mavernix-news.png": ("internet-news-reader.png",),
    "internet-news-reader.png": ("mavernix-news.png",),
    "mailcraft.png": ("mavernix-mail.png", "internet-mail.png"),
    "mavernix-calendar.png": ("mavernix-ical.png", "office-calendar.png"),
    "mavernix-contacts.png": ("office-address-book.png",),
    "x-office-address-book.png": ("office-address-book.png",),
    "mavernix-settings.png": ("preferences-system.png",),
    "mavernix-app-store.png": ("system-software-install.png",),
    "mavernix-about.png": ("computer.png", "video-display.png", "preferences-desktop-display.png"),
    "computer.png": ("video-display.png", "preferences-desktop-display.png"),
    # System Preferences pane icons (settings-window.cpp known_panes[])
    "system-search.png": ("preferences-system-search.png",),
    "preferences-system-notifications.png": ("preferences-desktop-notification.png", "dialog-information.png", "internet-mail.png"),
    "help-about.png": ("computer.png", "video-display.png", "preferences-desktop-display.png", "dialog-information.png"),
    "preferences-online-accounts.png": ("internet-mail.png", "preferences-system-network.png"),
    "preferences-plugin.png": ("applications-other.png", "preferences-system.png"),
    "preferences-system-windows.png": ("preferences-desktop-virtual.png", "preferences-dock.png"),
    "printer.png": ("preferences-devices-printer.png",),
    "input-mouse.png": ("input-keyboard.png", "preferences-desktop-keyboard.png"),
    "input-touchpad.png": ("input-mouse.png", "input-keyboard.png", "preferences-desktop-keyboard.png"),
    "applications-other.png": ("folder-applications.png", "system-file-manager.png", "preferences-system.png"),
    "preferences-desktop-display.png": ("video-display.png", "computer.png"),
    "com.apple.iChat.png": ("com.apple.MobileSMS.png", "internet-chat.png"),
    "hwinfo.png": ("com.apple.SystemProfiler.png", "computer.png", "video-display.png"),
    "tmog-task-manager.png": ("utilities-system-monitor.png",),
}

PLACES_ALIASES = {
    "folder-downloads.png": ("folder-download.png", "folder.png"),
    "folder-download.png": ("folder.png",),
    "folder-network.png": ("network-workgroup.png",),
    "folder-root.png": ("../devices/drive-harddisk-root.png", "folder.png"),
    "folder-open.png": ("folder.png",),
}

# Explicit Tiger 10.4 .prefPane icons where 128x128 is a white Finder
# document sheet instead of the real System Preferences icon (which lives at 32x32).
# Excludes real .app icons (preferences-system, preferences-desktop, fonts, color).
TIGER_PREFPANE_FIX_APPS = (
    "preferences-dock.png",
    "preferences-desktop-theme.png",
    "preferences-desktop-wallpaper.png",
    "preferences-desktop-screensaver.png",
    "preferences-desktop-sound.png",
    "preferences-desktop-display.png",
    "preferences-desktop-virtual.png",
    "preferences-desktop-keyboard.png",
    "preferences-desktop-locale.png",
    "preferences-desktop-accessibility.png",
    "preferences-system-power-management.png",
    "preferences-system-bluetooth.png",
    "bluetooth.png",
    "preferences-system-network.png",
    "preferences-system-users.png",
    "system-users.png",
    "preferences-system-startup.png",
    "preferences-system-login.png",
    "preferences-system-time.png",
    "preferences-system-privacy.png",
    "preferences-system-sharing.png",
    "preferences-system-search.png",
    "preferences-devices-printer.png",
)
TIGER_PREFPANE_FIX_DEVICES = (
    "input-keyboard.png",
)

# Classic-era macOS bundle/prefPane renames relative to Mavericks.
CLASSIC_APP_LINKS = {
    "Applications/Calendar.app": "iCal.app",
    "Applications/Contacts.app": "Address Book.app",
    "Applications/Messages.app": "iChat.app",
    "Applications/Notes.app": "Stickies.app",
    "Applications/Utilities/Screenshot.app": "Grab.app",
    "Applications/Utilities/System Profiler.app": "System Information.app",
    "System/Library/CoreServices/Archive Utility.app": "BOMArchiveHelper.app",
    "System/Library/PreferencePanes/PrintAndScan.prefPane": "PrintAndFax.prefPane",
}

CORETYPES_ICON_FALLBACKS = {
    "UtilitiesFolder.icns": "UtilitiesFolderIcon.icns",
    "OpenFolderIcon.icns": "GenericFolderIcon.icns",
}

PREFPANE_ICON_FALLBACKS = {
    "System/Library/PreferencePanes/Appearance.prefPane/Contents/Resources/General.icns": "System/Library/PreferencePanes/Appearance.prefPane",
    "System/Library/PreferencePanes/Bluetooth.prefPane/Contents/Resources/NewBluetoothLogo.icns": "System/Library/PreferencePanes/Bluetooth.prefPane",
    "System/Library/PreferencePanes/Expose.prefPane/Contents/Resources/MissionControlPrefPane.icns": "System/Library/PreferencePanes/Expose.prefPane",
}


MAX_PBZX_CHUNK_BYTES = 64 * 1024 * 1024
MAX_PBZX_CHUNK_OUT_BYTES = 256 * 1024 * 1024
MAX_YAA_BLOB_BYTES = 512 * 1024 * 1024


def _validate_archive_pattern(pattern: str) -> str:
    if (not isinstance(pattern, str) or not pattern or "\0" in pattern
            or pattern.startswith(("-", "@"))):
        raise ValueError(f"unsafe 7z pattern rejected: {pattern!r}")
    return pattern


def _validate_rel_extract_path(rel_path: str) -> str:
    if (not isinstance(rel_path, str) or not rel_path or "\0" in rel_path
            or rel_path.startswith("/") or any(p == ".." for p in re.split(r"[/\\]", rel_path))):
        raise ValueError(f"unsafe extraction path rejected: {rel_path!r}")
    return rel_path


def _sanitize_extracted_tree(root_dir: Path) -> None:
    root_resolved = root_dir.resolve()
    for dirpath, dirnames, filenames in os.walk(root_resolved, followlinks=False):
        base = Path(dirpath)
        for name in list(dirnames) + list(filenames):
            entry = base / name
            if not entry.is_symlink():
                continue
            raw_target = os.readlink(entry)
            resolved = Path(raw_target).resolve() if os.path.isabs(raw_target) else (entry.parent / raw_target).resolve()
            if not resolved.is_relative_to(root_resolved):
                entry.unlink(missing_ok=True)
                if name in dirnames:
                    dirnames.remove(name)


def run_7z_extract(archive: Path, dest: Path, patterns: list[str], *, recursive: bool = False) -> None:
    archive = archive.resolve()
    dest.mkdir(parents=True, exist_ok=True)
    safe_patterns = [_validate_archive_pattern(p) for p in patterns]
    cmd = ["7z", "x", "-y", *(["-r"] if recursive else []), f"-o{dest}", "--", str(archive), *safe_patterns]
    res = subprocess.run(cmd, capture_output=True, text=True)
    if res.returncode not in (0, 1):
        # Return code 1 can be non-fatal warnings in 7z; check if anything fatal happened.
        raise RuntimeError(f"7z failed on {archive} (rc={res.returncode}):\n{res.stderr[-2000:]}\n{res.stdout[-1000:]}")


def unpack_cpio_stream(compressed_path: Path, root_dir: Path) -> None:
    """Decompress a macOS pax/cpio payload and unpack ONLY icon/plist/sound files."""
    data = compressed_path.read_bytes()
    if not data:
        return
    if data.startswith(b"\x1f\x8b"):
        raw = gzip.decompress(data)
    elif data.startswith(b"BZh"):
        raw = bz2.decompress(data)
    elif data.startswith(b"\xfd7zXZ\x00"):
        raw = lzma.decompress(data)
    elif data.startswith(b"pbzx"):
        sys.path.insert(0, str(BACKEND_DIR))
        import installer_image
        with tempfile.NamedTemporaryFile(suffix=".cpio", delete=False) as tf:
            tmp_out = Path(tf.name)
        try:
            installer_image.unpack_pbzx(compressed_path, tmp_out)
            raw = tmp_out.read_bytes()
        finally:
            tmp_out.unlink(missing_ok=True)
    else:
        raw = data

    # Unpack only wanted assets using cpio (fast, preserves directory structure).
    proc = subprocess.run(
        ["cpio", "-id", "--no-absolute-filenames", "--quiet", *WANTED_PATTERNS],
        input=raw,
        cwd=root_dir,
        capture_output=True,
    )
    if proc.returncode not in (0, 1, 2):
        raise RuntimeError(f"cpio failed on {compressed_path} (rc={proc.returncode}): {proc.stderr.decode(errors='replace')[-1000:]}")
    _sanitize_extracted_tree(root_dir)


def extract_xar_pkg_payloads(pkg_files: list[Path], root_dir: Path) -> int:
    extracted = 0
    for pkg in pkg_files:
        if not pkg.is_file():
            continue
        with tempfile.TemporaryDirectory(prefix="osx-pkg-") as td:
            td_path = Path(td)
            pkg = pkg.resolve()
            res = subprocess.run(
                ["7z", "x", "-y", f"-o{td_path}", "--", str(pkg), "Payload", "Payload~", "*.pkg/Payload", "*.pkg/Payload~"],
                capture_output=True, text=True,
            )
            if res.returncode not in (0, 1):
                print(f"  WARN: 7z skipped {pkg.name} (rc={res.returncode})")
                continue
            payloads = sorted(p for p in td_path.rglob("Payload*") if p.is_file())
            for pl in payloads:
                try:
                    unpack_cpio_stream(pl, root_dir)
                    extracted += 1
                except Exception as exc:
                    print(f"  WARN: payload failed in {pkg.name}/{pl.name}: {exc}")
    return extracted


def apply_classic_compat(root_dir: Path) -> None:
    """Create Mavericks-compatible symlinks inside root_dir before make_icons.py runs."""
    for link_rel, target_name in CLASSIC_APP_LINKS.items():
        link_path = root_dir / link_rel
        target_path = link_path.parent / target_name
        if not link_path.exists() and target_path.exists():
            os.symlink(target_name, link_path)

    for icns_rel, pane_rel in PREFPANE_ICON_FALLBACKS.items():
        icns_path = root_dir / icns_rel
        pane_dir = root_dir / pane_rel / "Contents" / "Resources"
        if not icns_path.exists() and pane_dir.is_dir():
            candidates = sorted(pane_dir.glob("*.icns"))
            if candidates:
                os.symlink(candidates[0].name, icns_path)

    coretypes_dir = root_dir / "System" / "Library" / "CoreServices" / "CoreTypes.bundle" / "Contents" / "Resources"
    if coretypes_dir.is_dir():
        for dst_name, src_name in CORETYPES_ICON_FALLBACKS.items():
            dst_path = coretypes_dir / dst_name
            src_path = coretypes_dir / src_name
            if not dst_path.exists() and src_path.exists():
                os.symlink(src_name, dst_path)

    # Also ensure any .aif alert sounds in System/Library/Sounds are visible as .aiff for make_sounds.py.
    sounds_dir = root_dir / "System" / "Library" / "Sounds"
    if sounds_dir.is_dir():
        for aif in sorted(sounds_dir.glob("*.aif")):
            twin = aif.with_suffix(".aiff")
            if not twin.exists():
                os.symlink(aif.name, twin)


def fix_tiger_prefpane_icons(icon_dir: Path) -> int:
    """Replace Tiger's 128x128 Finder-document-sheet prefPane icons with clean
    48x48 and 128x128 upscales from their real 32x32 System Preferences icons."""
    fixed = 0
    for ctx, patterns in (("apps", TIGER_PREFPANE_FIX_APPS), ("devices", TIGER_PREFPANE_FIX_DEVICES)):
        src_dir = icon_dir / "32x32" / ctx
        if not src_dir.is_dir():
            continue
        dst48 = icon_dir / "48x48" / ctx
        dst128 = icon_dir / "128x128" / ctx
        seen: set[Path] = set()
        for pat in patterns:
            for src in sorted(src_dir.glob(pat)):
                if src in seen or src.is_symlink() or not src.is_file():
                    continue
                seen.add(src)
                with Image.open(src) as img:
                    rgba = img.convert("RGBA")
                    dst48.mkdir(parents=True, exist_ok=True)
                    dst128.mkdir(parents=True, exist_ok=True)
                    out48 = dst48 / src.name
                    out128 = dst128 / src.name
                    if out48.is_symlink():
                        out48.unlink()
                    if out128.is_symlink():
                        out128.unlink()
                    rgba.resize((48, 48), Image.Resampling.LANCZOS).save(out48, optimize=True)
                    rgba.resize((128, 128), Image.Resampling.LANCZOS).save(out128, optimize=True)
                    fixed += 1

    # Ensure 48x48/apps and 48x48/devices are registered in index.theme.
    index_path = icon_dir / "index.theme"
    if fixed and index_path.is_file():
        text = index_path.read_text(encoding="utf-8")
        for ctx, context_name in (("apps", "Applications"), ("devices", "Devices")):
            entry = f"48x48/{ctx}"
            if (icon_dir / entry).is_dir() and f"[{entry}]" not in text:
                text = re.sub(
                    r"^(Directories=.*)$",
                    lambda m, e=entry: m.group(1) if e in m.group(1).split(",") else f"{m.group(1)},{e}",
                    text,
                    flags=re.MULTILINE,
                )
                text = text.rstrip() + f"\n\n[{entry}]\nSize=48\nContext={context_name}\nType=Fixed\n"
        index_path.write_text(text, encoding="utf-8")
    return fixed


def post_process_icon_theme(icon_dir: Path, inherits: list[str], theme_name: str = "") -> int:
    """Fix Tiger prefPanes if needed, rewrite Inherits=/MinSize=, and add aliases."""
    if theme_name == "MacOS-Tiger":
        fixed = fix_tiger_prefpane_icons(icon_dir)
        print(f"  replaced {fixed} Tiger 128x128 prefPane sheet icons from 32x32 originals")

    index_path = icon_dir / "index.theme"
    if index_path.is_file():
        text = index_path.read_text(encoding="utf-8")
        text = re.sub(r"^Inherits=.*$", f"Inherits={','.join(inherits)}", text, flags=re.MULTILINE)
        # Allow 48x48 System Preferences overview requests to match 128x128 icons.
        text = re.sub(r"^MinSize=64$", "MinSize=32", text, flags=re.MULTILINE)
        index_path.write_text(text, encoding="utf-8")

    # Run two passes so chained aliases (e.g. help-about -> computer -> video-display) resolve.
    # Never shadow a real icon that already exists in devices/, places/, or status/ of the same size!
    aliases_added = 0
    for _ in range(2):
        for size_dir in sorted(icon_dir.glob("*x*")):
            if not size_dir.is_dir():
                continue
            apps_dir = size_dir / "apps"
            apps_dir.mkdir(exist_ok=True)
            for alias_name, targets in APP_ALIASES.items():
                alias_path = apps_dir / alias_name
                if alias_path.exists() or alias_path.is_symlink():
                    continue
                if any((size_dir / ctx / alias_name).exists() for ctx in ("devices", "places", "status")):
                    continue
                for cand in targets:
                    if (apps_dir / cand).exists():
                        os.symlink(cand, alias_path)
                        aliases_added += 1
                        break
                    linked = False
                    for other_ctx in ("devices", "places", "status"):
                        other_cand = size_dir / other_ctx / cand
                        if other_cand.exists():
                            os.symlink(f"../{other_ctx}/{cand}", alias_path)
                            aliases_added += 1
                            linked = True
                            break
                    if linked:
                        break

    # Populate missing places aliases (e.g. folder-downloads, folder-network, folder-root).
    for _ in range(2):
        for size_dir in sorted(icon_dir.glob("*x*")):
            if not size_dir.is_dir():
                continue
            places_dir = size_dir / "places"
            if not places_dir.is_dir():
                continue
            for alias_name, targets in PLACES_ALIASES.items():
                alias_path = places_dir / alias_name
                if alias_path.exists() or alias_path.is_symlink():
                    continue
                for cand in targets:
                    if (places_dir / cand).exists():
                        os.symlink(cand, alias_path)
                        aliases_added += 1
                        break
    return aliases_added


def install_outputs(work_dir: Path, out_dir: Path, theme_name: str, inherits: list[str], data_home: Path) -> None:
    root_dir = work_dir / "root"
    apply_classic_compat(root_dir)

    icons_out = out_dir / "share" / "icons" / theme_name
    sounds_out = out_dir / "share" / "sounds" / theme_name

    # Run Mavernix's own generators
    res_icons = subprocess.run(
        [sys.executable, str(BACKEND_DIR / "make_icons.py"), str(work_dir), str(out_dir),
         "--theme-name", theme_name, "--allow-missing"],
        capture_output=True, text=True,
    )
    if res_icons.returncode != 0:
        raise RuntimeError(f"make_icons.py failed:\n{res_icons.stderr}\n{res_icons.stdout}")
    print(f"  {res_icons.stdout.strip()}")

    res_sounds = subprocess.run(
        [sys.executable, str(BACKEND_DIR / "make_sounds.py"), str(work_dir), str(out_dir),
         "--theme-name", theme_name, "--allow-missing"],
        capture_output=True, text=True,
    )
    if res_sounds.returncode != 0:
        raise RuntimeError(f"make_sounds.py failed:\n{res_sounds.stderr}\n{res_sounds.stdout}")
    print(f"  {res_sounds.stdout.strip()}")

    aliases = post_process_icon_theme(icons_out, inherits, theme_name=theme_name)
    print(f"  added {aliases} Mavernix app & prefPane icon aliases")

    dest_icons = data_home / "icons" / theme_name
    dest_sounds = data_home / "sounds" / theme_name
    dest_icons.parent.mkdir(parents=True, exist_ok=True)
    dest_sounds.parent.mkdir(parents=True, exist_ok=True)
    if dest_icons.exists():
        shutil.rmtree(dest_icons)
    if dest_sounds.exists():
        shutil.rmtree(dest_sounds)
    shutil.move(str(icons_out), str(dest_icons))
    shutil.move(str(sounds_out), str(dest_sounds))
    print(f"  installed icons  -> {dest_icons}")
    print(f"  installed sounds -> {dest_sounds}")


def extract_tiger(osx_dir: Path, data_home: Path) -> None:
    print("=== Extracting Mac OS X 10.4 Tiger ===")
    cd1 = osx_dir / "Mac_OS_X_tiger_cd01.iso"
    cd2 = osx_dir / "Mac_OS_X_tiger_cd02.iso"
    with tempfile.TemporaryDirectory(prefix="osx-tiger-") as td:
        td_path = Path(td)
        work = td_path / "work"
        root = work / "root"
        root.mkdir(parents=True)
        out = td_path / "out"
        pkgs_tmp = td_path / "pkgs"

        cd1_patterns = [f"Mac OS X Install Disc 1/System/Installation/Packages/{p}/Contents/Archive.pax.gz" for p in TIGER_CD1_PACKAGES]
        print("  reading Tiger CD 1...")
        run_7z_extract(cd1, pkgs_tmp / "cd1", cd1_patterns)

        # Tiger CD1 ships CoreTypes.bundle and core Utilities (Disk Utility, System Profiler, Installer)
        # directly on the disc tree outside Essentials.pkg.
        print("  extracting Tiger CD 1 CoreTypes.bundle and Applications/Utilities...")
        cd1_live = td_path / "cd1_live"
        run_7z_extract(cd1, cd1_live, [
            "Mac OS X Install Disc 1/System/Library/CoreServices/CoreTypes.bundle",
            "Mac OS X Install Disc 1/Applications/Utilities",
        ])
        _sanitize_extracted_tree(cd1_live)
        cd1_root = cd1_live / "Mac OS X Install Disc 1"
        if cd1_root.is_dir():
            for child in cd1_root.iterdir():
                dest = root / child.name
                if child.is_dir():
                    shutil.copytree(child, dest, dirs_exist_ok=True, symlinks=True)
                else:
                    shutil.copy2(child, dest)

        cd2_patterns = [f"Mac OS X Install Disc 2/Packages/{p}/Contents/Archive.pax.gz" for p in TIGER_CD2_PACKAGES]
        print("  reading Tiger CD 2...")
        run_7z_extract(cd2, pkgs_tmp / "cd2", cd2_patterns)

        pax_files = sorted(pkgs_tmp.rglob("Archive.pax.gz"))
        print(f"  unpacking {len(pax_files)} Archive.pax.gz payloads...")
        for pax in pax_files:
            try:
                unpack_cpio_stream(pax, root)
            except Exception as exc:
                print(f"  WARN: {pax.parent.parent.name}: {exc}")

        install_outputs(work, out, "MacOS-Tiger", ["MacOS-SnowLeopard", "MacOS-MountainLion", "Mojave", "Adwaita", "hicolor"], data_home)
        separate_tiger_input_icons(data_home / "icons" / "MacOS-Tiger", data_home / "icons" / "MacOS-SnowLeopard")


def separate_tiger_input_icons(tiger_dir: Path, donor_dir: Path) -> None:
    """Replace Tiger's shared Keyboard/Mouse/Trackpad combo icon with three
    distinct OS X icons from MacOS-SnowLeopard (unlinking any existing symlinks)."""
    sl_devices = donor_dir / "128x128" / "devices"
    mapping = [
        (sl_devices / "input-keyboard.png", [("devices", "input-keyboard.png"), ("apps", "preferences-desktop-keyboard.png"), ("apps", "com.apple.preference.keyboard.png")]),
        (sl_devices / "input-mouse.png", [("devices", "input-mouse.png"), ("apps", "input-mouse.png"), ("apps", "com.apple.preference.mouse.png")]),
        (sl_devices / "input-touchpad.png", [("devices", "input-touchpad.png"), ("apps", "input-touchpad.png"), ("apps", "com.apple.preference.trackpad.png")]),
    ]
    if not tiger_dir.is_dir() or not all(src.is_file() for src, _ in mapping):
        return
    from PIL import Image
    for size in (32, 48, 128):
        for src, targets in mapping:
            img = Image.open(src).convert("RGBA")
            if img.size != (size, size):
                img = img.resize((size, size), Image.Resampling.LANCZOS)
            for cat, name in targets:
                out = tiger_dir / f"{size}x{size}" / cat / name
                out.parent.mkdir(parents=True, exist_ok=True)
                if out.is_symlink() or out.exists():
                    out.unlink()
                img.save(out, optimize=True)
    print(f"  separated Keyboard/Mouse/Touchpad icons in {tiger_dir}")


def extract_ichat_icons(osx_dir: Path, data_home: Path) -> None:
    """Extract only Apple's Aqua iChat.app icon from each retro OS X disc and
    install it as com.apple.iChat.png into the existing MacOS-Tiger,
    MacOS-SnowLeopard, and MacOS-MountainLion icon packs."""
    specs = [
        ("MacOS-Tiger", osx_dir / "Mac_OS_X_tiger_cd02.iso",
         "Mac OS X Install Disc 2/Packages/iChat.pkg/Contents/Archive.pax.gz", "pax"),
        ("MacOS-SnowLeopard", osx_dir / "OSX Snow Leopard.dmg",
         "Mac OS X Install DVD/System/Installation/Packages/iChat.pkg", "xar"),
        ("MacOS-MountainLion", osx_dir / "Mac OS X Lion 10.7.5.dmg",
         "Mac OS X Install ESD/Packages/iChat.pkg", "xar"),
    ]
    for theme_name, image_path, inner_path, kind in specs:
        dest_dir = data_home / "icons" / theme_name
        if not dest_dir.is_dir():
            print(f"Skipping {theme_name}: not installed at {dest_dir}")
            continue
        if not image_path.is_file():
            raise RuntimeError(f"Missing disc image for {theme_name}: {image_path}")
        print(f"=== Extracting iChat icon for {theme_name} ===")
        with tempfile.TemporaryDirectory(prefix=f"osx-ichat-{theme_name}-") as td:
            td_path = Path(td)
            work = td_path / "work"
            root = work / "root"
            root.mkdir(parents=True)
            out = td_path / "out"
            pkgs_tmp = td_path / "pkgs"

            run_7z_extract(image_path, pkgs_tmp, [inner_path])
            if kind == "pax":
                pax_files = sorted(pkgs_tmp.rglob("Archive.pax.gz"))
                if not pax_files:
                    raise RuntimeError(f"No Archive.pax.gz found for {theme_name} ({inner_path})")
                for pax in pax_files:
                    unpack_cpio_stream(pax, root)
            else:
                pkg_files = sorted(pkgs_tmp.rglob("*.pkg"))
                if not pkg_files:
                    raise RuntimeError(f"No iChat.pkg found for {theme_name} ({inner_path})")
                extract_xar_pkg_payloads(pkg_files, root)

            apply_classic_compat(root)
            res = subprocess.run(
                [sys.executable, str(BACKEND_DIR / "make_icons.py"), str(work), str(out),
                 "--theme-name", theme_name, "--allow-missing"],
                capture_output=True, text=True,
            )
            if res.returncode != 0:
                raise RuntimeError(f"make_icons.py failed for {theme_name}:\n{res.stderr}\n{res.stdout}")

            icons_out = out / "share" / "icons" / theme_name
            produced: list[tuple[int, Path]] = []
            for p in sorted(icons_out.glob("*x*/apps/com.apple.iChat.png")):
                size_str = p.parent.parent.name.split("x", 1)[0]
                if size_str.isdigit():
                    produced.append((int(size_str), p))
            if not produced:
                found_icons = [str(p.relative_to(root)) for p in sorted(root.rglob("*.icns"))[:20]]
                raise RuntimeError(
                    f"make_icons.py produced no com.apple.iChat.png for {theme_name}. "
                    f"Extracted .icns files: {found_icons}"
                )

            produced_by_size = {sz: path for sz, path in produced}
            largest_sz, largest_path = max(produced, key=lambda item: item[0])
            largest_img = Image.open(largest_path).convert("RGBA")

            installed_sizes: list[int] = []
            for sz, src_path in sorted(produced):
                target = dest_dir / f"{sz}x{sz}" / "apps" / "com.apple.iChat.png"
                target.parent.mkdir(parents=True, exist_ok=True)
                if target.is_symlink() or target.exists():
                    target.unlink()
                shutil.copy2(src_path, target)
                installed_sizes.append(sz)

            # Fill any remaining <N>x<N>/apps/ directories in the installed pack
            # so no size falls back to Mojave.
            for size_dir in sorted(dest_dir.iterdir()):
                if not size_dir.is_dir():
                    continue
                m = re.match(r"^(\d+)x\1$", size_dir.name)
                if not m:
                    continue
                sz = int(m.group(1))
                if sz in produced_by_size:
                    continue
                apps_dir = size_dir / "apps"
                if not apps_dir.is_dir():
                    continue
                target = apps_dir / "com.apple.iChat.png"
                if target.is_symlink() or target.exists():
                    target.unlink()
                img = largest_img.resize((sz, sz), Image.Resampling.LANCZOS) if largest_img.size != (sz, sz) else largest_img
                img.save(target, optimize=True)
                installed_sizes.append(sz)

            print(f"  installed com.apple.iChat.png (native max {largest_sz}x{largest_sz}) into sizes: {sorted(installed_sizes)}")

        cache_res = subprocess.run(
            ["gtk-update-icon-cache", "-f", "-t", str(dest_dir)],
            capture_output=True, text=True,
        )
        if cache_res.returncode == 0:
            print(f"  updated icon cache for {dest_dir}")
        else:
            print(f"  WARN: gtk-update-icon-cache returned {cache_res.returncode}: {cache_res.stderr.strip()}")


def extract_snow_leopard(osx_dir: Path, data_home: Path) -> None:
    print("=== Extracting Mac OS X 10.6 Snow Leopard ===")
    dmg = osx_dir / "OSX Snow Leopard.dmg"
    with tempfile.TemporaryDirectory(prefix="osx-sl-") as td:
        td_path = Path(td)
        work = td_path / "work"
        root = work / "root"
        root.mkdir(parents=True)
        out = td_path / "out"
        pkgs_tmp = td_path / "pkgs"

        patterns = [f"Mac OS X Install DVD/System/Installation/Packages/{p}" for p in SNOW_LEOPARD_PACKAGES]
        print("  reading Snow Leopard DMG (single pass)...")
        run_7z_extract(dmg, pkgs_tmp, patterns)

        pkg_files = sorted(pkgs_tmp.rglob("*.pkg"))
        print(f"  unpacking {len(pkg_files)} XAR packages...")
        count = extract_xar_pkg_payloads(pkg_files, root)
        print(f"  unpacked {count} payloads")

        install_outputs(work, out, "MacOS-SnowLeopard", ["MacOS-MountainLion", "Mojave", "Adwaita", "hicolor"], data_home)


def extract_mountain_lion(osx_dir: Path, data_home: Path) -> None:
    print("=== Extracting Mac OS X 10.7.5 Lion -> MacOS-MountainLion ===")
    dmg = osx_dir / "Mac OS X Lion 10.7.5.dmg"
    with tempfile.TemporaryDirectory(prefix="osx-lion-") as td:
        td_path = Path(td)
        work = td_path / "work"
        root = work / "root"
        root.mkdir(parents=True)
        out = td_path / "out"
        stage = td_path / "stage"

        patterns = ["Mac OS X Install ESD/BaseSystem.dmg"] + [
            f"Mac OS X Install ESD/Packages/{p}" for p in LION_PACKAGES
        ]
        print("  reading Lion 10.7.5 DMG (single pass)...")
        run_7z_extract(dmg, stage, patterns)

        base_dmgs = list(stage.rglob("BaseSystem.dmg"))
        if base_dmgs:
            print("  mining BaseSystem.dmg for icons/sounds...")
            bs_tmp = td_path / "bs"
            run_7z_extract(base_dmgs[0], bs_tmp, list(WANTED_PATTERNS), recursive=True)
            _sanitize_extracted_tree(bs_tmp)
            # Merge extracted BaseSystem root into work/root
            for child in bs_tmp.iterdir():
                if child.is_dir():
                    for p in child.iterdir():
                        dest = root / p.name
                        shutil.copytree(p, dest, dirs_exist_ok=True, symlinks=True) if p.is_dir() else shutil.copy2(p, dest)

        pkg_files = sorted(stage.rglob("*.pkg"))
        print(f"  unpacking {len(pkg_files)} XAR packages...")
        count = extract_xar_pkg_payloads(pkg_files, root)
        print(f"  unpacked {count} payloads")

        install_outputs(work, out, "MacOS-MountainLion", ["Mojave", "Adwaita", "hicolor"], data_home)


def install_dark_variant(light_dir: Path, dark_dir: Path, inherits: list[str]) -> None:
    """Create a depth-first-safe dark variant icon theme that symlinks size dirs
    to the light theme and sets Inherits= to dark fallback themes directly."""
    if dark_dir.exists() or dark_dir.is_symlink():
        shutil.rmtree(dark_dir) if dark_dir.is_dir() and not dark_dir.is_symlink() else dark_dir.unlink()
    dark_dir.mkdir(parents=True, exist_ok=True)
    for child in sorted(light_dir.iterdir()):
        if child.is_dir() and re.match(r"^\d+x\d+(@\d+)?$", child.name):
            os.symlink(f"../{light_dir.name}/{child.name}", dark_dir / child.name)
    index_path = light_dir / "index.theme"
    if index_path.is_file():
        text = index_path.read_text(encoding="utf-8")
        text = re.sub(r"^Name=.*$", f"Name={dark_dir.name}", text, flags=re.MULTILINE)
        text = re.sub(r"^Inherits=.*$", f"Inherits={','.join(inherits)}", text, flags=re.MULTILINE)
        (dark_dir / "index.theme").write_text(text, encoding="utf-8")
    print(f"  installed dark variant -> {dark_dir}")


class _PbzxChunkReader:
    """Streaming reader over an Apple pbzx stream (XZ or raw chunks)."""

    def __init__(self, stream):
        self._stream = stream
        self._buf = bytearray()
        self._pos = 0
        self._eof = False
        hdr = stream.read(12)
        if len(hdr) < 12 or hdr[:4] != b"pbzx":
            raise ValueError(f"invalid pbzx header: {hdr[:4]!r}")

    def _refill(self) -> bool:
        if self._eof:
            return False
        ch = self._stream.read(16)
        if len(ch) < 16:
            self._eof = True
            return False
        _flags, comp_len = struct.unpack(">QQ", ch)
        if comp_len == 0:
            self._eof = True
            return False
        if comp_len > MAX_PBZX_CHUNK_BYTES:
            raise ValueError(f"pbzx chunk too large ({comp_len} bytes)")
        data = self._stream.read(comp_len)
        if len(data) < comp_len:
            raise ValueError(f"truncated pbzx chunk (wanted {comp_len}, got {len(data)})")
        if data.startswith(b"\xfd7zXZ\x00"):
            dec = lzma.LZMADecompressor()
            out = dec.decompress(data, max_length=MAX_PBZX_CHUNK_OUT_BYTES)
            if not dec.eof:
                raise ValueError("pbzx XZ chunk exceeds decompressed size limit")
        elif data[:4] in (b"bvx2", b"bvx1", b"bvxn", b"bvx-"):
            raise ValueError(f"unsupported LZFSE pbzx chunk magic {data[:4]!r}")
        else:
            out = data
        if self._pos >= len(self._buf):
            self._buf = bytearray(out)
            self._pos = 0
        else:
            self._buf = bytearray(self._buf[self._pos:]) + out
            self._pos = 0
        return True

    def read_exact(self, n: int) -> bytes | None:
        while len(self._buf) - self._pos < n:
            if not self._refill():
                if self._pos >= len(self._buf):
                    return None
                raise ValueError(f"unexpected EOF in YAA1 stream (wanted {n}, have {len(self._buf) - self._pos})")
        out = bytes(self._buf[self._pos:self._pos + n])
        self._pos += n
        return out

    def skip(self, n: int) -> None:
        remaining = n
        while remaining > 0:
            avail = len(self._buf) - self._pos
            if avail >= remaining:
                self._pos += remaining
                return
            remaining -= avail
            self._pos = len(self._buf)
            if not self._refill():
                raise ValueError(f"unexpected EOF while skipping {n} bytes ({remaining} left)")

    def copy_to(self, out_file, n: int) -> None:
        remaining = n
        while remaining > 0:
            avail = len(self._buf) - self._pos
            if avail == 0:
                if not self._refill():
                    raise ValueError(f"unexpected EOF while writing {n} bytes ({remaining} left)")
                continue
            take = min(avail, remaining)
            out_file.write(memoryview(self._buf)[self._pos:self._pos + take])
            self._pos += take
            remaining -= take


def _parse_yaa_fields(header_body: bytes) -> tuple[dict[str, object], list[tuple[str, int]]]:
    fields: dict[str, object] = {}
    blobs: list[tuple[str, int]] = []
    fpos = 0
    end = len(header_body)
    while fpos + 4 <= end:
        key = header_body[fpos:fpos + 3].decode("ascii", "replace")
        ft = chr(header_body[fpos + 3])
        fpos += 4
        if ft == "1":
            val: object = header_body[fpos]
            fpos += 1
        elif ft == "2":
            val = struct.unpack_from("<H", header_body, fpos)[0]
            fpos += 2
        elif ft == "4":
            val = struct.unpack_from("<I", header_body, fpos)[0]
            fpos += 4
        elif ft == "8":
            val = struct.unpack_from("<Q", header_body, fpos)[0]
            fpos += 8
        elif ft == "P":
            slen = struct.unpack_from("<H", header_body, fpos)[0]
            fpos += 2
            val = header_body[fpos:fpos + slen].decode("utf-8", "replace")
            fpos += slen
        elif ft == "A":
            blen = struct.unpack_from("<H", header_body, fpos)[0]
            fpos += 2
            val = blen
            blobs.append((key, blen))
        elif ft == "B":
            blen = struct.unpack_from("<I", header_body, fpos)[0]
            fpos += 4
            val = blen
            blobs.append((key, blen))
        elif ft == "C":
            blen = struct.unpack_from("<Q", header_body, fpos)[0]
            fpos += 8
            val = blen
            blobs.append((key, blen))
        elif ft == "F":
            val = True
        elif ft == "H":
            val = header_body[fpos:fpos + 20]
            fpos += 20
        elif ft == "G":
            val = header_body[fpos:fpos + 32]
            fpos += 32
        elif ft == "I":
            val = header_body[fpos:fpos + 64]
            fpos += 64
        elif ft == "T":
            val = struct.unpack_from("<qi", header_body, fpos)
            fpos += 12
        elif ft == "S":
            val = struct.unpack_from("<q", header_body, fpos)[0]
            fpos += 8
        else:
            raise ValueError(f"unknown YAA1 field type {ft!r} for key {key!r}")
        fields[key] = val
    return fields, blobs


def is_wanted_bigsur_path(rel_path: str) -> bool:
    if not rel_path or rel_path.startswith("/") or ".." in Path(rel_path).parts:
        return False
    lower = rel_path.lower()
    if lower.endswith(".icns"):
        return True
    if lower.endswith((
        ".app/contents/info.plist",
        ".prefpane/contents/info.plist",
        ".bundle/contents/info.plist",
        ".app/contents/resources/assets.car",
        ".prefpane/contents/resources/assets.car",
    )):
        return True
    if rel_path.startswith("System/Library/Sounds/") and lower.endswith((".aif", ".aiff", ".caf")):
        return True
    if (
        rel_path.startswith("System/Library/Components/CoreAudio.component/Contents/SharedSupport/SystemSounds/")
        and lower.endswith((".aif", ".aiff", ".caf"))
    ):
        return True
    if (
        rel_path.startswith("System/Library/LoginPlugins/BezelServices.loginPlugin/Contents/Resources/")
        and lower.endswith((".aif", ".aiff", ".caf"))
    ):
        return True
    if rel_path == "System/Library/PrivateFrameworks/ToneLibrary.framework/Versions/A/Resources/AlertTones/sms-received1.caf":
        return True
    return False


def _extract_bigsur_payload_worker(args: tuple[str, str, str]) -> tuple[str, int, int, list[tuple[str, str]]]:
    zip_path_str, member_name, root_str = args
    root_dir = Path(root_str)
    files_written = 0
    bytes_written = 0
    symlinks: list[tuple[str, str]] = []
    with zipfile.ZipFile(zip_path_str) as zf:
        with zf.open(member_name) as stream:
            reader = _PbzxChunkReader(stream)
            while True:
                prefix = reader.read_exact(6)
                if prefix is None:
                    break
                magic = prefix[:4]
                if magic not in (b"YAA1", b"AA01"):
                    raise ValueError(f"{member_name}: unexpected YAA magic {magic!r}")
                hlen = struct.unpack_from("<H", prefix, 4)[0]
                if hlen < 6:
                    raise ValueError(f"{member_name}: invalid YAA header length {hlen}")
                hbody = reader.read_exact(hlen - 6)
                if hbody is None:
                    raise ValueError(f"{member_name}: truncated YAA header")
                fields, blobs = _parse_yaa_fields(hbody)
                typ = fields.get("TYP")
                pat = str(fields.get("PAT", ""))
                wanted = is_wanted_bigsur_path(pat)
                root_resolved = root_dir.resolve()
                if typ == ord("L") and wanted and "LNK" in fields:
                    _validate_rel_extract_path(pat)
                    symlinks.append((pat, str(fields["LNK"])))
                if typ == ord("F") and wanted:
                    _validate_rel_extract_path(pat)
                    target = root_dir / pat
                    if not (target.parent.resolve() / target.name).is_relative_to(root_resolved):
                        raise ValueError(f"{member_name}: YAA path escapes root: {pat!r}")
                    target.parent.mkdir(parents=True, exist_ok=True)
                    wrote_dat = False
                    for bkey, blen in blobs:
                        if blen > MAX_YAA_BLOB_BYTES:
                            raise ValueError(f"{member_name}: YAA blob too large ({blen} bytes)")
                        if bkey == "DAT" and blen >= 0:
                            with open(target, "wb") as out_f:
                                reader.copy_to(out_f, blen)
                            bytes_written += blen
                            files_written += 1
                            wrote_dat = True
                        else:
                            reader.skip(blen)
                    if not wrote_dat:
                        # Some zero-byte entries may omit DAT.
                        pass
                else:
                    for _bkey, blen in blobs:
                        if blen > 0:
                            reader.skip(blen)
    return member_name, files_written, bytes_written, symlinks


def extract_big_sur_payloads(zip_path: Path, root_dir: Path) -> tuple[int, int]:
    root_dir.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(zip_path) as zf:
        payloads = sorted(
            n for n in zf.namelist()
            if re.fullmatch(r"AssetData/payloadv2/payload\.\d+", n)
        )
    if not payloads:
        raise RuntimeError(f"no AssetData/payloadv2/payload.* entries in {zip_path}")
    print(f"  scanning {len(payloads)} pbzx/YAA1 payload streams in parallel...")
    total_files = 0
    total_bytes = 0
    all_symlinks: list[tuple[str, str]] = []
    worker_count = min(len(payloads), max(2, min(12, (os.cpu_count() or 4))))
    with concurrent.futures.ProcessPoolExecutor(max_workers=worker_count) as pool:
        tasks = [(str(zip_path), name, str(root_dir)) for name in payloads]
        for member_name, nfiles, nbytes, symlinks in pool.map(_extract_bigsur_payload_worker, tasks):
            total_files += nfiles
            total_bytes += nbytes
            all_symlinks.extend(symlinks)
            if nfiles:
                print(f"    {Path(member_name).name}: {nfiles} files ({nbytes / (1024 * 1024):.1f} MiB)")
    root_resolved = root_dir.resolve()
    skipped_links = 0
    for rel_pat, link_target in all_symlinks:
        try:
            _validate_rel_extract_path(rel_pat)
        except ValueError:
            skipped_links += 1
            continue
        link_path = root_dir / rel_pat
        if link_path.exists() or link_path.is_symlink():
            continue
        if (not link_target or "\0" in link_target or os.path.isabs(link_target)
                or not (link_path.parent / link_target).resolve().is_relative_to(root_resolved)):
            print(f"  WARN: skipped escaping symlink {rel_pat} -> {link_target}")
            skipped_links += 1
            continue
        link_path.parent.mkdir(parents=True, exist_ok=True)
        os.symlink(link_target, link_path)
    print(f"  extracted {total_files} files ({total_bytes / (1024 * 1024):.1f} MiB) and {len(all_symlinks) - skipped_links} symlinks")
    return total_files, total_bytes


def extract_big_sur(
    osx_dir: Path,
    data_home: Path,
    staged_zip: Path | None = None,
    keep_root: Path | None = None,
) -> None:
    print("=== Extracting macOS 11 Big Sur -> MacOS-BigSur + MacOS-Modern ===")
    iso = osx_dir / "MacOSBigSur.iso"
    with tempfile.TemporaryDirectory(prefix="osx-bigsur-") as td:
        td_path = Path(td)
        if staged_zip is not None:
            zip_path = staged_zip
            print(f"  using staged OTA zip: {zip_path}")
        else:
            stage = td_path / "stage"
            dmg_rel = "Install macOS Big Sur/Install macOS Big Sur.app/Contents/SharedSupport/SharedSupport.dmg"
            print("  extracting SharedSupport.dmg from MacOSBigSur.iso...")
            run_7z_extract(iso, stage, [dmg_rel])
            dmg_path = (stage / dmg_rel).resolve()
            zip_members = subprocess.run(
                ["7z", "l", "-ba", "-slt", "--", str(dmg_path)],
                capture_output=True, text=True, check=True,
            ).stdout
            matches = re.findall(
                r"^Path = (Shared Support/com_apple_MobileAsset_MacSoftwareUpdate/[^/\n]+\.zip)$",
                zip_members, flags=re.MULTILINE,
            )
            if not matches:
                raise RuntimeError("could not find MacSoftwareUpdate zip inside SharedSupport.dmg")
            _validate_rel_extract_path(matches[0])
            print(f"  extracting {matches[0]} from SharedSupport.dmg...")
            run_7z_extract(dmg_path, stage, [matches[0]])
            dmg_path.unlink(missing_ok=True)
            zip_path = stage / matches[0]

        work = keep_root if keep_root is not None else td_path / "work"
        root = work / "root"
        extract_big_sur_payloads(zip_path, root)

        if keep_root is not None:
            print(f"  stopped after root extraction (--keep-root {keep_root})")
            return

        build_big_sur_outputs(work, td_path / "out", data_home)


def apply_big_sur_compat(root_dir: Path) -> None:
    """Create Mavericks-compatible symlinks for macOS 11 Big Sur paths."""
    safari_src = root_dir / "System/Library/Templates/Data/Applications/Safari.app"
    safari_dst = root_dir / "Applications/Safari.app"
    if not safari_dst.exists() and safari_src.is_dir():
        safari_dst.parent.mkdir(parents=True, exist_ok=True)
        os.symlink("../System/Library/Templates/Data/Applications/Safari.app", safari_dst)

    caution_dst = root_dir / "System/Library/CoreServices/CoreTypes.bundle/Contents/Resources/AlertCautionIcon.icns"
    caution_src = root_dir / "System/Library/Frameworks/Carbon.framework/Versions/A/Frameworks/Print.framework/Versions/A/Plugins/PMProxy.bundle/Contents/Resources/AlertCautionIcon.icns"
    if not caution_dst.exists() and caution_src.is_file():
        caution_dst.parent.mkdir(parents=True, exist_ok=True)
        os.symlink(os.path.relpath(caution_src, caution_dst.parent), caution_dst)

    # Big Sur stores the genuine Notifications and Internet Accounts prefPane icons
    # in Assets.car rather than standalone CoreTypes/Mail icons.
    # Let post_process_big_sur() overlay those extracted icons onto the theme.


def overlay_car_prefpane_icon(root_dir: Path, icons_out: Path, pane_name: str, target_names: list[str]) -> bool:
    car_path = root_dir / "System/Library/PreferencePanes" / pane_name / "Contents/Resources/Assets.car"
    if not car_path.is_file():
        return False
    sys.path.insert(0, str(BACKEND_DIR))
    import make_icons
    with tempfile.TemporaryDirectory(prefix="bs-car-") as td:
        by_size = make_icons.extract_car_sizes(car_path, Path(td))
        if not by_size:
            return False
        # Remove any pre-existing files/symlinks for these names across ALL sizes
        # (including 512x512) so Qt/GTK never picks a stale un-overlaid icon.
        for size_dir in sorted(icons_out.glob("*x*")):
            apps_dir = size_dir / "apps"
            if not apps_dir.is_dir():
                continue
            for name in target_names:
                stale = apps_dir / name
                if stale.is_symlink() or stale.is_file():
                    stale.unlink()
        best_size = max(by_size)
        with Image.open(by_size[best_size]) as master_img:
            master = master_img.convert("RGBA")
            for size in (16, 32, 48, 64, 128, 256):
                if size > max(256, best_size):
                    continue
                dst_dir = icons_out / f"{size}x{size}" / "apps"
                dst_dir.mkdir(parents=True, exist_ok=True)
                rendered = master if size == best_size else master.resize((size, size), Image.Resampling.LANCZOS)
                src_path = by_size.get(size)
                for name in target_names:
                    dst = dst_dir / name
                    if dst.is_symlink() or dst.is_file():
                        dst.unlink()
                    if src_path is not None and size == best_size:
                        shutil.copy2(src_path, dst)
                    else:
                        rendered.save(dst, optimize=True)
        return True


def build_big_sur_outputs(work: Path, out_dir: Path, data_home: Path) -> None:
    root_dir = work / "root"
    apply_big_sur_compat(root_dir)
    apply_classic_compat(root_dir)

    icons_out = out_dir / "share" / "icons" / "MacOS-BigSur"
    sounds_out = out_dir / "share" / "sounds" / "MacOS-Modern"

    res_icons = subprocess.run(
        [sys.executable, str(BACKEND_DIR / "make_icons.py"), str(work), str(out_dir),
         "--theme-name", "MacOS-BigSur", "--allow-missing"],
        capture_output=True, text=True,
    )
    if res_icons.returncode != 0:
        raise RuntimeError(f"make_icons.py failed:\n{res_icons.stderr}\n{res_icons.stdout}")
    print(f"  {res_icons.stdout.strip()}")

    # Overlay Big Sur's dedicated Notifications, Internet Accounts, Battery, and Extensions prefPane icons.
    for pane_name, targets in (
        ("Notifications.prefPane", ["preferences-system-notifications.png", "preferences-desktop-notification.png"]),
        ("InternetAccounts.prefPane", ["preferences-online-accounts.png"]),
        ("Battery.prefPane", ["preferences-system-power-management.png"]),
        ("Extensions.prefPane", ["preferences-plugin.png"]),
    ):
        if overlay_car_prefpane_icon(root_dir, icons_out, pane_name, targets):
            print(f"  overlaid {pane_name} -> {', '.join(targets)}")

    res_sounds = subprocess.run(
        [sys.executable, str(BACKEND_DIR / "make_sounds.py"), str(work), str(out_dir),
         "--theme-name", "MacOS-Modern", "--allow-missing"],
        capture_output=True, text=True,
    )
    if res_sounds.returncode != 0:
        raise RuntimeError(f"make_sounds.py failed:\n{res_sounds.stderr}\n{res_sounds.stdout}")
    print(f"  {res_sounds.stdout.strip()}")

    aliases = post_process_icon_theme(
        icons_out, ["WhiteSur-light", "Adwaita", "hicolor"], theme_name="MacOS-BigSur"
    )
    print(f"  added {aliases} Mavernix app & prefPane icon aliases")

    dest_icons = data_home / "icons" / "MacOS-BigSur"
    dest_icons_dark = data_home / "icons" / "MacOS-BigSur-dark"
    dest_sounds = data_home / "sounds" / "MacOS-Modern"
    dest_icons.parent.mkdir(parents=True, exist_ok=True)
    dest_sounds.parent.mkdir(parents=True, exist_ok=True)
    if dest_icons.exists():
        shutil.rmtree(dest_icons)
    if dest_sounds.exists():
        shutil.rmtree(dest_sounds)
    shutil.move(str(icons_out), str(dest_icons))
    shutil.move(str(sounds_out), str(dest_sounds))
    print(f"  installed icons  -> {dest_icons}")
    install_dark_variant(dest_icons, dest_icons_dark, ["WhiteSur-dark", "Adwaita", "hicolor"])
    print(f"  installed sounds -> {dest_sounds}")


def sync_catalina_safari(data_home: Path) -> int:
    """Copy Mojave's identical Safari icon into Catalina if Catalina lacks it."""
    mojave_dir = data_home / "mavernix" / "themes" / "mojave" / "share" / "icons" / "Mojave"
    catalina_dir = data_home / "mavernix" / "themes" / "catalina" / "share" / "icons" / "Catalina"
    if not mojave_dir.is_dir() or not catalina_dir.is_dir():
        return 0
    safari_aliases = (
        "web-browser.png",
        "firefox.png",
        "chromium.png",
        "org.mozilla.firefox.png",
        "org.gnome.Epiphany.png",
        "org.kde.falkon.png",
    )
    updated = 0
    for size_dir in sorted(mojave_dir.glob("*x*")):
        if not size_dir.is_dir():
            continue
        src = size_dir / "apps" / "com.apple.Safari.png"
        if not src.is_file():
            continue
        dst_apps = catalina_dir / size_dir.name / "apps"
        if not dst_apps.is_dir():
            continue
        dst_safari = dst_apps / "com.apple.Safari.png"
        if not dst_safari.exists() and not dst_safari.is_symlink():
            shutil.copy2(src, dst_safari)
            updated += 1
        if dst_safari.exists():
            for alias in safari_aliases:
                alias_path = dst_apps / alias
                if not alias_path.exists() and not alias_path.is_symlink():
                    os.symlink("com.apple.Safari.png", alias_path)
                    updated += 1
    if updated:
        subprocess.run(["gtk-update-icon-cache", "-f", "-t", str(catalina_dir)], capture_output=True, text=True)
    return updated


def fix_installed(data_home: Path) -> None:
    targets = [
        ("MacOS-Tiger", ["MacOS-SnowLeopard", "MacOS-MountainLion", "Mojave", "Adwaita", "hicolor"]),
        ("MacOS-SnowLeopard", ["MacOS-MountainLion", "Mojave", "Adwaita", "hicolor"]),
        ("MacOS-MountainLion", ["Mojave", "Adwaita", "hicolor"]),
        ("MacOS-BigSur", ["WhiteSur-light", "Adwaita", "hicolor"]),
    ]
    for name, inherits in targets:
        icon_dir = data_home / "icons" / name
        if not icon_dir.is_dir():
            print(f"Skipping {name}: not installed at {icon_dir}")
            continue
        print(f"=== Post-processing {name} ===")
        aliases = post_process_icon_theme(icon_dir, inherits, theme_name=name)
        print(f"  added {aliases} aliases in {icon_dir}")
    separate_tiger_input_icons(data_home / "icons" / "MacOS-Tiger", data_home / "icons" / "MacOS-SnowLeopard")
    bigsur_light = data_home / "icons" / "MacOS-BigSur"
    if bigsur_light.is_dir():
        install_dark_variant(bigsur_light, data_home / "icons" / "MacOS-BigSur-dark", ["WhiteSur-dark", "Adwaita", "hicolor"])
    synced = sync_catalina_safari(data_home)
    print(f"  synced {synced} Catalina Safari icon entries from Mojave")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--era", choices=("tiger", "snow-leopard", "mountain-lion", "big-sur", "all"))
    parser.add_argument("--fix-installed", action="store_true",
                        help="Fix Tiger prefPane sheets and refresh aliases on already-installed themes")
    parser.add_argument("--extract-ichat", action="store_true",
                        help="Extract only Apple's Aqua iChat icon from retro OS X discs into installed packs")
    parser.add_argument("--staged-zip", type=Path, default=None,
                        help="Use an already-extracted Big Sur MacSoftwareUpdate .zip")
    parser.add_argument("--keep-root", type=Path, default=None,
                        help="Extract Big Sur root/ into this path and stop for inspection")
    parser.add_argument("--build-bigsur-from-root", type=Path, default=None,
                        help="Build MacOS-BigSur + MacOS-Modern from an existing extracted WORK dir")
    parser.add_argument("--osx-dir", type=Path, default=DEFAULT_OSX_DIR)
    parser.add_argument(
        "--data-home",
        type=Path,
        default=Path(os.environ.get("XDG_DATA_HOME") or Path.home() / ".local" / "share"),
    )
    args = parser.parse_args()

    if args.fix_installed:
        fix_installed(args.data_home)
        return
    if args.extract_ichat:
        extract_ichat_icons(args.osx_dir, args.data_home)
        return
    if args.build_bigsur_from_root is not None:
        with tempfile.TemporaryDirectory(prefix="osx-bigsur-build-") as td:
            build_big_sur_outputs(args.build_bigsur_from_root, Path(td) / "out", args.data_home)
        return
    if not args.era:
        parser.error("specify --era, --fix-installed, or --extract-ichat")

    eras = ("tiger", "snow-leopard", "mountain-lion", "big-sur") if args.era == "all" else (args.era,)
    for era in eras:
        if era == "tiger":
            extract_tiger(args.osx_dir, args.data_home)
        elif era == "snow-leopard":
            extract_snow_leopard(args.osx_dir, args.data_home)
        elif era == "mountain-lion":
            extract_mountain_lion(args.osx_dir, args.data_home)
        elif era == "big-sur":
            extract_big_sur(args.osx_dir, args.data_home, staged_zip=args.staged_zip, keep_root=args.keep_root)


if __name__ == "__main__":
    main()
