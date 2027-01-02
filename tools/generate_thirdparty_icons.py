#!/usr/bin/env python3
"""Generate period-authentic third-party app icons for all 6 macOS icon eras.

Creates clean-room procedural SVGs (rendered via rsvg-convert and downsampled
with Pillow LANCZOS) for 13 apps across:
  - tiger         (OS X 10.0-10.4 Aqua, ~2004-2006)
  - snow-leopard  (OS X 10.6, CS4 / Office 2008)
  - mountain-lion (OS X 10.7-10.8, CS6 / Office 2011)
  - mojave        (macOS 10.10-10.15, CC 2018 / Office 2016-2019)
  - big-sur       (macOS 11-26, Big Sur-Tahoe squircles)
  - golden-gate   (macOS 27, Liquid Glass)

Installs directly into the user's local icon themes (never into the git repo).
"""

from __future__ import annotations

import argparse
import concurrent.futures
import math
import os
import re
import shutil
import subprocess
import tempfile
from pathlib import Path

from PIL import Image

FONT = "Adwaita Sans"

# (app_key, primary_stem, symlinks)
APPS: list[tuple[str, str, list[str]]] = [
    ("photocraft", "ai.storyteller.photocraft", ["craft-photoshop", "photocraft"]),
    ("vectorcraft", "ai.storyteller.vectorcraft", ["craft-illustrator", "vectorcraft"]),
    ("filmcraft", "craft-premiere", ["ai.storyteller.filmcraft", "filmcraft"]),
    ("lightcraft", "ai.storyteller.lightcraft", ["craft-lightroom", "lightcraft"]),
    ("wordcraft", "ai.storyteller.wordcraft", ["craft-word", "wordcraft", "io.gitlab.o20.word", "ms-word"]),
    ("gridcraft", "craft-excel", ["ai.storyteller.gridcraft", "gridcraft", "ms-excel"]),
    ("deckcraft", "ai.storyteller.deckcraft", ["craft-powerpoint", "deckcraft", "ms-powerpoint"]),
    ("solvecraft", "craft-fusion", ["ai.storyteller.solvecraft", "solvecraft"]),
    ("steam", "steam", ["com.valvesoftware.Steam"]),
    ("copilot", "copilot", ["microsoft-copilot", "github-copilot"]),
    ("stability-matrix", "stability-matrix", ["stabilitymatrix", "stabilitymatrix-macos"]),
    ("vscode", "vscode", ["code", "com.microsoft.VSCode", "visual-studio-code", "com.visualstudio.code"]),
    ("antigravity", "antigravity", ["antigravity-ide"]),
    ("mavernix-news", "mavernix-news", ["internet-news-reader", "news"]),
    ("google-chrome", "google-chrome", ["chrome", "google-chrome-stable", "com.google.Chrome"]),
    ("nordvpn", "nordvpn", ["nordvpn-gui", "nordvpn_nordvpn-gui"]),
    ("filelight", "filelight", ["org.kde.filelight"]),
    ("kdeconnect", "kdeconnect", ["org.kde.kdeconnect", "org.kde.kdeconnect.app"]),
]

# Era-scoped icons: only rendered & installed for the specified eras so newer
# themes keep their genuine Apple icons untouched.
ERA_SCOPED_APPS: list[tuple[str, str, list[str], tuple[str, ...]]] = [
    ("launchpad-retro", "view-app-grid", ["com.apple.launchpad.launcher"], ("tiger", "snow-leopard")),
]

ADOBE_SPECS = {
    "photocraft": {
        "letters": "Ps",
        "cs4": ("#6fd3ff", "#1c7ad9", "#071d3a", "#0c3563", "#071d3a"),
        "cs6": ("#06182c", "#0f3761", "#31a8ff", "#38b6ff"),
        "cc": ("#001e36", "#31a8ff"),
        "bs": ("#002c52", "#001426", "#31a8ff"),
        "gg": ("#1ab8ff", "#0066e0", "#002b80"),
        "aqua": ("#59c4ff", "#0066cc", "#002b66", "#d8f3ff"),
    },
    "vectorcraft": {
        "letters": "Ai",
        "cs4": ("#ffd275", "#e87815", "#3b1700", "#612904", "#3b1700"),
        "cs6": ("#241002", "#522505", "#ff9a00", "#ffad29"),
        "cc": ("#330000", "#ff9a00"),
        "bs": ("#4d1800", "#290700", "#ff9a00"),
        "gg": ("#ffc233", "#f06a00", "#8a2200"),
        "aqua": ("#ffc947", "#d95b00", "#591d00", "#fff0c2"),
    },
    "filmcraft": {
        "letters": "Pr",
        "cs4": ("#e1b0ff", "#8a38c9", "#24083b", "#401066", "#24083b"),
        "cs6": ("#170726", "#3a135e", "#d28aff", "#e0abff"),
        "cc": ("#00005b", "#9999ff"),
        "bs": ("#21006b", "#06003b", "#a89dff"),
        "gg": ("#c499ff", "#6e38f5", "#2d0c8a"),
        "aqua": ("#d599ff", "#7b2cbf", "#2a084a", "#f3e3ff"),
    },
    "lightcraft": {
        "letters": "Lr",
        "cs4": ("#b8e4f5", "#4f8fa8", "#102833", "#1e4454", "#edf8fc"),
        "cs6": ("#0a1a24", "#1b4359", "#8bd2f0", "#b8e6fa"),
        "cc": ("#001e36", "#5ec4f8"),
        "bs": ("#003a61", "#001b30", "#45baff"),
        "gg": ("#6be3ff", "#008bd9", "#004073"),
        "aqua": ("#85e0ff", "#217aa6", "#0b354d", "#e3f8ff"),
    },
}

OFFICE_SPECS = {
    "wordcraft": {
        "letter": "W",
        "dark": "#103f91",
        "mid": "#185abd",
        "light": "#41a5ee",
        "bright": "#6ec8ff",
        "page_accent": "#2b7cd3",
        "kind": "word",
    },
    "gridcraft": {
        "letter": "X",
        "dark": "#104c2c",
        "mid": "#107c41",
        "light": "#21a366",
        "bright": "#4dd98e",
        "page_accent": "#21a366",
        "kind": "excel",
    },
    "deckcraft": {
        "letter": "P",
        "dark": "#8c2c12",
        "mid": "#c43e1c",
        "light": "#eb6734",
        "bright": "#ff9966",
        "page_accent": "#d24726",
        "kind": "ppt",
    },
}

ERAS = ("tiger", "snow-leopard", "mountain-lion", "mojave", "big-sur", "golden-gate")

# Normalized geometry helpers.
ANTIGRAVITY_ARCH_D = (
    "M14.372 48.786c-.493-.193-.667-.419-.667-.865 0-.596.324-1.13 1.346-2.213 "
    "2.14-2.269 3.587-4.983 5.106-9.574.478-1.446.812-2.586 2.387-8.163.928-3.286 "
    "1.767-5.68 2.591-7.4 1.452-3.03 3.176-4.725 5.364-5.274.523-.131.78-.158 "
    "1.537-.158 1.973 0 3.28.57 4.711 2.056.76.789 1.385 1.715 2.044 3.023.948 "
    "1.883 1.76 4.18 2.866 8.102.355 1.258.887 3.145 1.184 4.193 1.462 5.175 "
    "2.771 8.423 4.38 10.87.59.9 1.034 1.455 1.922 2.403.86.917 1.152 1.427 "
    "1.152 2.008 0 .304-.03.402-.167.566-.481.572-1.532.641-2.54.166-1.236-.582-"
    "3.272-2.376-4.634-4.085-.8-1.003-1.847-2.608-3.015-4.623-2.28-3.93-3.322-"
    "5.15-5.109-5.975-.892-.413-1.382-.501-2.767-.502-1.29 0-1.547.038-2.398.35-"
    "1.133.416-2.097 1.153-3.03 2.316-.663.828-1.09 1.486-2.322 3.589-1.209 2.06-"
    "2.28 3.725-2.965 4.605-1.741 2.24-4.1 4.207-5.483 4.575-.414.11-1.224.115-1.493.01"
)

STEAM_PISTON_D = (
    "M30.31 23.985l.003.158-7.83 11.375c-1.268-.058-2.54.165-3.748.662"
    "a8.14 8.14 0 0 0-1.498.8L0.042 29.893c0 0-.398 6.546 1.26 11.424l12.156 5.016"
    "c.6 2.728 2.48 5.12 5.242 6.27a8.88 8.88 0 0 0 11.603-4.782"
    "a8.89 8.89 0 0 0 .684-3.656l11.193-8.005.275.005"
    "c6.705 0 12.155-5.466 12.155-12.18 0-6.714-5.44-12.16-12.155-12.174"
    "-6.702 0-12.155 5.46-12.155 12.174z"
    "m-1.88 23.05c-1.454 3.5-5.466 5.147-8.953 3.694"
    "a6.84 6.84 0 0 1-3.524-3.362l3.957 1.64"
    "a5.04 5.04 0 0 0 6.591-2.719 5.05 5.05 0 0 0-2.715-6.601l-4.1-1.695"
    "c1.578-.6 3.372-.62 5.05.077 1.7.703 3 2.027 3.696 3.72.696 1.693.692 3.56-.01 5.246"
    "M42.466 32.1a8.12 8.12 0 0 1-8.098-8.113 8.12 8.12 0 0 1 8.098-8.111"
    "a8.12 8.12 0 0 1 8.1 8.111 8.12 8.12 0 0 1-8.1 8.113"
    "m-6.068-8.126a6.09 6.09 0 0 1 6.08-6.095c3.355 0 6.084 2.73 6.084 6.095"
    "a6.09 6.09 0 0 1-6.084 6.093 6.09 6.09 0 0 1-6.081-6.093z"
)


def squircle_path(cx: float = 128.0, cy: float = 128.0, half: float = 104.0, n: float = 4.6, steps: int = 72) -> str:
    """True continuous-curvature macOS Big Sur / Golden Gate superellipse path."""
    pts = []
    exp = 2.0 / n
    for i in range(steps):
        t = (2.0 * math.pi * i) / steps
        ct = math.cos(t)
        st = math.sin(t)
        x = cx + half * math.copysign(abs(ct) ** exp, ct)
        y = cy + half * math.copysign(abs(st) ** exp, st)
        pts.append(f"{x:.2f},{y:.2f}")
    return "M " + " L ".join(pts) + " Z"


SQ_PATH = squircle_path(128.0, 128.0, 104.0, n=4.6)
SQ_INNER = squircle_path(128.0, 128.0, 99.5, n=4.6)


def svg_wrap(body: str, defs: str = "") -> str:
    return (
        '<?xml version="1.0" encoding="UTF-8"?>'
        '<svg xmlns="http://www.w3.org/2000/svg" width="256" height="256" viewBox="0 0 256 256">'
        f"<defs>{defs}</defs>{body}</svg>"
    )


def shadow_filter(fid: str = "sh", dy: float = 6, std: float = 6, opacity: float = 0.34) -> str:
    return (
        f'<filter id="{fid}" x="-25%" y="-25%" width="150%" height="160%">'
        f'<feGaussianBlur in="SourceAlpha" stdDeviation="{std}"/>'
        f'<feOffset dx="0" dy="{dy}" result="off"/>'
        f'<feComponentTransfer><feFuncA type="linear" slope="{opacity}"/></feComponentTransfer>'
        f'<feMerge><feMergeNode/><feMergeNode in="SourceGraphic"/></feMerge></filter>'
    )


def blur_filter(fid: str, std: float) -> str:
    return (
        f'<filter id="{fid}" x="-35%" y="-35%" width="170%" height="170%">'
        f'<feGaussianBlur stdDeviation="{std}"/></filter>'
    )


def bigsur_base_defs(c_top: str, c_bot: str) -> tuple[str, str]:
    defs = (
        f'<linearGradient id="bsbg" x1="0" y1="0" x2="0" y2="1">'
        f'<stop offset="0%" stop-color="{c_top}"/><stop offset="100%" stop-color="{c_bot}"/></linearGradient>'
        f'<linearGradient id="bsrim" x1="0" y1="0" x2="0" y2="1">'
        f'<stop offset="0%" stop-color="#fff" stop-opacity="0.45"/>'
        f'<stop offset="22%" stop-color="#fff" stop-opacity="0.06"/>'
        f'<stop offset="100%" stop-color="#000" stop-opacity="0.24"/></linearGradient>'
        f'<clipPath id="sqclip"><path d="{SQ_PATH}"/></clipPath>'
        + shadow_filter("sh", dy=6, std=6.5, opacity=0.34)
    )
    bg = (
        f'<g filter="url(#sh)"><path d="{SQ_PATH}" fill="url(#bsbg)"/></g>'
        f'<path d="{SQ_PATH}" fill="none" stroke="url(#bsrim)" stroke-width="2.4"/>'
    )
    return defs, bg


def goldengate_base_defs(c1: str, c2: str, c3: str, clear_glass: bool = False) -> tuple[str, str]:
    """macOS 27 Liquid Glass superellipse base with luminous bevel rim."""
    rim_op = 0.85 if not clear_glass else 0.95
    defs = (
        f'<linearGradient id="ggbg" x1="0.15" y1="0" x2="0.85" y2="1">'
        f'<stop offset="0%" stop-color="{c1}"/>'
        f'<stop offset="48%" stop-color="{c2}"/>'
        f'<stop offset="100%" stop-color="{c3}"/></linearGradient>'
        f'<radialGradient id="ggsheen" cx="0.28" cy="0.16" r="0.72">'
        f'<stop offset="0%" stop-color="#fff" stop-opacity="0.52"/>'
        f'<stop offset="38%" stop-color="#fff" stop-opacity="0.14"/>'
        f'<stop offset="100%" stop-color="#fff" stop-opacity="0"/></radialGradient>'
        f'<radialGradient id="ggbounce" cx="0.78" cy="0.92" r="0.55">'
        f'<stop offset="0%" stop-color="#fff" stop-opacity="0.28"/>'
        f'<stop offset="100%" stop-color="#fff" stop-opacity="0"/></radialGradient>'
        f'<linearGradient id="ggrim" x1="0" y1="0" x2="1" y2="1">'
        f'<stop offset="0%" stop-color="#fff" stop-opacity="{rim_op}"/>'
        f'<stop offset="28%" stop-color="#fff" stop-opacity="0.32"/>'
        f'<stop offset="65%" stop-color="#fff" stop-opacity="0.12"/>'
        f'<stop offset="100%" stop-color="#fff" stop-opacity="0.62"/></linearGradient>'
        f'<linearGradient id="ggfrost" x1="0" y1="0" x2="0" y2="1">'
        f'<stop offset="0%" stop-color="#ffffff" stop-opacity="0.96"/>'
        f'<stop offset="52%" stop-color="#eaf6ff" stop-opacity="0.78"/>'
        f'<stop offset="100%" stop-color="#d2ecff" stop-opacity="0.64"/></linearGradient>'
        f'<clipPath id="sqclip"><path d="{SQ_PATH}"/></clipPath>'
        + shadow_filter("sh", dy=7, std=7.5, opacity=0.36)
        + shadow_filter("gsh", dy=3, std=3.5, opacity=0.28)
    )
    bg = (
        f'<g filter="url(#sh)"><path d="{SQ_PATH}" fill="url(#ggbg)"/></g>'
        f'<g clip-path="url(#sqclip)">'
        f'<path d="{SQ_PATH}" fill="url(#ggsheen)"/>'
        f'<path d="{SQ_PATH}" fill="url(#ggbounce)"/>'
        f'</g>'
        f'<path d="{SQ_PATH}" fill="none" stroke="url(#ggrim)" stroke-width="3.2"/>'
        f'<path d="{SQ_INNER}" fill="none" stroke="#fff" stroke-opacity="0.24" stroke-width="1.3"/>'
    )
    return defs, bg


def copilot_mascot(x: float, y: float, s: float, head_fill: str, eye_fill: str, rim: str = "", goggles_fill: str = "") -> str:
    """GitHub Copilot aviator-goggles mascot silhouette centered in a 100x100 local box."""
    inner_visor = goggles_fill or "#ffffff"
    rim_svg = f' stroke="{rim}" stroke-width="2.2"' if rim else ""
    return (
        f'<g transform="translate({x:.2f},{y:.2f}) scale({s:.4f})">'
        # Smooth aviator helmet dome + ear cups + rounded chin arch
        f'<path d="M 50,10 C 25,10 12,28 11,48 L 7,50 C 3,52 1,58 2,65 C 3,72 8,76 13,76 '
        f'C 22,87 35,92 50,92 C 65,92 78,87 87,76 C 92,76 97,72 98,65 C 99,58 97,52 93,50 '
        f'L 89,48 C 88,28 75,10 50,10 Z" fill="{head_fill}"{rim_svg}/>'
        # Face visor cutout (clean wide pill below goggles)
        f'<rect x="19" y="54" width="62" height="30" rx="14" ry="14" fill="{inner_visor}"/>'
        # Tall rounded aviator goggle lenses following helmet curvature
        f'<rect x="19" y="21" width="27" height="30" rx="12" ry="12" fill="{inner_visor}"/>'
        f'<rect x="54" y="21" width="27" height="30" rx="12" ry="12" fill="{inner_visor}"/>'
        # Goggle bridge bar
        f'<rect x="44" y="33" width="12" height="6" rx="2.5" fill="{inner_visor}"/>'
        # Glowing cyan pill eyes
        f'<rect x="35.5" y="61" width="8.5" height="16" rx="4.25" fill="{eye_fill}"/>'
        f'<rect x="56" y="61" width="8.5" height="16" rx="4.25" fill="{eye_fill}"/>'
        f'</g>'
    )


def stability_lattice(cx: float, cy: float, s: float, palette: str = "classic") -> str:
    """Isometric octahedral molecular crystal lattice (matches Lee's Stability Matrix icon)."""
    # 6 outer nodes + 1 center amber node
    nodes = {
        "top": (0.0, -33.0),
        "tl": (-28.0, -14.0),
        "tr": (28.0, -14.0),
        "bl": (-28.0, 16.0),
        "br": (28.0, 16.0),
        "bot": (0.0, 31.0),
        "c": (0.0, 0.0),
    }
    edges = [
        ("top", "tl"), ("top", "tr"), ("tl", "bl"), ("tr", "br"),
        ("bl", "bot"), ("br", "bot"), ("tl", "tr"), ("bl", "br"),
        ("c", "top"), ("c", "tl"), ("c", "tr"), ("c", "bl"), ("c", "br"), ("c", "bot"),
    ]
    if palette == "glass":
        edge_col = "rgba(220,245,255,0.82)"
        node_cols = {
            "top": "#66ffe0", "tl": "#c98bff", "tr": "#c98bff",
            "bl": "#5cf2d6", "br": "#5cf2d6", "bot": "#66ffe0", "c": "#ffe066",
        }
        stroke_col = "rgba(255,255,255,0.65)"
    elif palette == "dark":
        edge_col = "#3694ff"
        node_cols = {
            "top": "#23d5b7", "tl": "#9d4edd", "tr": "#9d4edd",
            "bl": "#19c2a6", "br": "#19c2a6", "bot": "#17b89c", "c": "#ffb703",
        }
        stroke_col = "#0c1220"
    else:
        edge_col = "#1f7de6"
        node_cols = {
            "top": "#00c9a7", "tl": "#8d2be2", "tr": "#8d2be2",
            "bl": "#00b89c", "br": "#00b89c", "bot": "#00a88f", "c": "#ffb000",
        }
        stroke_col = "#0e1d30"

    lines = []
    for a, b in edges:
        x1, y1 = nodes[a]
        x2, y2 = nodes[b]
        w = 6.2 if palette != "glass" else 5.2
        lines.append(f'<line x1="{x1:.1f}" y1="{y1:.1f}" x2="{x2:.1f}" y2="{y2:.1f}" stroke="{stroke_col}" stroke-width="{w+2.8:.1f}" stroke-linecap="round"/>')
        lines.append(f'<line x1="{x1:.1f}" y1="{y1:.1f}" x2="{x2:.1f}" y2="{y2:.1f}" stroke="{edge_col}" stroke-width="{w:.1f}" stroke-linecap="round"/>')
    spheres = []
    for k in ("top", "tl", "tr", "bl", "br", "bot", "c"):
        nx, ny = nodes[k]
        r = 12.2 if k == "c" else 10.2
        col = node_cols[k]
        spheres.append(f'<circle cx="{nx:.1f}" cy="{ny:.1f}" r="{r:.1f}" fill="{col}" stroke="{stroke_col}" stroke-width="2.2"/>')
        spheres.append(f'<circle cx="{nx - r*0.30:.1f}" cy="{ny - r*0.32:.1f}" r="{r*0.30:.1f}" fill="#fff" opacity="0.72"/>')
    return f'<g transform="translate({cx:.2f},{cy:.2f}) scale({s:.4f})">{"".join(lines)}{"".join(spheres)}</g>'


def vscode_ribbon(cx: float, cy: float, s: float, style: str = "flat") -> str:
    """Folded VS Code ribbon centered in a 100x100 local box."""
    # Back top wing, back bottom wing, main diagonal, right spine.
    if style == "glass":
        c1, c2, c3, c4 = (
            "rgba(255,255,255,0.52)",
            "rgba(255,255,255,0.44)",
            "rgba(235,248,255,0.82)",
            "rgba(255,255,255,0.95)",
        )
        stroke = ' stroke="rgba(255,255,255,0.55)" stroke-width="1.2"'
    elif style == "aqua":
        c1, c2, c3, c4 = "#0058a8", "#004e96", "#23a6f5", "#4cc3ff"
        stroke = ' stroke="#003a70" stroke-width="1.4"'
    elif style == "deep":
        c1, c2, c3, c4 = "#004b8d", "#003d78", "#0086d6", "#2cb1ff"
        stroke = ""
    else:
        c1, c2, c3, c4 = "#0065a9", "#007acc", "#1f9cf0", "#3cb3ff"
        stroke = ""
    return (
        f'<g transform="translate({cx:.2f},{cy:.2f}) scale({s:.4f})">'
        # Left top-to-bottom-right diagonal cross bar
        f'<path d="M 10,32 L 73,90 L 90,82 L 90,64 L 22,19 C 17,16 11,19 8,24 C 6,28 7,30 10,32 Z" fill="{c1}"{stroke}/>'
        # Left bottom-to-top-right diagonal cross bar
        f'<path d="M 10,68 L 73,10 L 90,18 L 90,36 L 22,81 C 17,84 11,81 8,76 C 6,72 7,70 10,68 Z" fill="{c3}"{stroke}/>'
        # Right vertical spine
        f'<path d="M 73,8 C 76,6 81,7 84,9 L 92,14 C 95,16 96,20 96,24 L 96,76 C 96,80 95,84 92,86 '
        f'L 84,91 C 81,93 76,94 73,92 L 73,8 Z" fill="{c4}"{stroke}/>'
        # Inner crisp cut highlight on bottom-left bend
        f'<path d="M 10,68 L 73,10 L 73,30 L 22,81 C 17,84 11,81 8,76 C 6,72 7,70 10,68 Z" fill="{c2}" opacity="0.28"/>'
        f'</g>'
    )


def steam_piston_svg(cx: float, cy: float, s: float, fill: str, extra: str = "") -> str:
    # Center the 64x64 Steam piston path (bounds ~x:0..55, y:12..54)
    return f'<g transform="translate({cx - 28.0 * s:.2f},{cy - 33.0 * s:.2f}) scale({s:.4f})"><path d="{STEAM_PISTON_D}" fill="{fill}"{extra}/></g>'


def antigravity_arch_svg(cx: float, cy: float, s: float, fill: str, extra_overlays: str = "") -> str:
    # ANTIGRAVITY_ARCH_D is in 64x64 space, centered near (32, 32)
    return (
        f'<g transform="translate({cx - 32.0 * s:.2f},{cy - 32.0 * s:.2f}) scale({s:.4f})">'
        f'<path d="{ANTIGRAVITY_ARCH_D}" fill="{fill}"/>'
        f"{extra_overlays}"
        f'</g>'
    )


def rainbow_defs(prefix: str = "ag") -> str:
    return (
        f'<linearGradient id="{prefix}_base" x1="0" y1="0.8" x2="1" y2="0.2">'
        f'<stop offset="0%" stop-color="#1b7cff"/>'
        f'<stop offset="45%" stop-color="#3387ff"/>'
        f'<stop offset="100%" stop-color="#2e6fff"/></linearGradient>'
        f'<linearGradient id="{prefix}_g" x1="20" y1="24" x2="31" y2="31" gradientUnits="userSpaceOnUse">'
        f'<stop offset="0%" stop-color="#4ad86b"/><stop offset="100%" stop-color="#4ad86b" stop-opacity="0"/></linearGradient>'
        f'<linearGradient id="{prefix}_r" x1="43" y1="24" x2="34" y2="31" gradientUnits="userSpaceOnUse">'
        f'<stop offset="0%" stop-color="#ff4d4f"/><stop offset="100%" stop-color="#ff4d4f" stop-opacity="0"/></linearGradient>'
        f'<linearGradient id="{prefix}_y" x1="32" y1="14" x2="32" y2="27" gradientUnits="userSpaceOnUse">'
        f'<stop offset="0%" stop-color="#ffbe26"/><stop offset="100%" stop-color="#ffbe26" stop-opacity="0"/></linearGradient>'
    )


def render_adobe(app: str, era: str) -> str:
    sp = ADOBE_SPECS[app]
    letters = sp["letters"]

    if era == "tiger":
        c_hi, c_mid, c_dk, c_txt = sp["aqua"]
        defs = (
            f'<linearGradient id="bg" x1="0" y1="0" x2="0" y2="1">'
            f'<stop offset="0%" stop-color="{c_hi}"/><stop offset="52%" stop-color="{c_mid}"/><stop offset="100%" stop-color="{c_dk}"/></linearGradient>'
            f'<linearGradient id="metal" x1="0" y1="0" x2="0" y2="1">'
            f'<stop offset="0%" stop-color="#f5f8fc"/><stop offset="45%" stop-color="#b4bfcc"/><stop offset="55%" stop-color="#7a8796"/><stop offset="100%" stop-color="#dce4ed"/></linearGradient>'
            f'<linearGradient id="gel" x1="0" y1="0" x2="0" y2="1">'
            f'<stop offset="0%" stop-color="#fff" stop-opacity="0.72"/><stop offset="100%" stop-color="#fff" stop-opacity="0.06"/></linearGradient>'
            f'<clipPath id="cl"><rect x="34" y="34" width="188" height="188" rx="34"/></clipPath>'
            + shadow_filter("sh", dy=7, std=7, opacity=0.40)
            + shadow_filter("tsh", dy=3, std=2.5, opacity=0.45)
        )
        accent = ""
        if app == "photocraft":
            accent = '<path d="M 164,196 Q 194,160 206,120 Q 178,136 164,196 Z" fill="#fff" opacity="0.16"/>'
        elif app == "vectorcraft":
            accent = '<path d="M 54,196 C 95,160 148,180 202,132" fill="none" stroke="#fff" stroke-width="5" opacity="0.18"/>'
        elif app == "filmcraft":
            holes = "".join(f'<rect x="44" y="{y}" width="10" height="14" rx="2" fill="#fff" opacity="0.22"/><rect x="202" y="{y}" width="10" height="14" rx="2" fill="#fff" opacity="0.22"/>' for y in (58, 92, 126, 160, 194))
            accent = holes
        elif app == "lightcraft":
            accent = '<circle cx="128" cy="128" r="72" fill="none" stroke="#fff" stroke-width="4" opacity="0.15"/>'
        body = (
            '<g filter="url(#sh)">'
            '<rect x="24" y="24" width="208" height="208" rx="40" fill="url(#metal)" stroke="#4c5766" stroke-width="2.5"/>'
            '<rect x="34" y="34" width="188" height="188" rx="34" fill="url(#bg)"/>'
            '</g>'
            f'<g clip-path="url(#cl)">{accent}'
            '<ellipse cx="128" cy="48" rx="108" ry="62" fill="url(#gel)"/></g>'
            f'<text x="128" y="160" text-anchor="middle" font-family="{FONT}" font-weight="800" font-size="104" letter-spacing="-3" fill="{c_txt}" filter="url(#tsh)">{letters}</text>'
        )
        return svg_wrap(body, defs)

    if era == "snow-leopard":
        c1, c2, c3, c4, c_txt = sp["cs4"]
        defs = (
            f'<radialGradient id="bg" cx="0.30" cy="0.22" r="0.88">'
            f'<stop offset="0%" stop-color="{c1}"/><stop offset="52%" stop-color="{c2}"/><stop offset="100%" stop-color="{c3}"/></radialGradient>'
            f'<linearGradient id="gloss" x1="0" y1="0" x2="0.4" y2="1">'
            f'<stop offset="0%" stop-color="#fff" stop-opacity="0.52"/><stop offset="48%" stop-color="#fff" stop-opacity="0.06"/><stop offset="100%" stop-color="#fff" stop-opacity="0"/></linearGradient>'
            f'<clipPath id="cl"><rect x="28" y="28" width="200" height="200" rx="14"/></clipPath>'
            + shadow_filter("sh", dy=7, std=7, opacity=0.40)
            + shadow_filter("tsh", dy=2, std=1.5, opacity=0.25)
        )
        body = (
            f'<g filter="url(#sh)"><rect x="28" y="28" width="200" height="200" rx="14" fill="url(#bg)" stroke="{c4}" stroke-width="4"/></g>'
            '<g clip-path="url(#cl)">'
            '<path d="M 28,28 L 228,28 L 228,118 Q 128,148 28,114 Z" fill="url(#gloss)"/>'
            '</g>'
            '<rect x="33" y="33" width="190" height="190" rx="10" fill="none" stroke="#fff" stroke-opacity="0.32" stroke-width="2"/>'
            f'<text x="128" y="164" text-anchor="middle" font-family="{FONT}" font-weight="800" font-size="112" letter-spacing="-4" fill="{c_txt}" filter="url(#tsh)">{letters}</text>'
        )
        return svg_wrap(body, defs)

    if era == "mountain-lion":
        c_in1, c_in2, c_border, c_txt = sp["cs6"]
        defs = (
            f'<radialGradient id="bg" cx="0.5" cy="0.32" r="0.72">'
            f'<stop offset="0%" stop-color="{c_in2}"/><stop offset="100%" stop-color="{c_in1}"/></radialGradient>'
            f'<linearGradient id="rim" x1="0" y1="0" x2="0" y2="1">'
            f'<stop offset="0%" stop-color="{c_border}"/><stop offset="100%" stop-color="{c_border}" stop-opacity="0.72"/></linearGradient>'
            f'<linearGradient id="sheen" x1="0" y1="0" x2="0" y2="1">'
            f'<stop offset="0%" stop-color="#fff" stop-opacity="0.22"/><stop offset="100%" stop-color="#fff" stop-opacity="0"/></linearGradient>'
            + shadow_filter("sh", dy=6, std=6.5, opacity=0.42)
            + shadow_filter("tsh", dy=3, std=3, opacity=0.5)
        )
        body = (
            f'<g filter="url(#sh)"><rect x="28" y="28" width="200" height="200" rx="14" fill="url(#bg)"/></g>'
            '<rect x="28" y="28" width="200" height="82" rx="14" fill="url(#sheen)"/>'
            '<rect x="33" y="33" width="190" height="190" rx="9" fill="none" stroke="url(#rim)" stroke-width="11"/>'
            '<rect x="28" y="28" width="200" height="200" rx="14" fill="none" stroke="#fff" stroke-opacity="0.18" stroke-width="1.5"/>'
            f'<text x="128" y="164" text-anchor="middle" font-family="{FONT}" font-weight="800" font-size="108" letter-spacing="-3" fill="{c_txt}" filter="url(#tsh)">{letters}</text>'
        )
        return svg_wrap(body, defs)

    if era == "mojave":
        c_bg, c_fg = sp["cc"]
        defs = shadow_filter("sh", dy=5, std=5.5, opacity=0.30)
        body = (
            f'<g filter="url(#sh)"><rect x="28" y="28" width="200" height="200" rx="8" fill="{c_bg}"/></g>'
            f'<rect x="36" y="36" width="184" height="184" rx="3" fill="none" stroke="{c_fg}" stroke-width="13"/>'
            f'<text x="128" y="164" text-anchor="middle" font-family="{FONT}" font-weight="700" font-size="108" letter-spacing="-3" fill="{c_fg}">{letters}</text>'
        )
        return svg_wrap(body, defs)

    if era == "big-sur":
        c_top, c_bot, c_fg = sp["bs"]
        defs, bg = bigsur_base_defs(c_top, c_bot)
        body = (
            bg
            + f'<text x="128" y="165" text-anchor="middle" font-family="{FONT}" font-weight="700" font-size="112" letter-spacing="-3" fill="{c_fg}">{letters}</text>'
        )
        return svg_wrap(body, defs)

    # golden-gate: Liquid Glass jewel squircle + frosted glass monogram
    c1, c2, c3 = sp["gg"]
    defs, bg = goldengate_base_defs(c1, c2, c3)
    body = (
        bg
        + f'<text x="128" y="166" text-anchor="middle" font-family="{FONT}" font-weight="800" font-size="112" letter-spacing="-3" fill="url(#ggfrost)" filter="url(#gsh)">{letters}</text>'
        + f'<text x="128" y="166" text-anchor="middle" font-family="{FONT}" font-weight="800" font-size="112" letter-spacing="-3" fill="none" stroke="#fff" stroke-opacity="0.58" stroke-width="1.5">{letters}</text>'
    )
    return svg_wrap(body, defs)


def office_page_graphic(kind: str, x: float, y: float, w: float, h: float, accent: str, light: str) -> str:
    if kind == "word":
        rows = "".join(
            f'<rect x="{x+14:.1f}" y="{y+20+i*18:.1f}" width="{w-28:.1f}" height="7.5" rx="3.5" fill="{accent}" opacity="{0.85 if i<2 else 0.55}"/>'
            for i in range(5)
        )
        return rows
    if kind == "excel":
        cells = []
        for r in range(4):
            for c in range(2):
                op = 0.85 if (r + c) % 2 == 0 else 0.42
                cells.append(f'<rect x="{x+13+c*((w-30)/2+4):.1f}" y="{y+20+r*22:.1f}" width="{(w-30)/2:.1f}" height="15" rx="2.5" fill="{accent}" opacity="{op}"/>')
        return "".join(cells)
    # PowerPoint pie with clear quarter-slice separation
    cx, cy, r = x + w * 0.56, y + h * 0.52, min(w, h) * 0.36
    return (
        f'<circle cx="{cx:.1f}" cy="{cy:.1f}" r="{r:.1f}" fill="{accent}" opacity="0.30"/>'
        f'<path d="M {cx:.1f},{cy:.1f} L {cx:.1f},{cy-r:.1f} A {r:.1f},{r:.1f} 0 1,1 {cx-r:.1f},{cy:.1f} Z" fill="{accent}"/>'
        f'<path d="M {cx-3:.1f},{cy-3:.1f} L {cx-3-r*0.92:.1f},{cy-3:.1f} A {r*0.92:.1f},{r*0.92:.1f} 0 0,1 {cx-3:.1f},{cy-3-r*0.92:.1f} Z" fill="{light}"/>'
    )


def render_office(app: str, era: str) -> str:
    sp = OFFICE_SPECS[app]
    letter = sp["letter"]
    c_dk, c_mid, c_lt, c_br, c_acc = sp["dark"], sp["mid"], sp["light"], sp["bright"], sp["page_accent"]
    kind = sp["kind"]

    if era == "tiger":
        # Office 2004 iconic freeform angled glossy 3D Aqua letter
        defs = (
            f'<linearGradient id="lbg" x1="0" y1="0" x2="0" y2="1">'
            f'<stop offset="0%" stop-color="#ffffff" stop-opacity="0.92"/>'
            f'<stop offset="16%" stop-color="{c_br}"/>'
            f'<stop offset="54%" stop-color="{c_mid}"/>'
            f'<stop offset="100%" stop-color="{c_dk}"/></linearGradient>'
            f'<linearGradient id="lext" x1="0" y1="0" x2="0" y2="1">'
            f'<stop offset="0%" stop-color="{c_mid}"/><stop offset="100%" stop-color="#07121e"/></linearGradient>'
            + shadow_filter("sh", dy=9, std=7, opacity=0.42)
        )
        body = (
            f'<g filter="url(#sh)" transform="translate(128,128) rotate(-8) translate(-128,-128)">'
            # 3D extruded shadow layers
            f'<text x="135" y="196" text-anchor="middle" font-family="{FONT}" font-weight="900" font-size="206" fill="url(#lext)" stroke="{c_dk}" stroke-width="5" stroke-linejoin="round">{letter}</text>'
            f'<text x="131" y="192" text-anchor="middle" font-family="{FONT}" font-weight="900" font-size="206" fill="url(#lext)">{letter}</text>'
            # Glossy front face
            f'<text x="126" y="187" text-anchor="middle" font-family="{FONT}" font-weight="900" font-size="206" fill="url(#lbg)" stroke="#fff" stroke-opacity="0.52" stroke-width="2.2">{letter}</text>'
            f'<text x="126" y="187" text-anchor="middle" font-family="{FONT}" font-weight="900" font-size="206" fill="none" stroke="{c_dk}" stroke-opacity="0.55" stroke-width="1.2">{letter}</text>'
            '</g>'
        )
        return svg_wrap(body, defs)

    if era == "snow-leopard":
        # Office 2008: tilted glossy white page + jewel letter badge
        defs = (
            f'<linearGradient id="pg" x1="0" y1="0" x2="0" y2="1">'
            f'<stop offset="0%" stop-color="#ffffff"/><stop offset="100%" stop-color="#dfe6ee"/></linearGradient>'
            f'<linearGradient id="bdg" x1="0" y1="0" x2="0" y2="1">'
            f'<stop offset="0%" stop-color="{c_br}"/><stop offset="48%" stop-color="{c_mid}"/><stop offset="100%" stop-color="{c_dk}"/></linearGradient>'
            + shadow_filter("sh", dy=7, std=6.5, opacity=0.38)
            + shadow_filter("bsh", dy=4, std=4, opacity=0.35)
        )
        pg_art = office_page_graphic(kind, 96, 54, 98, 128, c_acc, c_br)
        body = (
            '<g filter="url(#sh)" transform="rotate(6 146 122)">'
            '<rect x="78" y="28" width="134" height="176" rx="10" fill="url(#pg)" stroke="#b8c4d1" stroke-width="2"/>'
            f'{pg_art}'
            '</g>'
            '<g filter="url(#bsh)">'
            f'<rect x="28" y="92" width="118" height="122" rx="22" fill="url(#bdg)" stroke="#fff" stroke-opacity="0.55" stroke-width="2.5"/>'
            '<rect x="34" y="98" width="106" height="50" rx="16" fill="#fff" opacity="0.22"/>'
            f'<text x="87" y="182" text-anchor="middle" font-family="{FONT}" font-weight="800" font-size="82" fill="#fff">{letter}</text>'
            '</g>'
        )
        return svg_wrap(body, defs)

    if era == "mountain-lion":
        # Office 2011: crisp tilted white sheet framed in color + bold 3D letter
        defs = (
            f'<linearGradient id="pg" x1="0" y1="0" x2="0" y2="1">'
            f'<stop offset="0%" stop-color="#ffffff"/><stop offset="100%" stop-color="#e8edf2"/></linearGradient>'
            f'<linearGradient id="lbg" x1="0" y1="0" x2="0" y2="1">'
            f'<stop offset="0%" stop-color="{c_lt}"/><stop offset="55%" stop-color="{c_mid}"/><stop offset="100%" stop-color="{c_dk}"/></linearGradient>'
            + shadow_filter("sh", dy=6, std=6, opacity=0.36)
            + shadow_filter("tsh", dy=4, std=3, opacity=0.35)
        )
        pg_art = office_page_graphic(kind, 114, 62, 92, 128, c_acc, c_lt)
        body = (
            '<g filter="url(#sh)">'
            '<rect x="78" y="28" width="144" height="190" rx="12" fill="url(#pg)" stroke="#c2ccd6" stroke-width="2"/>'
            f'<rect x="78" y="28" width="144" height="22" rx="8" fill="{c_mid}"/>'
            f'{pg_art}'
            '</g>'
            f'<text x="80" y="198" text-anchor="middle" font-family="{FONT}" font-weight="900" font-size="140" fill="url(#lbg)" stroke="#fff" stroke-width="5" paint-order="stroke" filter="url(#tsh)">{letter}</text>'
        )
        return svg_wrap(body, defs)

    if era == "mojave":
        # Office 2016-2019: iconic flat perspective-folded tile
        defs = shadow_filter("sh", dy=5, std=5.5, opacity=0.28)
        pg_art = office_page_graphic(kind, 134, 56, 82, 144, c_acc, c_lt)
        body = (
            '<g filter="url(#sh)">'
            f'<rect x="86" y="42" width="136" height="172" rx="10" fill="#f7f9fc" stroke="{c_mid}" stroke-width="5"/>'
            f'{pg_art}'
            f'<path d="M 28,44 L 138,24 L 138,232 L 28,212 Z" fill="{c_mid}"/>'
            f'<path d="M 28,44 L 138,24 L 138,60 L 28,72 Z" fill="{c_lt}" opacity="0.22"/>'
            f'<text x="84" y="162" text-anchor="middle" font-family="{FONT}" font-weight="700" font-size="94" fill="#fff">{letter}</text>'
            '</g>'
        )
        return svg_wrap(body, defs)

    if era == "big-sur":
        # Microsoft 365 Fluent inside a crisp pearl-white Big Sur squircle
        defs, bg = bigsur_base_defs("#ffffff", "#eceff5")
        defs += shadow_filter("bsh", dy=5, std=5, opacity=0.28)
        if kind == "word":
            right_panel = (
                f'<rect x="84" y="54" width="122" height="37" rx="10" fill="{c_br}"/>'
                f'<rect x="84" y="91" width="122" height="37" fill="{c_lt}"/>'
                f'<rect x="84" y="128" width="122" height="37" fill="{c_mid}"/>'
                f'<rect x="84" y="165" width="122" height="37" rx="10" fill="{c_dk}"/>'
            )
        elif kind == "excel":
            right_panel = (
                f'<rect x="84" y="54" width="61" height="49" rx="8" fill="{c_lt}"/>'
                f'<rect x="145" y="54" width="61" height="49" rx="8" fill="{c_br}"/>'
                f'<rect x="84" y="103" width="61" height="49" fill="{c_mid}"/>'
                f'<rect x="145" y="103" width="61" height="49" fill="{c_lt}"/>'
                f'<rect x="84" y="152" width="122" height="50" rx="10" fill="{c_dk}"/>'
            )
        else:
            right_panel = (
                f'<circle cx="138" cy="128" r="68" fill="{c_mid}"/>'
                f'<path d="M 138,128 L 138,60 A 68,68 0 0,1 206,128 Z" fill="{c_br}"/>'
                f'<path d="M 138,128 L 70,128 A 68,68 0 0,1 138,60 Z" fill="{c_lt}"/>'
            )
        body = (
            bg
            + f'<g filter="url(#bsh)">{right_panel}</g>'
            + f'<g filter="url(#bsh)"><rect x="46" y="80" width="96" height="96" rx="16" fill="{c_dk}"/>'
            + f'<rect x="46" y="80" width="96" height="48" rx="16" fill="{c_mid}" opacity="0.55"/>'
            + f'<text x="94" y="150" text-anchor="middle" font-family="{FONT}" font-weight="800" font-size="64" fill="#fff">{letter}</text></g>'
        )
        return svg_wrap(body, defs)

    # golden-gate: Liquid Glass vibrant Office squircle + frosted translucent layers
    defs, bg = goldengate_base_defs(c_br, c_mid, c_dk)
    body = (
        bg
        + f'<rect x="94" y="60" width="110" height="136" rx="20" fill="#fff" fill-opacity="0.28" stroke="#fff" stroke-opacity="0.55" stroke-width="2"/>'
        + office_page_graphic(kind, 102, 72, 92, 112, "#ffffff", "rgba(255,255,255,0.65)")
        + f'<g filter="url(#gsh)"><rect x="48" y="80" width="100" height="100" rx="22" fill="url(#ggfrost)" stroke="#fff" stroke-opacity="0.72" stroke-width="2.2"/>'
        + f'<text x="98" y="153" text-anchor="middle" font-family="{FONT}" font-weight="900" font-size="68" fill="{c_dk}">{letter}</text></g>'
    )
    return svg_wrap(body, defs)


def render_solvecraft(era: str) -> str:
    # Autodesk Fusion orange CAD cube/F motif
    if era == "tiger":
        defs = (
            '<linearGradient id="bg" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#ffb85c"/><stop offset="48%" stop-color="#f26a1b"/><stop offset="100%" stop-color="#8c2d00"/></linearGradient>'
            '<linearGradient id="metal" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#eef2f6"/><stop offset="50%" stop-color="#8a95a5"/><stop offset="100%" stop-color="#d5dde6"/></linearGradient>'
            + shadow_filter("sh", dy=7, std=7, opacity=0.40)
        )
        body = (
            '<g filter="url(#sh)">'
            '<polygon points="128,22 220,74 220,182 128,234 36,182 36,74" fill="url(#metal)" stroke="#4c5563" stroke-width="3"/>'
            '<polygon points="128,36 208,82 208,174 128,220 48,174 48,82" fill="url(#bg)"/>'
            '</g>'
            '<ellipse cx="128" cy="76" rx="74" ry="28" fill="#fff" opacity="0.28"/>'
            f'<text x="128" y="168" text-anchor="middle" font-family="{FONT}" font-weight="900" font-size="118" fill="#fff" stroke="#6b2100" stroke-width="3" paint-order="stroke">F</text>'
        )
        return svg_wrap(body, defs)

    if era == "snow-leopard":
        defs = (
            '<linearGradient id="bg" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#ffaa4c"/><stop offset="50%" stop-color="#f26a1b"/><stop offset="100%" stop-color="#a83500"/></linearGradient>'
            + shadow_filter("sh", dy=7, std=6.5, opacity=0.38)
        )
        body = (
            '<g filter="url(#sh)"><rect x="28" y="28" width="200" height="200" rx="22" fill="url(#bg)" stroke="#ffda9e" stroke-width="3.5"/></g>'
            '<rect x="34" y="34" width="188" height="90" rx="18" fill="#fff" opacity="0.24"/>'
            f'<text x="128" y="170" text-anchor="middle" font-family="{FONT}" font-weight="900" font-size="126" fill="#fff">F</text>'
        )
        return svg_wrap(body, defs)

    if era == "mountain-lion":
        defs = (
            '<radialGradient id="bg" cx="0.5" cy="0.3" r="0.72">'
            '<stop offset="0%" stop-color="#3a3f47"/><stop offset="100%" stop-color="#14161a"/></radialGradient>'
            + shadow_filter("sh", dy=6, std=6.5, opacity=0.42)
        )
        body = (
            '<g filter="url(#sh)"><rect x="28" y="28" width="200" height="200" rx="14" fill="url(#bg)"/></g>'
            '<rect x="33" y="33" width="190" height="190" rx="9" fill="none" stroke="#ff7315" stroke-width="11"/>'
            f'<text x="128" y="168" text-anchor="middle" font-family="{FONT}" font-weight="800" font-size="122" fill="#ff8a2b">F</text>'
        )
        return svg_wrap(body, defs)

    if era == "mojave":
        defs = shadow_filter("sh", dy=5, std=5.5, opacity=0.28)
        body = (
            '<g filter="url(#sh)"><rect x="28" y="28" width="200" height="200" rx="10" fill="#f26a1b"/></g>'
            '<path d="M 88,68 L 180,68 L 180,96 L 122,96 L 122,118 L 168,118 L 168,144 L 122,144 L 122,190 L 88,190 Z" fill="#fff"/>'
            '<polygon points="122,96 180,96 168,118 122,118" fill="#ffe1cc" opacity="0.55"/>'
        )
        return svg_wrap(body, defs)

    if era == "big-sur":
        defs, bg = bigsur_base_defs("#ff8f33", "#d64800")
        body = (
            bg
            + '<path d="M 84,64 L 180,64 L 180,94 L 118,94 L 118,118 L 168,118 L 168,146 L 118,146 L 118,194 L 84,194 Z" fill="#fff"/>'
            + '<path d="M 118,94 L 180,94 L 168,118 L 118,118 Z" fill="#ffd9b3" opacity="0.52"/>'
        )
        return svg_wrap(body, defs)

    defs, bg = goldengate_base_defs("#ffbc47", "#f26a1b", "#9e2a00")
    body = (
        bg
        + '<g filter="url(#gsh)">'
        + '<path d="M 84,64 L 180,64 L 180,94 L 118,94 L 118,118 L 168,118 L 168,146 L 118,146 L 118,194 L 84,194 Z" fill="url(#ggfrost)"/>'
        + '<path d="M 84,64 L 180,64 L 180,94 L 118,94 L 118,118 L 168,118 L 168,146 L 118,146 L 118,194 L 84,194 Z" fill="none" stroke="#fff" stroke-opacity="0.65" stroke-width="1.6"/>'
        + '</g>'
    )
    return svg_wrap(body, defs)


def render_steam(era: str) -> str:
    if era == "tiger":
        # Classic 2004 olive-drab / brushed-steel circular coin
        defs = (
            '<radialGradient id="coin" cx="0.38" cy="0.28" r="0.72">'
            '<stop offset="0%" stop-color="#8b9678"/><stop offset="55%" stop-color="#4e5746"/><stop offset="100%" stop-color="#262b22"/></radialGradient>'
            '<linearGradient id="rim" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#f2f5f8"/><stop offset="48%" stop-color="#8e98a3"/><stop offset="100%" stop-color="#c8d0d8"/></linearGradient>'
            '<clipPath id="cc"><circle cx="128" cy="128" r="96"/></clipPath>'
            + shadow_filter("sh", dy=7, std=7, opacity=0.44)
        )
        body = (
            '<g filter="url(#sh)"><circle cx="128" cy="128" r="106" fill="url(#rim)" stroke="#2c3328" stroke-width="3"/>'
            '<circle cx="128" cy="128" r="95" fill="url(#coin)"/></g>'
            f'<g clip-path="url(#cc)">{steam_piston_svg(122, 130, 3.35, "#dce3e8")}'
            '<ellipse cx="128" cy="54" rx="88" ry="44" fill="#fff" opacity="0.22"/></g>'
        )
        return svg_wrap(body, defs)

    if era == "snow-leopard":
        defs = (
            '<radialGradient id="coin" cx="0.35" cy="0.25" r="0.78">'
            '<stop offset="0%" stop-color="#565d66"/><stop offset="52%" stop-color="#20242a"/><stop offset="100%" stop-color="#090b0d"/></radialGradient>'
            '<linearGradient id="rim" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#ffffff"/><stop offset="45%" stop-color="#9ca5b0"/><stop offset="100%" stop-color="#d7dde4"/></linearGradient>'
            '<clipPath id="cc"><circle cx="128" cy="128" r="96"/></clipPath>'
            + shadow_filter("sh", dy=7, std=7, opacity=0.44)
        )
        body = (
            '<g filter="url(#sh)"><circle cx="128" cy="128" r="106" fill="url(#rim)" stroke="#1b1f24" stroke-width="2.5"/>'
            '<circle cx="128" cy="128" r="95" fill="url(#coin)"/></g>'
            f'<g clip-path="url(#cc)">{steam_piston_svg(122, 130, 3.35, "#f0f4f8")}'
            '<path d="M 32,32 L 224,32 L 224,116 Q 128,150 32,110 Z" fill="#fff" opacity="0.16"/></g>'
        )
        return svg_wrap(body, defs)

    if era == "mountain-lion":
        defs = (
            '<linearGradient id="coin" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#2c333c"/><stop offset="100%" stop-color="#101317"/></linearGradient>'
            '<linearGradient id="rim" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#9aa5b2"/><stop offset="100%" stop-color="#3a424d"/></linearGradient>'
            '<clipPath id="cc"><circle cx="128" cy="128" r="98"/></clipPath>'
            + shadow_filter("sh", dy=6, std=6.5, opacity=0.44)
        )
        body = (
            '<g filter="url(#sh)"><circle cx="128" cy="128" r="106" fill="url(#rim)"/>'
            '<circle cx="128" cy="128" r="97" fill="url(#coin)"/></g>'
            f'<g clip-path="url(#cc)">{steam_piston_svg(122, 130, 3.35, "#e6ecf2")}</g>'
        )
        return svg_wrap(body, defs)

    if era == "mojave":
        defs = (
            '<linearGradient id="coin" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#111d2e"/><stop offset="22%" stop-color="#051839"/>'
            '<stop offset="48%" stop-color="#0a2556"/><stop offset="76%" stop-color="#14568a"/>'
            '<stop offset="100%" stop-color="#1387b8"/></linearGradient>'
            '<clipPath id="cc"><circle cx="128" cy="128" r="102"/></clipPath>'
            + shadow_filter("sh", dy=5, std=5.5, opacity=0.30)
        )
        body = (
            '<g filter="url(#sh)"><circle cx="128" cy="128" r="102" fill="url(#coin)"/></g>'
            f'<g clip-path="url(#cc)">{steam_piston_svg(124, 130, 3.5, "#ffffff")}</g>'
        )
        return svg_wrap(body, defs)

    if era == "big-sur":
        defs, bg = bigsur_base_defs("#0c2f59", "#1387b8")
        body = bg + f'<g clip-path="url(#sqclip)">{steam_piston_svg(126, 130, 3.05, "#ffffff")}</g>'
        return svg_wrap(body, defs)

    defs, bg = goldengate_base_defs("#33d1ff", "#0e6ed9", "#08245e")
    body = bg + f'<g clip-path="url(#sqclip)" filter="url(#gsh)">{steam_piston_svg(126, 130, 3.05, "url(#ggfrost)")}</g>'
    return svg_wrap(body, defs)


def render_copilot(era: str) -> str:
    if era == "tiger":
        defs = (
            '<linearGradient id="bg" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#9e7bff"/><stop offset="55%" stop-color="#4e5bf2"/><stop offset="100%" stop-color="#1f2c8c"/></linearGradient>'
            '<linearGradient id="rim" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#f7f9fc"/><stop offset="50%" stop-color="#99a5b5"/><stop offset="100%" stop-color="#dce4ed"/></linearGradient>'
            + shadow_filter("sh", dy=7, std=7, opacity=0.40)
        )
        body = (
            '<g filter="url(#sh)"><circle cx="128" cy="128" r="106" fill="url(#rim)" stroke="#2c3566" stroke-width="2.5"/>'
            '<circle cx="128" cy="128" r="95" fill="url(#bg)"/></g>'
            '<ellipse cx="128" cy="64" rx="76" ry="36" fill="#fff" opacity="0.28"/>'
            + copilot_mascot(54, 56, 1.48, "#ffffff", "#00d4ff", goggles_fill="#253482")
        )
        return svg_wrap(body, defs)

    if era == "snow-leopard":
        defs = (
            '<radialGradient id="bg" cx="0.35" cy="0.25" r="0.82">'
            '<stop offset="0%" stop-color="#5c4bb8"/><stop offset="60%" stop-color="#282b52"/><stop offset="100%" stop-color="#131526"/></radialGradient>'
            '<linearGradient id="cp" x1="0" y1="0" x2="1" y2="1">'
            '<stop offset="0%" stop-color="#b87bff"/><stop offset="100%" stop-color="#3a86ff"/></linearGradient>'
            + shadow_filter("sh", dy=7, std=6.5, opacity=0.40)
        )
        body = (
            '<g filter="url(#sh)"><rect x="28" y="28" width="200" height="200" rx="34" fill="url(#bg)" stroke="#b4c0d4" stroke-width="3.5"/></g>'
            '<rect x="34" y="34" width="188" height="84" rx="28" fill="#fff" opacity="0.16"/>'
            + copilot_mascot(46, 52, 1.64, "url(#cp)", "#26f0ff", goggles_fill="#181b30")
        )
        return svg_wrap(body, defs)

    if era == "mountain-lion":
        defs = (
            '<radialGradient id="bg" cx="0.5" cy="0.28" r="0.78">'
            '<stop offset="0%" stop-color="#2f324d"/><stop offset="100%" stop-color="#12131f"/></radialGradient>'
            '<linearGradient id="cp" x1="0" y1="0" x2="1" y2="1">'
            '<stop offset="0%" stop-color="#a86bff"/><stop offset="100%" stop-color="#3b82f6"/></linearGradient>'
            + shadow_filter("sh", dy=6, std=6.5, opacity=0.42)
        )
        body = (
            '<g filter="url(#sh)"><rect x="28" y="28" width="200" height="200" rx="22" fill="url(#bg)"/></g>'
            '<rect x="33" y="33" width="190" height="190" rx="18" fill="none" stroke="#6c5ce7" stroke-opacity="0.7" stroke-width="5"/>'
            + copilot_mascot(46, 50, 1.64, "url(#cp)", "#00eaff", goggles_fill="#161826")
        )
        return svg_wrap(body, defs)

    if era == "mojave":
        # Clean freeform purple-to-blue gradient aviator mascot (matching Lee's icon!)
        defs = (
            '<linearGradient id="cp" x1="0" y1="0" x2="0.2" y2="1">'
            '<stop offset="0%" stop-color="#b46eff"/><stop offset="100%" stop-color="#3a6bff"/></linearGradient>'
            + shadow_filter("sh", dy=5, std=5.5, opacity=0.28)
        )
        body = f'<g filter="url(#sh)">{copilot_mascot(20, 22, 2.16, "url(#cp)", "#00e5ff", goggles_fill="#ffffff")}</g>'
        return svg_wrap(body, defs)

    if era == "big-sur":
        defs, bg = bigsur_base_defs("#3f3585", "#1c1f4a")
        defs += (
            '<linearGradient id="cp" x1="0" y1="0" x2="0.3" y2="1">'
            '<stop offset="0%" stop-color="#c996ff"/><stop offset="100%" stop-color="#5cb3ff"/></linearGradient>'
        )
        body = bg + copilot_mascot(48, 52, 1.60, "url(#cp)", "#00f0ff", goggles_fill="#1e224d")
        return svg_wrap(body, defs)

    defs, bg = goldengate_base_defs("#c87dff", "#5a5bff", "#1d2799")
    body = bg + f'<g filter="url(#gsh)">{copilot_mascot(48, 52, 1.60, "url(#ggfrost)", "#00f2ff", goggles_fill="rgba(34,42,118,0.58)")}</g>'
    return svg_wrap(body, defs)


def render_stability(era: str) -> str:
    if era == "tiger":
        defs = (
            '<linearGradient id="pl" x1="0" y1="0" x2="1" y2="1">'
            '<stop offset="0%" stop-color="#faf5e4"/><stop offset="100%" stop-color="#cfc5a7"/></linearGradient>'
            + shadow_filter("sh", dy=7, std=7, opacity=0.38)
        )
        body = (
            '<g filter="url(#sh)">'
            '<polygon points="128,128 228,174 128,220 28,174" fill="url(#pl)" stroke="#5c533e" stroke-width="3"/>'
            '<polygon points="28,174 128,220 128,236 28,190" fill="#a89e82" stroke="#5c533e" stroke-width="2.5"/>'
            '<polygon points="228,174 128,220 128,236 228,190" fill="#827860" stroke="#5c533e" stroke-width="2.5"/>'
            '</g>'
            + stability_lattice(128, 114, 2.02, "classic")
        )
        return svg_wrap(body, defs)

    if era == "snow-leopard":
        defs = (
            '<linearGradient id="pl" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#f5f8fc"/><stop offset="100%" stop-color="#c4ced9"/></linearGradient>'
            + shadow_filter("sh", dy=7, std=7, opacity=0.38)
        )
        body = (
            '<g filter="url(#sh)">'
            '<polygon points="128,124 226,172 128,218 30,172" fill="url(#pl)" stroke="#5c6878" stroke-width="2.5"/>'
            '<polygon points="30,172 128,218 128,234 30,188" fill="#9ca8b8" stroke="#5c6878" stroke-width="2"/>'
            '<polygon points="226,172 128,218 128,234 226,188" fill="#748294" stroke="#5c6878" stroke-width="2"/>'
            '</g>'
            + stability_lattice(128, 112, 2.05, "classic")
        )
        return svg_wrap(body, defs)

    if era == "mountain-lion":
        defs = (
            '<radialGradient id="bg" cx="0.5" cy="0.32" r="0.78">'
            '<stop offset="0%" stop-color="#2b3348"/><stop offset="100%" stop-color="#10141f"/></radialGradient>'
            + shadow_filter("sh", dy=6, std=6.5, opacity=0.42)
        )
        body = (
            '<g filter="url(#sh)"><rect x="28" y="28" width="200" height="200" rx="18" fill="url(#bg)"/></g>'
            '<rect x="33" y="33" width="190" height="190" rx="14" fill="none" stroke="#3694ff" stroke-opacity="0.58" stroke-width="4.5"/>'
            + stability_lattice(128, 128, 1.98, "dark")
        )
        return svg_wrap(body, defs)

    if era == "mojave":
        defs = shadow_filter("sh", dy=5, std=5.5, opacity=0.28)
        body = (
            '<g filter="url(#sh)">'
            '<polygon points="128,128 226,174 128,220 30,174" fill="#f3ecd8" stroke="#2c3340" stroke-width="3"/>'
            '<polygon points="30,174 128,220 128,232 30,186" fill="#cfc4a4" stroke="#2c3340" stroke-width="2.5"/>'
            '<polygon points="226,174 128,220 128,232 226,186" fill="#b0a484" stroke="#2c3340" stroke-width="2.5"/>'
            '</g>'
            + stability_lattice(128, 114, 2.02, "classic")
        )
        return svg_wrap(body, defs)

    if era == "big-sur":
        defs, bg = bigsur_base_defs("#1f2745", "#0e1326")
        body = bg + stability_lattice(128, 128, 1.72, "dark")
        return svg_wrap(body, defs)

    defs, bg = goldengate_base_defs("#475eff", "#3a25b8", "#161052")
    body = bg + f'<g filter="url(#gsh)">{stability_lattice(128, 128, 1.72, "glass")}</g>'
    return svg_wrap(body, defs)


def render_vscode(era: str) -> str:
    if era == "tiger":
        defs = (
            '<linearGradient id="bg" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#eef5ff"/><stop offset="100%" stop-color="#b8cce3"/></linearGradient>'
            '<linearGradient id="rim" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#ffffff"/><stop offset="50%" stop-color="#8b99ab"/><stop offset="100%" stop-color="#cfd8e3"/></linearGradient>'
            + shadow_filter("sh", dy=7, std=7, opacity=0.40)
        )
        body = (
            '<g filter="url(#sh)"><rect x="28" y="28" width="200" height="200" rx="40" fill="url(#rim)" stroke="#4c5a6b" stroke-width="2.5"/>'
            '<rect x="38" y="38" width="180" height="180" rx="32" fill="url(#bg)"/></g>'
            '<ellipse cx="128" cy="60" rx="84" ry="32" fill="#fff" opacity="0.58"/>'
            + vscode_ribbon(54, 54, 1.48, "aqua")
        )
        return svg_wrap(body, defs)

    if era == "snow-leopard":
        defs = (
            '<radialGradient id="bg" cx="0.32" cy="0.24" r="0.86">'
            '<stop offset="0%" stop-color="#1f5aa6"/><stop offset="58%" stop-color="#0d2f5c"/><stop offset="100%" stop-color="#061428"/></radialGradient>'
            + shadow_filter("sh", dy=7, std=7, opacity=0.42)
        )
        body = (
            '<g filter="url(#sh)"><rect x="28" y="28" width="200" height="200" rx="26" fill="url(#bg)" stroke="#7cb8f0" stroke-width="3.5"/></g>'
            '<rect x="34" y="34" width="188" height="86" rx="20" fill="#fff" opacity="0.16"/>'
            + vscode_ribbon(52, 52, 1.52, "flat")
        )
        return svg_wrap(body, defs)

    if era == "mountain-lion":
        defs = (
            '<radialGradient id="bg" cx="0.5" cy="0.28" r="0.78">'
            '<stop offset="0%" stop-color="#273242"/><stop offset="100%" stop-color="#0d1118"/></radialGradient>'
            + shadow_filter("sh", dy=6, std=6.5, opacity=0.42)
        )
        body = (
            '<g filter="url(#sh)"><rect x="28" y="28" width="200" height="200" rx="18" fill="url(#bg)"/></g>'
            '<rect x="33" y="33" width="190" height="190" rx="14" fill="none" stroke="#1f9cf0" stroke-opacity="0.72" stroke-width="5"/>'
            + vscode_ribbon(52, 52, 1.52, "deep")
        )
        return svg_wrap(body, defs)

    if era == "mojave":
        defs = shadow_filter("sh", dy=5, std=5.5, opacity=0.28)
        body = f'<g filter="url(#sh)">{vscode_ribbon(28, 28, 2.0, "flat")}</g>'
        return svg_wrap(body, defs)

    if era == "big-sur":
        defs, bg = bigsur_base_defs("#ffffff", "#eaedf3")
        body = bg + vscode_ribbon(54, 54, 1.48, "flat")
        return svg_wrap(body, defs)

    defs, bg = goldengate_base_defs("#47ccff", "#0a80ff", "#003999")
    body = bg + f'<g filter="url(#gsh)">{vscode_ribbon(54, 54, 1.48, "glass")}</g>'
    return svg_wrap(body, defs)


def render_antigravity(era: str) -> str:
    overlays = (
        f'<path d="{ANTIGRAVITY_ARCH_D}" fill="url(#ag_g)"/>'
        f'<path d="{ANTIGRAVITY_ARCH_D}" fill="url(#ag_r)"/>'
        f'<path d="{ANTIGRAVITY_ARCH_D}" fill="url(#ag_y)"/>'
    )
    if era == "tiger":
        defs = (
            rainbow_defs("ag")
            + '<linearGradient id="bg" x1="0" y1="0" x2="0" y2="1">'
            + '<stop offset="0%" stop-color="#f7fbff"/><stop offset="100%" stop-color="#c3d4e8"/></linearGradient>'
            + '<linearGradient id="rim" x1="0" y1="0" x2="0" y2="1">'
            + '<stop offset="0%" stop-color="#ffffff"/><stop offset="50%" stop-color="#909dad"/><stop offset="100%" stop-color="#d2dbe6"/></linearGradient>'
            + shadow_filter("sh", dy=8, std=7, opacity=0.40)
        )
        body = (
            '<g filter="url(#sh)"><circle cx="128" cy="128" r="106" fill="url(#rim)" stroke="#536275" stroke-width="2.5"/>'
            '<circle cx="128" cy="128" r="95" fill="url(#bg)"/></g>'
            '<ellipse cx="128" cy="66" rx="76" ry="34" fill="#fff" opacity="0.62"/>'
            + antigravity_arch_svg(128, 128, 3.65, "url(#ag_base)", overlays)
        )
        return svg_wrap(body, defs)

    if era == "snow-leopard":
        defs = (
            rainbow_defs("ag")
            + '<radialGradient id="bg" cx="0.35" cy="0.25" r="0.82">'
            + '<stop offset="0%" stop-color="#353b4a"/><stop offset="62%" stop-color="#191d26"/><stop offset="100%" stop-color="#0b0d12"/></radialGradient>'
            + shadow_filter("sh", dy=7, std=7, opacity=0.40)
        )
        body = (
            '<g filter="url(#sh)"><rect x="28" y="28" width="200" height="200" rx="28" fill="url(#bg)" stroke="#a3b1c2" stroke-width="3.5"/></g>'
            '<rect x="34" y="34" width="188" height="84" rx="22" fill="#fff" opacity="0.14"/>'
            + antigravity_arch_svg(128, 128, 3.7, "url(#ag_base)", overlays)
        )
        return svg_wrap(body, defs)

    if era == "mountain-lion":
        defs = (
            rainbow_defs("ag")
            + '<radialGradient id="bg" cx="0.5" cy="0.3" r="0.78">'
            + '<stop offset="0%" stop-color="#2c313d"/><stop offset="100%" stop-color="#111319"/></radialGradient>'
            + shadow_filter("sh", dy=6, std=6.5, opacity=0.40)
        )
        body = (
            '<g filter="url(#sh)"><rect x="28" y="28" width="200" height="200" rx="18" fill="url(#bg)"/></g>'
            '<rect x="33" y="33" width="190" height="190" rx="14" fill="none" stroke="#5a6578" stroke-width="4"/>'
            + antigravity_arch_svg(128, 128, 3.65, "url(#ag_base)", overlays)
        )
        return svg_wrap(body, defs)

    if era == "mojave":
        defs = rainbow_defs("ag") + shadow_filter("sh", dy=5, std=5.5, opacity=0.26)
        body = f'<g filter="url(#sh)">{antigravity_arch_svg(128, 128, 4.85, "url(#ag_base)", overlays)}</g>'
        return svg_wrap(body, defs)

    if era == "big-sur":
        defs, bg = bigsur_base_defs("#ffffff", "#eceff5")
        defs += rainbow_defs("ag")
        body = bg + antigravity_arch_svg(128, 128, 3.65, "url(#ag_base)", overlays)
        return svg_wrap(body, defs)

    # golden-gate: frosted luminous Liquid Glass tile + iridescent rainbow arch
    defs, bg = goldengate_base_defs("#f4f9ff", "#ddeaff", "#b8d2ff", clear_glass=True)
    defs += rainbow_defs("ag")
    body = bg + f'<g filter="url(#gsh)">{antigravity_arch_svg(128, 128, 3.65, "url(#ag_base)", overlays)}</g>'
    return svg_wrap(body, defs)


def news_mark_svg(x: float, y: float, size: float, fill: str, clip_id: str,
                  rx_ratio: float = 0.065, extra_attr: str = "") -> str:
    """Exact 3-piece Apple News 'N' ribbon mark scaled into (x, y, size, size)."""
    r = size * rx_ratio
    diag = (
        f"M 0,0 L {0.266 * size:.2f},0 L {size:.2f},{0.734 * size:.2f} "
        f"L {size:.2f},{size:.2f} L {0.734 * size:.2f},{size:.2f} L 0,{0.266 * size:.2f} Z"
    )
    top_right = (
        f"M {0.558 * size:.2f},0 L {size:.2f},0 L {size:.2f},{0.442 * size:.2f} "
        f"Q {0.815 * size:.2f},{0.185 * size:.2f} {0.558 * size:.2f},0 Z"
    )
    bot_left = (
        f"M 0,{0.558 * size:.2f} Q {0.185 * size:.2f},{0.815 * size:.2f} "
        f"{0.442 * size:.2f},{size:.2f} L 0,{size:.2f} Z"
    )
    return (
        f'<clipPath id="{clip_id}"><rect x="0" y="0" width="{size:.2f}" height="{size:.2f}" rx="{r:.2f}" ry="{r:.2f}"/></clipPath>'
        f'<g transform="translate({x:.2f},{y:.2f})" clip-path="url(#{clip_id})"{extra_attr}>'
        f'<path d="{diag}" fill="{fill}"/>'
        f'<path d="{top_right}" fill="{fill}"/>'
        f'<path d="{bot_left}" fill="{fill}"/>'
        '</g>'
    )


def render_news(era: str) -> str:
    """Period-authentic Apple News icon across all 6 macOS icon eras."""
    if era == "tiger":
        # Glossy Aqua pearl plaque with dimensional crimson-pink 'N' mark + dome sheen.
        defs = (
            '<linearGradient id="bg" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#ffffff"/><stop offset="58%" stop-color="#f2f4f8"/><stop offset="100%" stop-color="#d4dae6"/></linearGradient>'
            '<linearGradient id="rim" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#ffffff"/><stop offset="50%" stop-color="#aeb7c4"/><stop offset="100%" stop-color="#7c8696"/></linearGradient>'
            '<linearGradient id="red" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#ff6b86"/><stop offset="48%" stop-color="#f52348"/><stop offset="100%" stop-color="#b80d2d"/></linearGradient>'
            '<linearGradient id="gel" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#fff" stop-opacity="0.72"/><stop offset="100%" stop-color="#fff" stop-opacity="0.04"/></linearGradient>'
            '<clipPath id="cl"><rect x="28" y="28" width="200" height="200" rx="34"/></clipPath>'
            + shadow_filter("sh", dy=7, std=7, opacity=0.40)
            + shadow_filter("msh", dy=2.5, std=2.5, opacity=0.28)
        )
        mark = news_mark_svg(64, 64, 128, "url(#red)", "nmark", 0.068)
        body = (
            '<g filter="url(#sh)">'
            '<rect x="24" y="24" width="208" height="208" rx="38" fill="url(#rim)" stroke="#5c6573" stroke-width="2"/>'
            '<rect x="28" y="28" width="200" height="200" rx="34" fill="url(#bg)"/>'
            '</g>'
            f'<g filter="url(#msh)">{mark}</g>'
            '<g clip-path="url(#cl)">'
            '<ellipse cx="128" cy="46" rx="112" ry="66" fill="url(#gel)"/>'
            '</g>'
        )
        return svg_wrap(body, defs)

    if era == "snow-leopard":
        # Skeuomorphic tilted stacked magazine / newsprint card with vibrant glossy crimson 'N'.
        defs = (
            '<linearGradient id="sheet" x1="0" y1="0" x2="0.2" y2="1">'
            '<stop offset="0%" stop-color="#ffffff"/><stop offset="100%" stop-color="#e9ecf2"/></linearGradient>'
            '<linearGradient id="backsheet" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#e3e6ee"/><stop offset="100%" stop-color="#c4cad6"/></linearGradient>'
            '<linearGradient id="red" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#ff4d6c"/><stop offset="55%" stop-color="#f22146"/><stop offset="100%" stop-color="#c41234"/></linearGradient>'
            '<linearGradient id="sheen" x1="0" y1="0" x2="0.3" y2="1">'
            '<stop offset="0%" stop-color="#fff" stop-opacity="0.38"/><stop offset="100%" stop-color="#fff" stop-opacity="0"/></linearGradient>'
            '<clipPath id="sc"><rect x="34" y="34" width="188" height="188" rx="16"/></clipPath>'
            + shadow_filter("sh", dy=8, std=7.5, opacity=0.38)
        )
        mark = news_mark_svg(66, 66, 124, "url(#red)", "nmark", 0.065)
        body = (
            '<g transform="translate(128,128) rotate(5) translate(-128,-128)" filter="url(#sh)">'
            '<rect x="34" y="34" width="188" height="188" rx="16" fill="url(#backsheet)" stroke="#9aa3b2" stroke-width="2"/>'
            '</g>'
            '<g transform="translate(128,128) rotate(-4) translate(-128,-128)">'
            '<g filter="url(#sh)">'
            '<rect x="34" y="34" width="188" height="188" rx="16" fill="url(#sheet)" stroke="#b4bcc9" stroke-width="2"/>'
            '</g>'
            f'{mark}'
            '<g clip-path="url(#sc)">'
            '<path d="M 34,34 L 222,34 L 222,118 Q 128,142 34,110 Z" fill="url(#sheen)"/>'
            '</g>'
            '</g>'
        )
        return svg_wrap(body, defs)

    if era == "mountain-lion":
        # Sculpted 3D glossy white tile with metallic rim and embossed deep crimson 'N'.
        defs = (
            '<linearGradient id="bg" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#ffffff"/><stop offset="65%" stop-color="#f3f4f7"/><stop offset="100%" stop-color="#dfe2e9"/></linearGradient>'
            '<linearGradient id="red" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#ff4563"/><stop offset="100%" stop-color="#c91437"/></linearGradient>'
            '<linearGradient id="sheen" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#fff" stop-opacity="0.46"/><stop offset="100%" stop-color="#fff" stop-opacity="0"/></linearGradient>'
            + shadow_filter("sh", dy=6, std=6.5, opacity=0.38)
            + shadow_filter("msh", dy=2, std=2, opacity=0.22)
        )
        mark = news_mark_svg(62, 62, 132, "url(#red)", "nmark", 0.065)
        body = (
            '<g filter="url(#sh)">'
            '<rect x="28" y="28" width="200" height="200" rx="30" fill="url(#bg)" stroke="#a8b0bd" stroke-width="2.5"/>'
            '</g>'
            f'<g filter="url(#msh)">{mark}</g>'
            '<rect x="30" y="30" width="196" height="84" rx="28" fill="url(#sheen)"/>'
            '<rect x="31" y="31" width="194" height="194" rx="27" fill="none" stroke="#fff" stroke-opacity="0.7" stroke-width="1.5"/>'
        )
        return svg_wrap(body, defs)

    if era == "mojave":
        # Clean macOS 10.14-10.15 white rounded card with exact Apple News crimson-pink mark.
        defs = (
            '<linearGradient id="bg" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#ffffff"/><stop offset="100%" stop-color="#f2f3f6"/></linearGradient>'
            '<linearGradient id="red" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#ff4a68"/><stop offset="100%" stop-color="#f52448"/></linearGradient>'
            + shadow_filter("sh", dy=5, std=5.5, opacity=0.26)
        )
        mark = news_mark_svg(62, 62, 132, "url(#red)", "nmark", 0.065)
        body = (
            '<g filter="url(#sh)">'
            '<rect x="28" y="28" width="200" height="200" rx="38" fill="url(#bg)" stroke="#d6d9e0" stroke-width="1.6"/>'
            '</g>'
            f'{mark}'
        )
        return svg_wrap(body, defs)

    if era == "big-sur":
        # Authentic Big Sur - Tahoe white squircle with exact crimson-pink Apple News 'N'.
        defs, bg = bigsur_base_defs("#ffffff", "#f1f2f6")
        defs += (
            '<linearGradient id="red" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#ff4260"/><stop offset="100%" stop-color="#f01f44"/></linearGradient>'
        )
        mark = news_mark_svg(62, 62, 132, "url(#red)", "nmark", 0.065)
        return svg_wrap(bg + mark, defs)

    # golden-gate: frosted Liquid Glass squircle + luminous rose-crimson glass 'N'
    defs, bg = goldengate_base_defs("#ffffff", "#fff5f7", "#ffe4eb", clear_glass=True)
    defs += (
        '<linearGradient id="red" x1="0.1" y1="0" x2="0.9" y2="1">'
        '<stop offset="0%" stop-color="#ff5c77" stop-opacity="0.96"/>'
        '<stop offset="52%" stop-color="#fd3556" stop-opacity="0.94"/>'
        '<stop offset="100%" stop-color="#e31036" stop-opacity="0.96"/></linearGradient>'
        '<linearGradient id="redrim" x1="0" y1="0" x2="0" y2="1">'
        '<stop offset="0%" stop-color="#ffffff" stop-opacity="0.55"/>'
        '<stop offset="100%" stop-color="#ffffff" stop-opacity="0"/></linearGradient>'
    )
    mark = news_mark_svg(62, 62, 132, "url(#red)", "nmark", 0.065)
    body = bg + f'<g filter="url(#gsh)">{mark}</g>'
    return svg_wrap(body, defs)


def chrome_arm_path(R: float, r: float) -> str:
    """Exact 120-degree tangent Chrome arm centered at (0,0), top-red orientation."""
    s3 = 0.8660254037844386
    tx = math.sqrt(R * R - r * r)
    ty = -r
    lx = -0.5 * tx - s3 * r
    ly = -s3 * tx + 0.5 * r
    ix = -s3 * r
    iy = 0.5 * r
    return (
        f"M {ix:.2f},{iy:.2f} L {lx:.2f},{ly:.2f} "
        f"A {R:.2f},{R:.2f} 0 0,1 {tx:.2f},{ty:.2f} "
        f"L 0,{ty:.2f} A {r:.2f},{r:.2f} 0 0,0 {ix:.2f},{iy:.2f} Z"
    )


def chrome_seam_shadow_path(R: float, r: float, depth: float = 16.0) -> str:
    """Thin band along the inner-to-outer tangent seam (edge of the overlapping arm)."""
    s3 = 0.8660254037844386
    tx = math.sqrt(R * R - r * r)
    ty = -r
    ix = -s3 * r
    iy = 0.5 * r
    lx = -0.5 * tx - s3 * r
    ly = -s3 * tx + 0.5 * r
    # Outward normal pointing into the underlapping arm (green side of the red/green seam).
    dx, dy = lx - ix, ly - iy
    ln = math.hypot(dx, dy)
    nx, ny = -dy / ln, dx / ln
    # Extend both ends slightly past the inner/outer circles so the orb clip cleanly trims them.
    px0, py0 = ix - dx / ln * 4.0, iy - dy / ln * 4.0
    px1, py1 = lx + dx / ln * 8.0, ly + dy / ln * 8.0
    return (
        f"M {px0:.2f},{py0:.2f} L {px1:.2f},{py1:.2f} "
        f"L {px1 + nx * depth:.2f},{py1 + ny * depth:.2f} "
        f"L {px0 + nx * depth:.2f},{py0 + ny * depth:.2f} Z"
    )


def chrome_seam_grad_def(gid: str, R: float, r: float, depth: float, opacity: float) -> str:
    s3 = 0.8660254037844386
    tx = math.sqrt(R * R - r * r)
    ix = -s3 * r
    iy = 0.5 * r
    lx = -0.5 * tx - s3 * r
    ly = -s3 * tx + 0.5 * r
    dx, dy = lx - ix, ly - iy
    ln = math.hypot(dx, dy)
    nx, ny = -dy / ln, dx / ln
    mx, my = (ix + lx) * 0.5, (iy + ly) * 0.5
    return (
        f'<linearGradient id="{gid}" gradientUnits="userSpaceOnUse" '
        f'x1="{mx:.2f}" y1="{my:.2f}" x2="{mx + nx * depth:.2f}" y2="{my + ny * depth:.2f}">'
        f'<stop offset="0%" stop-color="#000" stop-opacity="{opacity:.2f}"/>'
        f'<stop offset="100%" stop-color="#000" stop-opacity="0"/>'
        '</linearGradient>'
    )


def render_chrome(era: str) -> str:
    """Period-authentic Google Chrome icon across all 6 macOS icon eras."""
    if era == "tiger":
        # Pre-2008 speculative OS X Aqua Chrome: brushed-silver Safari-style bezel + glossy Aqua gel orb.
        R, rw, rb = 90.0, 42.0, 34.0
        arm = chrome_arm_path(R, rw)
        seam = chrome_seam_shadow_path(R, rw, 16.0)
        defs = (
            '<linearGradient id="bezel" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#f8fbff"/><stop offset="32%" stop-color="#cfd6e2"/>'
            '<stop offset="56%" stop-color="#7c8796"/><stop offset="82%" stop-color="#b8c2d0"/>'
            '<stop offset="100%" stop-color="#e4eaf2"/></linearGradient>'
            '<linearGradient id="bezel_in" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#5c6776"/><stop offset="100%" stop-color="#d8e0ea"/></linearGradient>'
            '<radialGradient id="red" cx="0.35" cy="0.22" r="0.9">'
            '<stop offset="0%" stop-color="#ff6b59"/><stop offset="55%" stop-color="#e02719"/><stop offset="100%" stop-color="#9c0c08"/></radialGradient>'
            '<radialGradient id="yel" cx="0.65" cy="0.4" r="0.95">'
            '<stop offset="0%" stop-color="#ffec66"/><stop offset="55%" stop-color="#f5ba14"/><stop offset="100%" stop-color="#b87800"/></radialGradient>'
            '<radialGradient id="grn" cx="0.35" cy="0.65" r="0.95">'
            '<stop offset="0%" stop-color="#6ce882"/><stop offset="55%" stop-color="#22ad3d"/><stop offset="100%" stop-color="#0e611e"/></radialGradient>'
            '<linearGradient id="blue" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#8cdbff"/><stop offset="42%" stop-color="#2286f0"/><stop offset="100%" stop-color="#083a8c"/></linearGradient>'
            '<linearGradient id="collar" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#ffffff"/><stop offset="55%" stop-color="#dde4ee"/><stop offset="100%" stop-color="#9aa5b5"/></linearGradient>'
            '<linearGradient id="gel" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#ffffff" stop-opacity="0.72"/>'
            '<stop offset="55%" stop-color="#ffffff" stop-opacity="0.14"/>'
            '<stop offset="100%" stop-color="#ffffff" stop-opacity="0"/></linearGradient>'
            '<linearGradient id="bgel" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#ffffff" stop-opacity="0.80"/>'
            '<stop offset="100%" stop-color="#ffffff" stop-opacity="0"/></linearGradient>'
            + chrome_seam_grad_def("sg", R, rw, 16.0, 0.30)
            + f'<clipPath id="orb"><circle cx="0" cy="0" r="{R:.2f}"/></clipPath>'
            + shadow_filter("sh", dy=7, std=7, opacity=0.42)
        )
        body = (
            '<g transform="translate(128,128)">'
            '<g filter="url(#sh)">'
            '<circle cx="0" cy="0" r="105" fill="url(#bezel)" stroke="#4c5563" stroke-width="2"/>'
            '<circle cx="0" cy="0" r="93" fill="url(#bezel_in)"/>'
            '</g>'
            '<g clip-path="url(#orb)">'
            f'<path d="{arm}" fill="url(#red)" stroke="#e02719" stroke-width="0.6"/>'
            f'<path d="{arm}" fill="url(#yel)" stroke="#f5ba14" stroke-width="0.6" transform="rotate(120)"/>'
            f'<path d="{arm}" fill="url(#grn)" stroke="#22ad3d" stroke-width="0.6" transform="rotate(240)"/>'
            f'<path d="{seam}" fill="url(#sg)"/>'
            f'<path d="{seam}" fill="url(#sg)" transform="rotate(120)"/>'
            f'<path d="{seam}" fill="url(#sg)" transform="rotate(240)"/>'
            '<ellipse cx="0" cy="-46" rx="70" ry="38" fill="url(#gel)"/>'
            '<ellipse cx="0" cy="68" rx="44" ry="18" fill="#ffffff" opacity="0.16"/>'
            '</g>'
            f'<circle cx="0" cy="0" r="{rw:.2f}" fill="url(#collar)" stroke="#687280" stroke-width="0.8"/>'
            f'<circle cx="0" cy="0" r="{rb:.2f}" fill="url(#blue)"/>'
            '<ellipse cx="0" cy="-14" rx="22" ry="12" fill="url(#bgel)"/>'
            f'<circle cx="0" cy="0" r="{R:.2f}" fill="none" stroke="#000" stroke-opacity="0.22" stroke-width="1.2"/>'
            '</g>'
        )
        return svg_wrap(body, defs)

    if era == "snow-leopard":
        # Authentic 2008-2011 original glossy 3D Chrome sphere.
        R, rw, rb = 102.0, 46.0, 38.0
        arm = chrome_arm_path(R, rw)
        seam = chrome_seam_shadow_path(R, rw, 18.0)
        defs = (
            '<radialGradient id="red" cx="0.32" cy="0.2" r="0.95">'
            '<stop offset="0%" stop-color="#f75b4d"/><stop offset="52%" stop-color="#d92b1e"/><stop offset="100%" stop-color="#9e1109"/></radialGradient>'
            '<radialGradient id="yel" cx="0.72" cy="0.35" r="0.98">'
            '<stop offset="0%" stop-color="#ffe854"/><stop offset="52%" stop-color="#f5bf18"/><stop offset="100%" stop-color="#c28300"/></radialGradient>'
            '<radialGradient id="grn" cx="0.28" cy="0.62" r="0.98">'
            '<stop offset="0%" stop-color="#60d96b"/><stop offset="52%" stop-color="#2ea33a"/><stop offset="100%" stop-color="#15631e"/></radialGradient>'
            '<radialGradient id="blue" cx="0.45" cy="0.3" r="0.78">'
            '<stop offset="0%" stop-color="#80ccff"/><stop offset="42%" stop-color="#257ee0"/><stop offset="100%" stop-color="#0d3d85"/></radialGradient>'
            '<linearGradient id="collar" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#ffffff"/><stop offset="60%" stop-color="#eef1f6"/><stop offset="100%" stop-color="#b4becb"/></linearGradient>'
            '<linearGradient id="orbgloss" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#ffffff" stop-opacity="0.58"/>'
            '<stop offset="48%" stop-color="#ffffff" stop-opacity="0.08"/>'
            '<stop offset="100%" stop-color="#ffffff" stop-opacity="0"/></linearGradient>'
            '<radialGradient id="ao" cx="0.5" cy="0.46" r="0.56">'
            '<stop offset="68%" stop-color="#000" stop-opacity="0"/>'
            '<stop offset="100%" stop-color="#000" stop-opacity="0.28"/></radialGradient>'
            '<linearGradient id="bgloss" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#fff" stop-opacity="0.76"/><stop offset="100%" stop-color="#fff" stop-opacity="0"/></linearGradient>'
            + chrome_seam_grad_def("sg", R, rw, 18.0, 0.34)
            + f'<clipPath id="orb"><circle cx="0" cy="0" r="{R:.2f}"/></clipPath>'
            + shadow_filter("sh", dy=7, std=7, opacity=0.40)
        )
        body = (
            '<g transform="translate(128,128)">'
            '<g filter="url(#sh)">'
            '<g clip-path="url(#orb)">'
            f'<path d="{arm}" fill="url(#red)" stroke="#d92b1e" stroke-width="0.6"/>'
            f'<path d="{arm}" fill="url(#yel)" stroke="#f5bf18" stroke-width="0.6" transform="rotate(120)"/>'
            f'<path d="{arm}" fill="url(#grn)" stroke="#2ea33a" stroke-width="0.6" transform="rotate(240)"/>'
            f'<path d="{seam}" fill="url(#sg)"/>'
            f'<path d="{seam}" fill="url(#sg)" transform="rotate(120)"/>'
            f'<path d="{seam}" fill="url(#sg)" transform="rotate(240)"/>'
            f'<circle cx="0" cy="0" r="{R:.2f}" fill="url(#ao)"/>'
            '<ellipse cx="0" cy="-54" rx="76" ry="42" fill="url(#orbgloss)"/>'
            '</g>'
            '</g>'
            f'<circle cx="0" cy="0" r="{rw:.2f}" fill="url(#collar)" stroke="#000" stroke-opacity="0.16" stroke-width="1"/>'
            f'<circle cx="0" cy="0" r="{rb:.2f}" fill="url(#blue)"/>'
            '<ellipse cx="0" cy="-16" rx="24" ry="13" fill="url(#bgloss)"/>'
            f'<circle cx="0" cy="0" r="{R:.2f}" fill="none" stroke="#fff" stroke-opacity="0.32" stroke-width="1.5"/>'
            '</g>'
        )
        return svg_wrap(body, defs)

    if era == "mountain-lion":
        # Authentic 2011-2014 semi-flat softly beveled gradient Chrome logo.
        R, rw, rb = 101.0, 45.0, 37.0
        arm = chrome_arm_path(R, rw)
        seam = chrome_seam_shadow_path(R, rw, 14.0)
        defs = (
            '<linearGradient id="red" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#e35042"/><stop offset="100%" stop-color="#c43226"/></linearGradient>'
            '<linearGradient id="yel" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#fcd038"/><stop offset="100%" stop-color="#e6a800"/></linearGradient>'
            '<linearGradient id="grn" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#48b861"/><stop offset="100%" stop-color="#228c3a"/></linearGradient>'
            '<linearGradient id="blue" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#70b5ed"/><stop offset="100%" stop-color="#2974c7"/></linearGradient>'
            + chrome_seam_grad_def("sg", R, rw, 14.0, 0.22)
            + f'<clipPath id="orb"><circle cx="0" cy="0" r="{R:.2f}"/></clipPath>'
            + shadow_filter("sh", dy=6, std=6, opacity=0.32)
        )
        body = (
            '<g transform="translate(128,128)">'
            '<g filter="url(#sh)">'
            '<g clip-path="url(#orb)">'
            f'<path d="{arm}" fill="url(#red)" stroke="#c43226" stroke-width="0.6"/>'
            f'<path d="{arm}" fill="url(#yel)" stroke="#e6a800" stroke-width="0.6" transform="rotate(120)"/>'
            f'<path d="{arm}" fill="url(#grn)" stroke="#228c3a" stroke-width="0.6" transform="rotate(240)"/>'
            f'<path d="{seam}" fill="url(#sg)"/>'
            f'<path d="{seam}" fill="url(#sg)" transform="rotate(120)"/>'
            f'<path d="{seam}" fill="url(#sg)" transform="rotate(240)"/>'
            '</g>'
            '</g>'
            f'<circle cx="0" cy="0" r="{rw:.2f}" fill="#f7f9fc"/>'
            f'<circle cx="0" cy="0" r="{rb:.2f}" fill="url(#blue)"/>'
            f'<circle cx="0" cy="0" r="{R:.2f}" fill="none" stroke="#fff" stroke-opacity="0.22" stroke-width="1.2"/>'
            '</g>'
        )
        return svg_wrap(body, defs)

    if era == "mojave":
        # Authentic 2014-2022 flat Material Design Chrome icon.
        R, rw, rb = 100.0, 45.0, 36.5
        arm = chrome_arm_path(R, rw)
        seam = chrome_seam_shadow_path(R, rw, 11.0)
        defs = (
            chrome_seam_grad_def("sg", R, rw, 11.0, 0.16)
            + f'<clipPath id="orb"><circle cx="0" cy="0" r="{R:.2f}"/></clipPath>'
            + shadow_filter("sh", dy=5, std=5.5, opacity=0.25)
        )
        body = (
            '<g transform="translate(128,128)">'
            '<g filter="url(#sh)">'
            '<g clip-path="url(#orb)">'
            f'<path d="{arm}" fill="#db4437" stroke="#db4437" stroke-width="0.6"/>'
            f'<path d="{arm}" fill="#ffcd40" stroke="#ffcd40" stroke-width="0.6" transform="rotate(120)"/>'
            f'<path d="{arm}" fill="#0f9d58" stroke="#0f9d58" stroke-width="0.6" transform="rotate(240)"/>'
            f'<path d="{seam}" fill="url(#sg)"/>'
            f'<path d="{seam}" fill="url(#sg)" transform="rotate(120)"/>'
            f'<path d="{seam}" fill="url(#sg)" transform="rotate(240)"/>'
            '</g>'
            '</g>'
            f'<circle cx="0" cy="0" r="{rw:.2f}" fill="#ffffff"/>'
            f'<circle cx="0" cy="0" r="{rb:.2f}" fill="#4285f4"/>'
            '</g>'
        )
        return svg_wrap(body, defs)

    if era == "big-sur":
        # Modern 2022+ vibrant flat Chrome logo inside a white macOS squircle.
        R, rw, rb = 78.0, 37.0, 30.5
        arm = chrome_arm_path(R, rw)
        defs, bg = bigsur_base_defs("#ffffff", "#f1f3f6")
        body = (
            bg
            + '<g transform="translate(128,128)">'
            f'<path d="{arm}" fill="#ea4335" stroke="#ea4335" stroke-width="0.5"/>'
            f'<path d="{arm}" fill="#fbbc04" stroke="#fbbc04" stroke-width="0.5" transform="rotate(120)"/>'
            f'<path d="{arm}" fill="#34a853" stroke="#34a853" stroke-width="0.5" transform="rotate(240)"/>'
            f'<circle cx="0" cy="0" r="{rw:.2f}" fill="#ffffff"/>'
            f'<circle cx="0" cy="0" r="{rb:.2f}" fill="#1a73e8"/>'
            '</g>'
        )
        return svg_wrap(body, defs)

    # golden-gate: frosted Liquid Glass squircle + jewel-like translucent glass Chrome orb.
    R, rw, rb = 78.0, 37.0, 30.5
    arm = chrome_arm_path(R, rw)
    defs, bg = goldengate_base_defs("#ffffff", "#f5f9ff", "#e5efff", clear_glass=True)
    defs += (
        '<linearGradient id="red" x1="0" y1="0" x2="1" y2="1">'
        '<stop offset="0%" stop-color="#ff5e4d"/><stop offset="100%" stop-color="#e02b1d"/></linearGradient>'
        '<linearGradient id="yel" x1="0" y1="0" x2="1" y2="1">'
        '<stop offset="0%" stop-color="#ffdc40"/><stop offset="100%" stop-color="#f0a800"/></linearGradient>'
        '<linearGradient id="grn" x1="0" y1="0" x2="1" y2="1">'
        '<stop offset="0%" stop-color="#48d66b"/><stop offset="100%" stop-color="#209e40"/></linearGradient>'
        '<linearGradient id="blue" x1="0" y1="0" x2="0" y2="1">'
        '<stop offset="0%" stop-color="#5cb0ff"/><stop offset="100%" stop-color="#1466e0"/></linearGradient>'
        '<linearGradient id="orbsh" x1="0" y1="0" x2="0" y2="1">'
        '<stop offset="0%" stop-color="#fff" stop-opacity="0.46"/><stop offset="100%" stop-color="#fff" stop-opacity="0"/></linearGradient>'
        f'<clipPath id="orb"><circle cx="0" cy="0" r="{R:.2f}"/></clipPath>'
    )
    body = (
        bg
        + '<g transform="translate(128,128)" filter="url(#gsh)">'
        '<g clip-path="url(#orb)">'
        f'<path d="{arm}" fill="url(#red)" stroke="#e02b1d" stroke-width="0.5"/>'
        f'<path d="{arm}" fill="url(#yel)" stroke="#f0a800" stroke-width="0.5" transform="rotate(120)"/>'
        f'<path d="{arm}" fill="url(#grn)" stroke="#209e40" stroke-width="0.5" transform="rotate(240)"/>'
        '<ellipse cx="0" cy="-42" rx="58" ry="30" fill="url(#orbsh)"/>'
        '</g>'
        f'<circle cx="0" cy="0" r="{rw:.2f}" fill="#ffffff" fill-opacity="0.94"/>'
        f'<circle cx="0" cy="0" r="{rb:.2f}" fill="url(#blue)"/>'
        '<ellipse cx="0" cy="-12" rx="18" ry="9" fill="#ffffff" fill-opacity="0.34"/>'
        '</g>'
    )
    return svg_wrap(body, defs)


def render_launchpad_retro(era: str) -> str:
    """Period-authentic Launchpad rocket icons for Tiger (Aqua) and Snow Leopard (aluminium)."""
    if era == "tiger":
        # Brushed-silver Safari-style bezel + glowing Aqua sapphire gel dome + glossy silver rocket.
        defs = (
            '<linearGradient id="bezel" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#f8fbff"/><stop offset="32%" stop-color="#cfd6e2"/>'
            '<stop offset="56%" stop-color="#7c8796"/><stop offset="82%" stop-color="#b8c2d0"/>'
            '<stop offset="100%" stop-color="#e4eaf2"/></linearGradient>'
            '<linearGradient id="dome" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#7ad4ff"/><stop offset="46%" stop-color="#1e82eb"/><stop offset="100%" stop-color="#093c8f"/></linearGradient>'
            '<linearGradient id="gel" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#ffffff" stop-opacity="0.72"/>'
            '<stop offset="55%" stop-color="#ffffff" stop-opacity="0.14"/>'
            '<stop offset="100%" stop-color="#ffffff" stop-opacity="0"/></linearGradient>'
            '<linearGradient id="rocket" x1="0" y1="0" x2="1" y2="1">'
            '<stop offset="0%" stop-color="#ffffff"/><stop offset="55%" stop-color="#e6ecf5"/><stop offset="100%" stop-color="#a8b4c4"/></linearGradient>'
            '<linearGradient id="fin" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#dce4ef"/><stop offset="100%" stop-color="#8b97a8"/></linearGradient>'
            '<linearGradient id="flame" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#fff07a"/><stop offset="48%" stop-color="#ff991f"/><stop offset="100%" stop-color="#e83b14"/></linearGradient>'
            '<linearGradient id="port" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#5cc2ff"/><stop offset="100%" stop-color="#0b4694"/></linearGradient>'
            '<clipPath id="orb"><circle cx="0" cy="0" r="91"/></clipPath>'
            + shadow_filter("sh", dy=7, std=7, opacity=0.42)
            + shadow_filter("rsh", dy=3, std=3, opacity=0.38)
        )
        body = (
            '<g transform="translate(128,128)">'
            '<g filter="url(#sh)">'
            '<circle cx="0" cy="0" r="105" fill="url(#bezel)" stroke="#4c5563" stroke-width="2"/>'
            '<circle cx="0" cy="0" r="91" fill="url(#dome)"/>'
            '</g>'
            '<g clip-path="url(#orb)">'
            '<ellipse cx="0" cy="-46" rx="70" ry="38" fill="url(#gel)"/>'
            '<ellipse cx="0" cy="66" rx="44" ry="18" fill="#6cc8ff" opacity="0.24"/>'
            '</g>'
            '<g transform="translate(0,2) rotate(45)" filter="url(#rsh)">'
            # Exhaust flame
            '<path d="M -9,34 Q 0,68 9,34 Q 0,42 -9,34 Z" fill="url(#flame)"/>'
            # Swept side fins
            '<path d="M -18,12 C -32,18 -38,34 -34,42 C -26,38 -18,32 -14,28 Z" fill="url(#fin)" stroke="#687385" stroke-width="1"/>'
            '<path d="M 18,12 C 32,18 38,34 34,42 C 26,38 18,32 14,28 Z" fill="url(#fin)" stroke="#687385" stroke-width="1"/>'
            # Main rocket fuselage
            '<path d="M 0,-56 C 22,-34 25,-2 18,32 L -18,32 C -25,-2 -22,-34 0,-56 Z" fill="url(#rocket)" stroke="#6c7787" stroke-width="1.2"/>'
            # Center ridge tail fin
            '<path d="M -3,20 L 0,38 L 3,20 Z" fill="#9ba6b5"/>'
            # Recessed Aqua glass porthole
            '<circle cx="0" cy="-14" r="11" fill="#6e7a8c"/>'
            '<circle cx="0" cy="-14" r="8.2" fill="url(#port)"/>'
            '<ellipse cx="-2.5" cy="-17" rx="3.4" ry="2.2" fill="#ffffff" opacity="0.72"/>'
            '</g>'
            '<circle cx="0" cy="0" r="91" fill="none" stroke="#000" stroke-opacity="0.22" stroke-width="1.2"/>'
            '</g>'
        )
        return svg_wrap(body, defs)

    # snow-leopard: glossy brushed-aluminium medallion + 3D graphite rocket & Aqua-blue porthole.
    defs = (
        '<linearGradient id="alu" x1="0" y1="0" x2="0" y2="1">'
        '<stop offset="0%" stop-color="#f9fbfd"/><stop offset="45%" stop-color="#d5dbe4"/><stop offset="100%" stop-color="#929baa"/></linearGradient>'
        '<linearGradient id="alu_rim" x1="0" y1="0" x2="0" y2="1">'
        '<stop offset="0%" stop-color="#ffffff"/><stop offset="50%" stop-color="#a6afbd"/><stop offset="100%" stop-color="#5d6675"/></linearGradient>'
        '<linearGradient id="sheen" x1="0" y1="0" x2="0" y2="1">'
        '<stop offset="0%" stop-color="#ffffff" stop-opacity="0.52"/><stop offset="100%" stop-color="#ffffff" stop-opacity="0"/></linearGradient>'
        '<linearGradient id="rocket" x1="0" y1="0" x2="1" y2="1">'
        '<stop offset="0%" stop-color="#5e6773"/><stop offset="55%" stop-color="#333842"/><stop offset="100%" stop-color="#1b1f26"/></linearGradient>'
        '<linearGradient id="port" x1="0" y1="0" x2="0" y2="1">'
        '<stop offset="0%" stop-color="#87dcff"/><stop offset="55%" stop-color="#2286e8"/><stop offset="100%" stop-color="#0f4994"/></linearGradient>'
        '<clipPath id="disc"><circle cx="0" cy="0" r="98"/></clipPath>'
        + shadow_filter("sh", dy=7, std=7, opacity=0.38)
        + shadow_filter("rsh", dy=2, std=2, opacity=0.28)
    )
    body = (
        '<g transform="translate(128,128)">'
        '<g filter="url(#sh)">'
        '<circle cx="0" cy="0" r="103" fill="url(#alu_rim)" stroke="#4d5563" stroke-width="1.5"/>'
        '<circle cx="0" cy="0" r="97" fill="url(#alu)"/>'
        '</g>'
        '<g clip-path="url(#disc)">'
        '<ellipse cx="0" cy="-54" rx="82" ry="44" fill="url(#sheen)"/>'
        '</g>'
        '<g transform="translate(0,2) rotate(45)" filter="url(#rsh)">'
        # Sculpted graphite exhaust teardrop
        '<path d="M -8,36 Q 0,64 8,36 Q 0,44 -8,36 Z" fill="url(#rocket)"/>'
        # Side fins
        '<path d="M -18,12 C -32,18 -38,34 -34,42 C -26,38 -18,32 -14,28 Z" fill="url(#rocket)"/>'
        '<path d="M 18,12 C 32,18 38,34 34,42 C 26,38 18,32 14,28 Z" fill="url(#rocket)"/>'
        # Fuselage
        '<path d="M 0,-56 C 22,-34 25,-2 18,32 L -18,32 C -25,-2 -22,-34 0,-56 Z" fill="url(#rocket)"/>'
        # Subtle metallic highlight along left curve
        '<path d="M -2,-50 C -17,-31 -20,-4 -14,26" fill="none" stroke="#ffffff" stroke-opacity="0.28" stroke-width="2.2" stroke-linecap="round"/>'
        # Aqua glass porthole
        '<circle cx="0" cy="-14" r="11" fill="#181b21"/>'
        '<circle cx="0" cy="-14" r="8.2" fill="url(#port)"/>'
        '<ellipse cx="-2.5" cy="-17" rx="3.2" ry="2.0" fill="#ffffff" opacity="0.68"/>'
        '</g>'
        '</g>'
    )
    return svg_wrap(body, defs)


def _nordvpn_peaks_svg(fill: str, extra_style: str = "", scale: float = 1.0, cy: float = 128.0) -> str:
    """Iconic 3-peak alpine crest silhouette centered around (128, cy)."""
    # Drawn in a local 256x256 space around (128, 128) and scaled cleanly.
    path = (
        "M 56,162 "
        "L 92,102 L 106,122 L 128,82 L 150,122 L 164,102 L 200,162 "
        "L 170,152 L 158,130 L 146,144 L 128,112 L 110,144 L 98,130 L 86,152 Z"
    )
    # Better crisp NordVPN-style faceted mountain silhouette (flat bottom arch cut).
    mountain = (
        "M 56,154 "
        "C 66,118 82,98 92,98 L 104,116 L 128,74 L 152,116 L 164,98 "
        "C 174,98 190,118 200,154 "
        "L 180,144 L 162,116 L 150,136 L 128,100 L 106,136 L 94,116 L 76,144 Z"
    )
    tf = f' transform="translate(128,{cy:.1f}) scale({scale:.3f}) translate(-128,-128)"' if scale != 1.0 or cy != 128.0 else ""
    return f'<path d="{mountain}" fill="{fill}"{extra_style}{tf}/>'


def render_nordvpn(era: str) -> str:
    if era == "tiger":
        defs = (
            '<linearGradient id="nvbg" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#64cfff"/>'
            '<stop offset="48%" stop-color="#1278ef"/>'
            '<stop offset="100%" stop-color="#0840ad"/></linearGradient>'
            '<linearGradient id="nvgl" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#fff" stop-opacity="0.72"/>'
            '<stop offset="100%" stop-color="#fff" stop-opacity="0"/></linearGradient>'
            + shadow_filter("sh", dy=6, std=6.5, opacity=0.36)
            + shadow_filter("gsh", dy=2.5, std=2.5, opacity=0.32)
        )
        body = (
            '<g filter="url(#sh)">'
            '<circle cx="128" cy="128" r="102" fill="url(#nvbg)" stroke="#07348f" stroke-width="2.5"/>'
            '</g>'
            '<ellipse cx="128" cy="76" rx="76" ry="38" fill="url(#nvgl)"/>'
            f'<g filter="url(#gsh)">{_nordvpn_peaks_svg("#ffffff", scale=1.08, cy=136)}</g>'
        )
        return svg_wrap(body, defs)

    if era == "snow-leopard":
        defs = (
            '<linearGradient id="nvring" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#f3f4f6"/>'
            '<stop offset="50%" stop-color="#9ca3af"/>'
            '<stop offset="100%" stop-color="#4b5563"/></linearGradient>'
            '<linearGradient id="nvbg" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#4f9eff"/>'
            '<stop offset="50%" stop-color="#1e62d8"/>'
            '<stop offset="100%" stop-color="#0b2f7d"/></linearGradient>'
            '<linearGradient id="nvgl" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#fff" stop-opacity="0.58"/>'
            '<stop offset="100%" stop-color="#fff" stop-opacity="0"/></linearGradient>'
            + shadow_filter("sh", dy=6, std=6.5, opacity=0.38)
            + shadow_filter("gsh", dy=2.5, std=2.5, opacity=0.35)
        )
        body = (
            '<g filter="url(#sh)">'
            '<circle cx="128" cy="128" r="104" fill="url(#nvring)" stroke="#374151" stroke-width="2"/>'
            '<circle cx="128" cy="128" r="91" fill="url(#nvbg)" stroke="#08245f" stroke-width="2"/>'
            '</g>'
            '<ellipse cx="128" cy="82" rx="68" ry="34" fill="url(#nvgl)"/>'
            f'<g filter="url(#gsh)">{_nordvpn_peaks_svg("#ffffff", scale=1.00, cy=134)}</g>'
        )
        return svg_wrap(body, defs)

    if era == "mountain-lion":
        defs = (
            '<linearGradient id="nvbg" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#5d9dff"/>'
            '<stop offset="52%" stop-color="#2c63dc"/>'
            '<stop offset="100%" stop-color="#163a96"/></linearGradient>'
            '<linearGradient id="nvgl" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#fff" stop-opacity="0.34"/>'
            '<stop offset="100%" stop-color="#fff" stop-opacity="0"/></linearGradient>'
            + shadow_filter("sh", dy=6, std=6.5, opacity=0.38)
            + shadow_filter("gsh", dy=3, std=3, opacity=0.34)
        )
        body = (
            '<g filter="url(#sh)">'
            '<rect x="28" y="28" width="200" height="200" rx="44" fill="url(#nvbg)" stroke="#122d73" stroke-width="2.5"/>'
            '</g>'
            '<rect x="30" y="30" width="196" height="90" rx="42" fill="url(#nvgl)"/>'
            f'<g filter="url(#gsh)">{_nordvpn_peaks_svg("#ffffff", scale=1.06, cy=136)}</g>'
        )
        return svg_wrap(body, defs)

    if era == "mojave":
        defs = (
            '<linearGradient id="nvbg" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#5696ff"/>'
            '<stop offset="100%" stop-color="#2b5ee0"/></linearGradient>'
            + shadow_filter("sh", dy=5, std=5.5, opacity=0.32)
            + shadow_filter("gsh", dy=2, std=2, opacity=0.20)
        )
        body = (
            '<g filter="url(#sh)"><circle cx="128" cy="128" r="102" fill="url(#nvbg)"/></g>'
            f'<g filter="url(#gsh)">{_nordvpn_peaks_svg("#ffffff", scale=1.08, cy=136)}</g>'
        )
        return svg_wrap(body, defs)

    if era == "big-sur":
        defs, bg = bigsur_base_defs("#5496ff", "#1f4ed8")
        defs += shadow_filter("gsh", dy=2.5, std=3, opacity=0.24)
        body = (
            bg
            + '<circle cx="128" cy="128" r="76" fill="#ffffff" fill-opacity="0.14"/>'
            + f'<g filter="url(#gsh)">{_nordvpn_peaks_svg("#ffffff", scale=1.02, cy=136)}</g>'
        )
        return svg_wrap(body, defs)

    # golden-gate (Liquid Glass)
    defs, bg = goldengate_base_defs("#67c8ff", "#2563eb", "#172554")
    body = (
        bg
        + '<circle cx="128" cy="128" r="76" fill="#ffffff" fill-opacity="0.14" stroke="#ffffff" stroke-opacity="0.35" stroke-width="1.8"/>'
        + f'<g filter="url(#gsh)">{_nordvpn_peaks_svg("url(#ggfrost)", scale=1.04, cy=136)}</g>'
    )
    return svg_wrap(body, defs)


def _arc_wedge_path(cx: float, cy: float, r_in: float, r_out: float, a0_deg: float, a1_deg: float) -> str:
    a0 = math.radians(a0_deg)
    a1 = math.radians(a1_deg)
    large = 1 if (a1_deg - a0_deg) > 180 else 0
    x0o, y0o = cx + r_out * math.cos(a0), cy + r_out * math.sin(a0)
    x1o, y1o = cx + r_out * math.cos(a1), cy + r_out * math.sin(a1)
    x1i, y1i = cx + r_in * math.cos(a1), cy + r_in * math.sin(a1)
    x0i, y0i = cx + r_in * math.cos(a0), cy + r_in * math.sin(a0)
    return (
        f"M {x0o:.2f},{y0o:.2f} "
        f"A {r_out:.2f},{r_out:.2f} 0 {large} 1 {x1o:.2f},{y1o:.2f} "
        f"L {x1i:.2f},{y1i:.2f} "
        f"A {r_in:.2f},{r_in:.2f} 0 {large} 0 {x0i:.2f},{y0i:.2f} Z"
    )


def _filelight_sunburst_svg(scale: float = 1.0, stroke_c: str = "#ffffff", stroke_w: float = 2.4, opacity: float = 1.0) -> str:
    # Inner ring wedges (r=28..56)
    inner = [
        (-90, 22, "#14b8a6"),
        (22, 118, "#0ea5e9"),
        (118, 206, "#f59e0b"),
        (206, 270, "#8b5cf6"),
    ]
    # Outer ring wedges (r=59..86)
    outer = [
        (-90, -24, "#2dd4bf"),
        (-24, 22, "#0d9488"),
        (22, 74, "#38bdf8"),
        (74, 118, "#0284c7"),
        (118, 172, "#fbbf24"),
        (172, 206, "#f43f5e"),
        (206, 244, "#a78bfa"),
    ]
    parts = [
        f'<path d="{_arc_wedge_path(128, 128, 28, 56, a0, a1)}" fill="{col}" stroke="{stroke_c}" stroke-width="{stroke_w}"/>'
        for a0, a1, col in inner
    ] + [
        f'<path d="{_arc_wedge_path(128, 128, 59, 86, a0, a1)}" fill="{col}" stroke="{stroke_c}" stroke-width="{stroke_w}"/>'
        for a0, a1, col in outer
    ]
    parts.append(f'<circle cx="128" cy="128" r="24" fill="#f8fafc" stroke="{stroke_c}" stroke-width="{stroke_w}"/>')
    tf = f' transform="translate(128,128) scale({scale:.3f}) translate(-128,-128)"' if scale != 1.0 else ""
    op = f' opacity="{opacity:.2f}"' if opacity != 1.0 else ""
    return f'<g{tf}{op}>{"".join(parts)}</g>'


def render_filelight(era: str) -> str:
    if era == "tiger":
        defs = (
            '<linearGradient id="flbg" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#ffffff"/>'
            '<stop offset="100%" stop-color="#cfd8e6"/></linearGradient>'
            '<linearGradient id="flgl" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#fff" stop-opacity="0.78"/>'
            '<stop offset="100%" stop-color="#fff" stop-opacity="0"/></linearGradient>'
            + shadow_filter("sh", dy=6, std=6.5, opacity=0.35)
        )
        body = (
            '<g filter="url(#sh)">'
            '<circle cx="128" cy="128" r="102" fill="url(#flbg)" stroke="#94a3b8" stroke-width="2.5"/>'
            '</g>'
            + _filelight_sunburst_svg(scale=0.98, stroke_c="#ffffff", stroke_w=2.6)
            + '<ellipse cx="128" cy="76" rx="74" ry="34" fill="url(#flgl)"/>'
        )
        return svg_wrap(body, defs)

    if era == "snow-leopard":
        defs = (
            '<linearGradient id="flring" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#f3f4f6"/>'
            '<stop offset="50%" stop-color="#9ca3af"/>'
            '<stop offset="100%" stop-color="#4b5563"/></linearGradient>'
            '<linearGradient id="flbg" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#ffffff"/>'
            '<stop offset="100%" stop-color="#dce2ea"/></linearGradient>'
            '<linearGradient id="flgl" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#fff" stop-opacity="0.60"/>'
            '<stop offset="100%" stop-color="#fff" stop-opacity="0"/></linearGradient>'
            + shadow_filter("sh", dy=6, std=6.5, opacity=0.36)
        )
        body = (
            '<g filter="url(#sh)">'
            '<circle cx="128" cy="128" r="104" fill="url(#flring)" stroke="#374151" stroke-width="2"/>'
            '<circle cx="128" cy="128" r="91" fill="url(#flbg)" stroke="#64748b" stroke-width="1.5"/>'
            '</g>'
            + _filelight_sunburst_svg(scale=0.91, stroke_c="#ffffff", stroke_w=2.4)
            + '<ellipse cx="128" cy="82" rx="66" ry="30" fill="url(#flgl)"/>'
        )
        return svg_wrap(body, defs)

    if era == "mountain-lion":
        defs = (
            '<linearGradient id="flbg" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#f8fafc"/>'
            '<stop offset="100%" stop-color="#cbd5e1"/></linearGradient>'
            '<linearGradient id="flgl" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#fff" stop-opacity="0.52"/>'
            '<stop offset="100%" stop-color="#fff" stop-opacity="0"/></linearGradient>'
            + shadow_filter("sh", dy=6, std=6.5, opacity=0.36)
        )
        body = (
            '<g filter="url(#sh)">'
            '<circle cx="128" cy="128" r="102" fill="url(#flbg)" stroke="#94a3b8" stroke-width="2.5"/>'
            '</g>'
            + _filelight_sunburst_svg(scale=0.96, stroke_c="#f1f5f9", stroke_w=2.5)
            + '<ellipse cx="128" cy="78" rx="70" ry="30" fill="url(#flgl)"/>'
        )
        return svg_wrap(body, defs)

    if era == "mojave":
        defs = (
            '<linearGradient id="flbg" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#ffffff"/>'
            '<stop offset="100%" stop-color="#e2e8f0"/></linearGradient>'
            + shadow_filter("sh", dy=5, std=5.5, opacity=0.28)
        )
        body = (
            '<g filter="url(#sh)"><circle cx="128" cy="128" r="102" fill="url(#flbg)"/></g>'
            + _filelight_sunburst_svg(scale=0.96, stroke_c="#ffffff", stroke_w=2.8)
        )
        return svg_wrap(body, defs)

    if era == "big-sur":
        defs, bg = bigsur_base_defs("#f8fafc", "#dce3ee")
        body = bg + _filelight_sunburst_svg(scale=0.90, stroke_c="#f1f5f9", stroke_w=2.8)
        return svg_wrap(body, defs)

    # golden-gate (Liquid Glass)
    defs, bg = goldengate_base_defs("#e0f2fe", "#93c5fd", "#3b82f6", clear_glass=True)
    body = (
        bg
        + '<circle cx="128" cy="128" r="84" fill="#ffffff" fill-opacity="0.32" stroke="#ffffff" stroke-opacity="0.55" stroke-width="2"/>'
        + f'<g filter="url(#gsh)">{_filelight_sunburst_svg(scale=0.88, stroke_c="#ffffff", stroke_w=2.8, opacity=0.94)}</g>'
    )
    return svg_wrap(body, defs)


def _kdeconnect_glyph_svg(phone_fill: str, screen_fill: str, wave_stroke: str, scale: float = 1.0, cy: float = 128.0) -> str:
    """Connected smartphone + wireless sync arcs centered around (128, cy)."""
    tf = f' transform="translate(128,{cy:.1f}) scale({scale:.3f}) translate(-128,-128)"' if scale != 1.0 or cy != 128.0 else ""
    return (
        f'<g{tf}>'
        # Smartphone body (slightly left of center so wireless arcs balance the composition)
        f'<rect x="74" y="64" width="78" height="128" rx="15" fill="{phone_fill}"/>'
        f'<rect x="83" y="80" width="60" height="90" rx="6" fill="{screen_fill}"/>'
        f'<circle cx="113" cy="181" r="4.5" fill="{screen_fill}"/>'
        f'<rect x="103" y="71" width="20" height="3.2" rx="1.6" fill="{screen_fill}"/>'
        # Wireless sync / continuity arcs on the right
        f'<path d="M 164,114 A 24,24 0 0 1 164,142" fill="none" stroke="{wave_stroke}" stroke-width="8" stroke-linecap="round"/>'
        f'<path d="M 178,99 A 44,44 0 0 1 178,157" fill="none" stroke="{wave_stroke}" stroke-width="8" stroke-linecap="round" stroke-opacity="0.88"/>'
        f'<path d="M 192,85 A 64,64 0 0 1 192,171" fill="none" stroke="{wave_stroke}" stroke-width="7.5" stroke-linecap="round" stroke-opacity="0.70"/>'
        # Little signal dot inside the screen
        f'<circle cx="113" cy="125" r="10" fill="{phone_fill}" fill-opacity="0.90"/>'
        f'<circle cx="113" cy="125" r="4.5" fill="{screen_fill}"/>'
        f'</g>'
    )


def render_kdeconnect(era: str) -> str:
    if era == "tiger":
        defs = (
            '<linearGradient id="kcbg" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#6ef0e2"/>'
            '<stop offset="48%" stop-color="#14a4c4"/>'
            '<stop offset="100%" stop-color="#0a5896"/></linearGradient>'
            '<linearGradient id="kcgl" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#fff" stop-opacity="0.74"/>'
            '<stop offset="100%" stop-color="#fff" stop-opacity="0"/></linearGradient>'
            + shadow_filter("sh", dy=6, std=6.5, opacity=0.36)
            + shadow_filter("gsh", dy=2.5, std=2.5, opacity=0.32)
        )
        body = (
            '<g filter="url(#sh)">'
            '<circle cx="128" cy="128" r="102" fill="url(#kcbg)" stroke="#084478" stroke-width="2.5"/>'
            '</g>'
            '<ellipse cx="128" cy="76" rx="76" ry="38" fill="url(#kcgl)"/>'
            f'<g filter="url(#gsh)">{_kdeconnect_glyph_svg("#ffffff", "#0d74a8", "#ffffff", scale=1.00, cy=128)}</g>'
        )
        return svg_wrap(body, defs)

    if era == "snow-leopard":
        defs = (
            '<linearGradient id="kcring" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#f3f4f6"/>'
            '<stop offset="50%" stop-color="#9ca3af"/>'
            '<stop offset="100%" stop-color="#4b5563"/></linearGradient>'
            '<linearGradient id="kcbg" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#4de0cf"/>'
            '<stop offset="52%" stop-color="#1282b8"/>'
            '<stop offset="100%" stop-color="#0b3c70"/></linearGradient>'
            '<linearGradient id="kcgl" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#fff" stop-opacity="0.58"/>'
            '<stop offset="100%" stop-color="#fff" stop-opacity="0"/></linearGradient>'
            + shadow_filter("sh", dy=6, std=6.5, opacity=0.38)
            + shadow_filter("gsh", dy=2.5, std=2.5, opacity=0.34)
        )
        body = (
            '<g filter="url(#sh)">'
            '<circle cx="128" cy="128" r="104" fill="url(#kcring)" stroke="#374151" stroke-width="2"/>'
            '<circle cx="128" cy="128" r="91" fill="url(#kcbg)" stroke="#08305a" stroke-width="2"/>'
            '</g>'
            '<ellipse cx="128" cy="82" rx="68" ry="34" fill="url(#kcgl)"/>'
            f'<g filter="url(#gsh)">{_kdeconnect_glyph_svg("#ffffff", "#0f5e8c", "#ffffff", scale=0.92, cy=128)}</g>'
        )
        return svg_wrap(body, defs)

    if era == "mountain-lion":
        defs = (
            '<linearGradient id="kcbg" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#43d6c6"/>'
            '<stop offset="54%" stop-color="#118ab2"/>'
            '<stop offset="100%" stop-color="#0b4e7a"/></linearGradient>'
            '<linearGradient id="kcgl" x1="0" y1="0" x2="0" y2="1">'
            '<stop offset="0%" stop-color="#fff" stop-opacity="0.34"/>'
            '<stop offset="100%" stop-color="#fff" stop-opacity="0"/></linearGradient>'
            + shadow_filter("sh", dy=6, std=6.5, opacity=0.38)
            + shadow_filter("gsh", dy=3, std=3, opacity=0.34)
        )
        body = (
            '<g filter="url(#sh)">'
            '<rect x="28" y="28" width="200" height="200" rx="44" fill="url(#kcbg)" stroke="#093d61" stroke-width="2.5"/>'
            '</g>'
            '<rect x="30" y="30" width="196" height="90" rx="42" fill="url(#kcgl)"/>'
            f'<g filter="url(#gsh)">{_kdeconnect_glyph_svg("#ffffff", "#0d6990", "#ffffff", scale=0.98, cy=128)}</g>'
        )
        return svg_wrap(body, defs)

    if era == "mojave":
        defs = (
            '<linearGradient id="kcbg" x1="0" y1="0" x2="1" y2="1">'
            '<stop offset="0%" stop-color="#38d2b0"/>'
            '<stop offset="100%" stop-color="#0d84d6"/></linearGradient>'
            + shadow_filter("sh", dy=5, std=5.5, opacity=0.32)
            + shadow_filter("gsh", dy=2, std=2, opacity=0.22)
        )
        body = (
            '<g filter="url(#sh)"><circle cx="128" cy="128" r="102" fill="url(#kcbg)"/></g>'
            f'<g filter="url(#gsh)">{_kdeconnect_glyph_svg("#ffffff", "#0f8ab8", "#ffffff", scale=0.98, cy=128)}</g>'
        )
        return svg_wrap(body, defs)

    if era == "big-sur":
        defs, bg = bigsur_base_defs("#34d399", "#0284c7")
        defs += shadow_filter("gsh", dy=2.5, std=3, opacity=0.26)
        body = (
            bg
            + f'<g filter="url(#gsh)">{_kdeconnect_glyph_svg("#ffffff", "#0f766e", "#ffffff", scale=0.96, cy=128)}</g>'
        )
        return svg_wrap(body, defs)

    # golden-gate (Liquid Glass)
    defs, bg = goldengate_base_defs("#5eead4", "#0ea5e9", "#1d4ed8")
    body = (
        bg
        + f'<g filter="url(#gsh)">{_kdeconnect_glyph_svg("url(#ggfrost)", "#0f172a", "#ffffff", scale=0.96, cy=128)}</g>'
    )
    return svg_wrap(body, defs)


def render_svg(app: str, era: str) -> str:
    if app in ADOBE_SPECS:
        return render_adobe(app, era)
    if app in OFFICE_SPECS:
        return render_office(app, era)
    if app == "solvecraft":
        return render_solvecraft(era)
    if app == "steam":
        return render_steam(era)
    if app == "copilot":
        return render_copilot(era)
    if app == "stability-matrix":
        return render_stability(era)
    if app == "vscode":
        return render_vscode(era)
    if app == "antigravity":
        return render_antigravity(era)
    if app == "mavernix-news":
        return render_news(era)
    if app == "google-chrome":
        return render_chrome(era)
    if app == "launchpad-retro":
        return render_launchpad_retro(era)
    if app == "nordvpn":
        return render_nordvpn(era)
    if app == "filelight":
        return render_filelight(era)
    if app == "kdeconnect":
        return render_kdeconnect(era)
    raise ValueError(f"unknown app: {app}")


def registered_app_dirs(theme_dir: Path) -> list[tuple[int, Path]]:
    """Return [(size_px, absolute_dir_path), ...] registered in index.theme."""
    idx = theme_dir / "index.theme"
    if not idx.is_file():
        return []
    text = idx.read_text(encoding="utf-8", errors="replace")
    m = re.search(r"^Directories=(.*)$", text, flags=re.MULTILINE)
    if not m:
        return []
    out: list[tuple[int, Path]] = []
    theme_resolved = theme_dir.resolve()
    for entry in m.group(1).split(","):
        entry = entry.strip()
        if (not entry or entry.startswith("/") or ".." in entry.split("/")
                or "apps" not in entry.split("/") or "@" in entry):
            continue
        sm = re.search(r"(\d+)x\d+", entry)
        if not sm:
            continue
        size = int(sm.group(1))
        if not (16 <= size <= 1024):
            continue
        candidate = (theme_dir / entry).resolve()
        if not candidate.is_relative_to(theme_resolved):
            continue
        out.append((size, theme_dir / entry))
    return sorted(out, key=lambda t: t[0])


def _render_master_task(args: tuple[str, str, str]) -> tuple[str, str, str]:
    app, era, master_path_str = args
    svg_text = render_svg(app, era)
    master_path = Path(master_path_str)
    svg_path = master_path.with_suffix(".svg")
    svg_path.write_text(svg_text, encoding="utf-8")
    res = subprocess.run(
        ["rsvg-convert", "-w", "512", "-h", "512", str(svg_path), "-o", str(master_path)],
        capture_output=True, text=True,
    )
    if res.returncode != 0:
        raise RuntimeError(f"rsvg-convert failed for {app}/{era}: {res.stderr.strip()}")
    return app, era, master_path_str


def install_into_theme(theme_dir: Path, era: str, masters: dict[tuple[str, str], Path]) -> int:
    app_dirs = registered_app_dirs(theme_dir)
    if not app_dirs:
        print(f"  WARN: no registered apps dirs in {theme_dir}")
        return 0
    written = 0
    for size, target_dir in app_dirs:
        target_dir.mkdir(parents=True, exist_ok=True)
        for app_key, primary_stem, symlinks in APPS:
            master = masters[(app_key, era)]
            out_png = target_dir / f"{primary_stem}.png"
            if out_png.is_symlink():
                out_png.unlink()
            if size == 512:
                shutil.copy2(master, out_png)
            else:
                with Image.open(master) as im:
                    im.convert("RGBA").resize((size, size), Image.Resampling.LANCZOS).save(out_png, optimize=True)
            written += 1
            for sym in symlinks:
                link_path = target_dir / f"{sym}.png"
                if link_path.is_symlink() or link_path.is_file():
                    link_path.unlink()
                os.symlink(out_png.name, link_path)
        for app_key, primary_stem, symlinks, allowed_eras in ERA_SCOPED_APPS:
            if era not in allowed_eras:
                continue
            master = masters[(app_key, era)]
            out_png = target_dir / f"{primary_stem}.png"
            if out_png.is_symlink():
                out_png.unlink()
            if size == 512:
                shutil.copy2(master, out_png)
            else:
                with Image.open(master) as im:
                    im.convert("RGBA").resize((size, size), Image.Resampling.LANCZOS).save(out_png, optimize=True)
            written += 1
            for sym in symlinks:
                link_path = target_dir / f"{sym}.png"
                if link_path.is_symlink() or link_path.is_file():
                    link_path.unlink()
                os.symlink(out_png.name, link_path)
    return written


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument(
        "--data-home",
        type=Path,
        default=Path(os.environ.get("XDG_DATA_HOME") or Path.home() / ".local" / "share"),
    )
    parser.add_argument("--dry-run", action="store_true")
    args = parser.parse_args()

    if shutil.which("rsvg-convert") is None:
        raise SystemExit("rsvg-convert is required")

    data_home = args.data_home
    targets: list[tuple[Path, str]] = [
        (data_home / "icons" / "MacOS-Tiger", "tiger"),
        (data_home / "icons" / "MacOS-SnowLeopard", "snow-leopard"),
        (data_home / "icons" / "MacOS-MountainLion", "mountain-lion"),
        (data_home / "mavernix" / "themes" / "mojave" / "share" / "icons" / "Mojave", "mojave"),
        (data_home / "mavernix" / "themes" / "mojave-dark" / "share" / "icons" / "MojaveDark", "mojave"),
        (data_home / "mavernix" / "themes" / "catalina" / "share" / "icons" / "Catalina", "mojave"),
        (data_home / "mavernix" / "themes" / "catalina-dark" / "share" / "icons" / "CatalinaDark", "mojave"),
        (data_home / "icons" / "MacOS-BigSur", "big-sur"),
        (data_home / "icons" / "GoldenGate", "golden-gate"),
    ]

    with tempfile.TemporaryDirectory(prefix="mavernix-3p-icons-") as td:
        td_path = Path(td)
        tasks = []
        for era in ERAS:
            for app_key, _stem, _syms in APPS:
                tasks.append((app_key, era, str(td_path / f"{era}_{app_key}.png")))
            for app_key, _stem, _syms, allowed_eras in ERA_SCOPED_APPS:
                if era in allowed_eras:
                    tasks.append((app_key, era, str(td_path / f"{era}_{app_key}.png")))
        print(f"Rendering {len(tasks)} master 512x512 icons across {len(ERAS)} eras...")
        masters: dict[tuple[str, str], Path] = {}
        workers = min(len(tasks), max(2, min(12, os.cpu_count() or 4)))
        with concurrent.futures.ProcessPoolExecutor(max_workers=workers) as pool:
            for app_key, era, mpath in pool.map(_render_master_task, tasks):
                masters[(app_key, era)] = Path(mpath)

        if args.dry_run:
            print("Dry run complete.")
            return

        for theme_dir, era in targets:
            if not theme_dir.is_dir():
                print(f"  Skipping missing theme: {theme_dir}")
                continue
            count = install_into_theme(theme_dir, era, masters)
            print(f"  {theme_dir.name:20s} ({era:13s}): wrote {count} PNGs (+ symlinks)")


if __name__ == "__main__":
    main()
