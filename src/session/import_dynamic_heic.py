"""Imports a standard macOS dynamic wallpaper (.heic/.heif) into Mavernix.

Extracts all image frames with heif-convert, parses Apple's XMP binary plist
metadata (apple_desktop:solar, apple_desktop:h24, or apple_desktop:apr), and
writes a self-contained pack directory containing frame-XX.jpg + dynamic.json.
Single-frame .heic images are imported as static JPEGs into --static-dir.

Prints a single JSON object on stdout.
"""

import argparse
import base64
import json
import os
import plistlib
import re
import shutil
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
from pathlib import Path

APPLE_TAGS = ("solar", "h24", "apr")
MAX_HEIC_BYTES = 256 * 1024 * 1024
MAX_XMP_BYTES = 1024 * 1024
MAX_FRAMES = 64


def extract_xmp_from_file(path, max_xmp_bytes=MAX_XMP_BYTES):
    """Scans a file in bounded chunks for an <x:xmpmeta>...</x:xmpmeta> block."""
    start_tag = b"<x:xmpmeta"
    end_tag = b"</x:xmpmeta>"
    carry = b""
    capturing = False
    collected = bytearray()
    with open(path, "rb") as handle:
        while chunk := handle.read(256 * 1024):
            if not capturing:
                data = carry + chunk
                idx = data.find(start_tag)
                if idx >= 0:
                    capturing = True
                    tail = data[idx:]
                    end_idx = tail.find(end_tag)
                    if end_idx >= 0:
                        return tail[:end_idx + len(end_tag)].decode("utf-8", errors="replace")
                    collected.extend(tail[:max_xmp_bytes])
                carry = data[-len(start_tag):]
            else:
                collected.extend(chunk)
                end_idx = collected.find(end_tag)
                if end_idx >= 0:
                    return bytes(collected[:end_idx + len(end_tag)]).decode("utf-8", errors="replace")
                if len(collected) > max_xmp_bytes:
                    return ""
    return ""


def _slugify(name):
    slug = re.sub(r"[^A-Za-z0-9._-]+", "-", name.strip()).strip("-.")
    return slug or "dynamic-wallpaper"


def _unique_path(base_dir, name, suffix=""):
    candidate = base_dir / f"{name}{suffix}"
    n = 2
    while candidate.exists():
        candidate = base_dir / f"{name}-{n}{suffix}"
        n += 1
    return candidate


def _extract_apple_tag_value(xmp_text, tag_name):
    """Finds apple_desktop:<tag_name> in either XML attribute or element form."""
    attr_re = re.compile(
        rf'apple_desktop:{tag_name}\s*=\s*"([^"]+)"',
        re.IGNORECASE | re.DOTALL,
    )
    match = attr_re.search(xmp_text)
    if match:
        return "".join(match.group(1).split())

    elem_re = re.compile(
        rf"<apple_desktop:{tag_name}[^>]*>([^<]*)</apple_desktop:{tag_name}>",
        re.IGNORECASE,
    )
    match = elem_re.search(xmp_text)
    if match:
        return "".join(match.group(1).split())

    # Fallback via ElementTree for namespaced XML documents
    try:
        root = ET.fromstring(xmp_text)
    except ET.ParseError:
        return ""
    for elem in root.iter():
        for attr_k, attr_v in elem.attrib.items():
            if attr_k.endswith(f":{tag_name}") or attr_k.endswith(f"}}{tag_name}"):
                return "".join(attr_v.split())
        if elem.tag.endswith(f":{tag_name}") or elem.tag.endswith(f"}}{tag_name}"):
            if elem.text:
                return "".join(elem.text.split())
    return ""


def parse_apple_desktop_xmp(xmp_text):
    """Parses apple_desktop:{solar,h24,apr} base64 binary plist metadata from XMP text.

    Returns None if no valid Apple desktop metadata is present.
    """
    if not xmp_text:
        return None

    for tag in APPLE_TAGS:
        b64 = _extract_apple_tag_value(xmp_text, tag)
        if not b64:
            continue
        try:
            raw = base64.b64decode(b64)
            plist = plistlib.loads(raw)
        except Exception:
            continue
        if not isinstance(plist, dict):
            continue

        if tag == "solar":
            ap = plist.get("ap") if isinstance(plist.get("ap"), dict) else {}
            si = plist.get("si") if isinstance(plist.get("si"), list) else []
            entries = []
            for item in si:
                if not isinstance(item, dict) or "i" not in item:
                    continue
                entries.append({
                    "i": int(item["i"]),
                    "altitude": float(item.get("a", 0.0)),
                    "azimuth": float(item.get("z", 0.0)),
                })
            if not entries:
                continue
            return {
                "kind": "solar",
                "light_index": int(ap.get("l", 0)),
                "dark_index": int(ap.get("d", entries[-1]["i"])),
                "entries": entries,
            }

        if tag == "h24":
            ap = plist.get("ap") if isinstance(plist.get("ap"), dict) else {}
            ti = plist.get("ti") if isinstance(plist.get("ti"), list) else []
            entries = []
            for item in ti:
                if not isinstance(item, dict) or "i" not in item:
                    continue
                entries.append({
                    "i": int(item["i"]),
                    "t": float(item.get("t", 0.0)),
                })
            if not entries:
                continue
            return {
                "kind": "h24",
                "light_index": int(ap.get("l", 0)),
                "dark_index": int(ap.get("d", entries[-1]["i"])),
                "entries": entries,
            }

        if tag == "apr":
            if "l" in plist and "d" in plist:
                return {
                    "kind": "pair",
                    "light_index": int(plist["l"]),
                    "dark_index": int(plist["d"]),
                    "entries": [
                        {"i": int(plist["l"]), "phase": "day"},
                        {"i": int(plist["d"]), "phase": "night"},
                    ],
                }
    return None


def extract_xmp_from_bytes(raw_bytes):
    """Scans raw file bytes for an embedded <x:xmpmeta>...</x:xmpmeta> block."""
    start = raw_bytes.find(b"<x:xmpmeta")
    if start < 0:
        return ""
    end = raw_bytes.find(b"</x:xmpmeta>", start)
    if end < 0:
        return ""
    end += len(b"</x:xmpmeta>")
    return raw_bytes[start:end].decode("utf-8", errors="replace")


def _sort_frame_files(files):
    def key(path):
        m = re.search(r"(\d+)$", path.stem)
        return (0, int(m.group(1)), path.name) if m else (1, 0, path.name)
    return sorted(files, key=key)


def _atomic_write_json(path, payload):
    fd, tmp_name = tempfile.mkstemp(prefix=f".{path.name}.tmp.", dir=str(path.parent))
    try:
        os.fchmod(fd, 0o644)
        with os.fdopen(fd, "w", encoding="utf-8") as handle:
            json.dump(payload, handle, indent=2)
            handle.write("\n")
            handle.flush()
            os.fsync(handle.fileno())
        os.replace(tmp_name, path)
    except Exception:
        if os.path.exists(tmp_name):
            os.unlink(tmp_name)
        raise


def import_heic(heic_path, output_root, imported_static_dir):
    heic_path = Path(heic_path).resolve()
    output_root = Path(output_root)
    imported_static_dir = Path(imported_static_dir)

    if not heic_path.is_file():
        return {"ok": False, "error": f"File not found: {heic_path}"}
    if heic_path.stat().st_size > MAX_HEIC_BYTES:
        return {"ok": False, "error": f"File exceeds {MAX_HEIC_BYTES // (1024 * 1024)} MiB limit."}
    if shutil.which("heif-convert") is None:
        return {"ok": False, "error": "heif-convert is not installed (install libheif)."}

    output_root.mkdir(parents=True, exist_ok=True)
    imported_static_dir.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory(prefix=".import-", dir=str(output_root)) as tmp_dir:
        tmp_path = Path(tmp_dir)
        out_base = tmp_path / "frame.jpg"
        try:
            proc = subprocess.run(
                ["heif-convert", "-q", "92", "--with-xmp", str(heic_path), str(out_base)],
                capture_output=True,
                text=True,
                timeout=60,
            )
        except subprocess.TimeoutExpired:
            return {"ok": False, "error": "heif-convert timed out."}
        if proc.returncode != 0:
            detail = (proc.stderr or proc.stdout).strip() or f"exit code {proc.returncode}"
            return {"ok": False, "error": f"heif-convert failed: {detail}"}

        frames = _sort_frame_files(
            [p for p in tmp_path.iterdir() if p.is_file() and p.suffix.lower() in (".jpg", ".jpeg")]
        )
        if not frames:
            return {"ok": False, "error": "No image frames could be extracted from the HEIC file."}
        if len(frames) > MAX_FRAMES:
            return {"ok": False, "error": f"HEIC contains too many frames ({len(frames)} > {MAX_FRAMES})."}

        display_name = re.sub(r"[_]+", " ", heic_path.stem).strip() or heic_path.stem
        slug = _slugify(heic_path.stem)

        if len(frames) == 1:
            dst = _unique_path(imported_static_dir, slug, ".jpg")
            fd = os.open(str(dst), os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_NOFOLLOW, 0o644)
            with open(frames[0], "rb") as src_f, os.fdopen(fd, "wb") as dst_f:
                shutil.copyfileobj(src_f, dst_f)
            return {"ok": True, "kind": "static", "path": str(dst), "name": display_name}

        # Prefer emitted .xmp sidecar(s), fall back to bounded scan of raw .heic bytes.
        meta = None
        for xmp_file in sorted(tmp_path.glob("*.xmp")):
            try:
                if xmp_file.stat().st_size <= MAX_XMP_BYTES:
                    meta = parse_apple_desktop_xmp(xmp_file.read_text(encoding="utf-8", errors="replace"))
            except OSError:
                meta = None
            if meta is not None:
                break
        if meta is None:
            try:
                raw_xmp = extract_xmp_from_file(heic_path)
                meta = parse_apple_desktop_xmp(raw_xmp)
            except OSError:
                meta = None

        for _attempt in range(64):
            pack_dir = _unique_path(output_root, slug)
            try:
                pack_dir.mkdir(parents=False, exist_ok=False)
                break
            except FileExistsError:
                continue
        else:
            return {"ok": False, "error": "Could not allocate a unique dynamic wallpaper folder."}
        try:
            renamed_names = []
            for idx, src_frame in enumerate(frames):
                dst_name = f"frame-{idx:02d}.jpg"
                shutil.move(str(src_frame), str(pack_dir / dst_name))
                renamed_names.append(dst_name)

            n_frames = len(renamed_names)
            manifest_frames = []
            if meta is not None:
                kind = meta["kind"]
                light_raw = meta["light_index"]
                dark_raw = meta["dark_index"]
                by_index = {}
                for entry in meta["entries"]:
                    idx = int(entry["i"])
                    if 0 <= idx < n_frames:
                        by_index[idx] = entry
                if kind == "pair":
                    li = light_raw if 0 <= light_raw < n_frames else 0
                    di = dark_raw if 0 <= dark_raw < n_frames else (n_frames - 1)
                    manifest_frames = [
                        {"file": renamed_names[li], "phase": "day"},
                        {"file": renamed_names[di], "phase": "night"},
                    ]
                    light_idx = 0
                    dark_idx = 1
                else:
                    for idx in range(n_frames):
                        entry = by_index.get(idx)
                        if entry is None:
                            continue
                        rec = {"file": renamed_names[idx]}
                        if kind == "solar":
                            rec["altitude"] = entry["altitude"]
                            rec["azimuth"] = entry["azimuth"]
                        elif kind == "h24":
                            rec["t"] = entry["t"]
                        manifest_frames.append(rec)
                    # Remap light_index/dark_index to manifest_frames positions
                    idx_map = {}
                    pos = 0
                    for idx in range(n_frames):
                        if idx in by_index:
                            idx_map[idx] = pos
                            pos += 1
                    if not manifest_frames:
                        kind = "h24"
                        manifest_frames = [
                            {"file": name, "t": idx / float(n_frames)} for idx, name in enumerate(renamed_names)
                        ]
                        light_idx = 0
                        dark_idx = n_frames - 1
                    else:
                        light_idx = idx_map.get(light_raw, 0)
                        dark_idx = idx_map.get(dark_raw, len(manifest_frames) - 1)
            else:
                if n_frames == 2:
                    kind = "pair"
                    manifest_frames = [
                        {"file": renamed_names[0], "phase": "day"},
                        {"file": renamed_names[1], "phase": "night"},
                    ]
                    light_idx = 0
                    dark_idx = 1
                else:
                    kind = "h24"
                    manifest_frames = [
                        {"file": name, "t": idx / float(n_frames)} for idx, name in enumerate(renamed_names)
                    ]
                    light_idx = 0
                    dark_idx = n_frames - 1

            manifest = {
                "version": 1,
                "name": display_name,
                "kind": kind,
                "light_index": light_idx,
                "dark_index": dark_idx,
                "frames": manifest_frames,
            }
            manifest_path = pack_dir / "dynamic.json"
            _atomic_write_json(manifest_path, manifest)
            return {
                "ok": True,
                "kind": "dynamic",
                "path": str(manifest_path),
                "name": display_name,
                "frame_count": len(manifest_frames),
            }
        except Exception:
            shutil.rmtree(pack_dir, ignore_errors=True)
            raise


def main():
    data_home = Path(os.environ.get("XDG_DATA_HOME") or (Path.home() / ".local" / "share"))
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("heic_file", help="Path to .heic / .heif file to import")
    parser.add_argument(
        "--output-dir",
        type=Path,
        default=data_home / "mavernix" / "wallpapers" / "dynamic",
        help="Root directory for dynamic wallpaper packs",
    )
    parser.add_argument(
        "--static-dir",
        type=Path,
        default=data_home / "mavernix" / "wallpapers" / "imported",
        help="Destination directory for single-frame static images",
    )
    args = parser.parse_args()
    result = import_heic(args.heic_file, args.output_dir, args.static_dir)
    print(json.dumps(result))
    return 0 if result.get("ok") else 1


if __name__ == "__main__":
    raise SystemExit(main())
