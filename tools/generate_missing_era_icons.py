#!/usr/bin/env python3
"""Generate missing period-appropriate icons for Mavernix's macOS icon themes.

Clean-room procedural SVGs rendered via rsvg-convert and downsampled with Pillow
LANCZOS directly into the user's local icon themes (never into the git repo):

  Tier 2 — Retro Dock apps (Tiger, Snow Leopard, Mountain Lion) + Big Sur Settings:
    - Reminders (gnome-todo, mavernix-reminders, com.apple.reminders, org.gnome.Todo)
    - Maps      (org.gnome.Maps, mavernix-maps, com.apple.Maps, marble)
    - App Store (mavernix-app-store, system-software-install, com.apple.AppStore, ...) [Tiger, SL]
    - Big Sur   (system-software-update, preferences-system-network)

  Tier 3 — GoldenGate (macOS 27 Liquid Glass):
    - 20 missing Settings pane icons (plus devices copies for hardware panes)
    - 5 missing apps (ark, vlc/mpv/QuickTime, help-browser, Automator, DVD Player)
    - 36 places (Liquid Glass folders, Trash, Network, Recent, Calendar, 12 blue symbolics)
    - 18 devices (drives, optical, computer, display, phone, peripherals, 4 blue symbolics)
    - 6 status (warning, error, info, question, avatar-default, user-identity)

  Tier 4 — Missing mimetypes (56-stem Mojave catalog):
    - MacOS-BigSur: fills only missing mimetype stems (never overwrites real extracted PNGs)
    - GoldenGate:   renders all 56 Liquid Glass document/media/archive icons
"""

from __future__ import annotations

import argparse
import concurrent.futures
import os
import re
import shutil
import subprocess
import tempfile
from pathlib import Path
from typing import Callable

from PIL import Image

FONT = "Adwaita Sans"
RENDER_SIZE = 512

SVG_DEFS_COMMON = """
  <filter id="ds" x="-15%" y="-15%" width="130%" height="135%">
    <feDropShadow dx="0" dy="8" stdDeviation="10" flood-color="#000000" flood-opacity="0.28"/>
  </filter>
  <filter id="ds-sm" x="-20%" y="-20%" width="140%" height="145%">
    <feDropShadow dx="0" dy="4" stdDeviation="5" flood-color="#000000" flood-opacity="0.22"/>
  </filter>
  <filter id="ds-icon" x="-15%" y="-15%" width="130%" height="135%">
    <feDropShadow dx="0" dy="10" stdDeviation="12" flood-color="#000000" flood-opacity="0.30"/>
  </filter>
  <linearGradient id="glass-rim" x1="0" y1="0" x2="1" y2="1">
    <stop offset="0%" stop-color="#ffffff" stop-opacity="0.90"/>
    <stop offset="30%" stop-color="#ffffff" stop-opacity="0.28"/>
    <stop offset="68%" stop-color="#ffffff" stop-opacity="0.06"/>
    <stop offset="100%" stop-color="#ffffff" stop-opacity="0.52"/>
  </linearGradient>
  <linearGradient id="glass-sheen" x1="0" y1="0" x2="0" y2="1">
    <stop offset="0%" stop-color="#ffffff" stop-opacity="0.52"/>
    <stop offset="46%" stop-color="#ffffff" stop-opacity="0.08"/>
    <stop offset="100%" stop-color="#ffffff" stop-opacity="0.0"/>
  </linearGradient>
  <linearGradient id="glass-bottom" x1="0" y1="0" x2="0" y2="1">
    <stop offset="0%" stop-color="#ffffff" stop-opacity="0.0"/>
    <stop offset="100%" stop-color="#ffffff" stop-opacity="0.26"/>
  </linearGradient>
  <linearGradient id="metal-silver" x1="0" y1="0" x2="0" y2="1">
    <stop offset="0%" stop-color="#f2f4f8"/>
    <stop offset="45%" stop-color="#d2d7df"/>
    <stop offset="100%" stop-color="#9ca3af"/>
  </linearGradient>
"""


def svg_wrap(body: str, extra_defs: str = "") -> str:
    return (
        f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 512 512" width="512" height="512">\n'
        f'  <defs>{SVG_DEFS_COMMON}{extra_defs}</defs>\n'
        f'{body}\n</svg>\n'
    )


def squircle_shell(
    grad_id: str,
    c_top: str,
    c_mid: str,
    c_bot: str,
    inner_body: str,
    *,
    glass: bool = True,
    dark_rim: bool = False,
) -> str:
    """macOS squircle icon base (440x440 centered at 256,256, rx=104)."""
    extra = f"""
  <linearGradient id="{grad_id}" x1="0" y1="0" x2="0" y2="1">
    <stop offset="0%" stop-color="{c_top}"/>
    <stop offset="52%" stop-color="{c_mid}"/>
    <stop offset="100%" stop-color="{c_bot}"/>
  </linearGradient>
  <radialGradient id="{grad_id}-glow" cx="30%" cy="18%" r="72%">
    <stop offset="0%" stop-color="#ffffff" stop-opacity="{0.42 if glass else 0.22}"/>
    <stop offset="58%" stop-color="#ffffff" stop-opacity="0.0"/>
  </radialGradient>
  <clipPath id="{grad_id}-clip">
    <rect x="44" y="44" width="424" height="424" rx="98"/>
  </clipPath>
"""
    sheen = (
        f'<rect x="44" y="44" width="424" height="205" rx="98" fill="url(#glass-sheen)"/>'
        f'<rect x="44" y="290" width="424" height="178" rx="98" fill="url(#glass-bottom)"/>'
        if glass
        else f'<rect x="44" y="44" width="424" height="185" rx="98" fill="url(#glass-sheen)" opacity="0.45"/>'
    )
    rim_stroke = "#9aa3b2" if dark_rim else "url(#glass-rim)"
    rim_op = "0.55" if dark_rim else "0.95"
    body = f"""
  <g filter="url(#ds-icon)">
    <rect x="44" y="44" width="424" height="424" rx="98" fill="url(#{grad_id})"/>
  </g>
  <g clip-path="url(#{grad_id}-clip)">
    <rect x="44" y="44" width="424" height="424" fill="url(#{grad_id}-glow)"/>
    {sheen}
    {inner_body}
  </g>
  <rect x="46" y="46" width="420" height="420" rx="96" fill="none" stroke="{rim_stroke}" stroke-width="{5 if glass else 3}" opacity="{rim_op}"/>
"""
    return svg_wrap(body, extra)


# =============================================================================
# TIER 2 — RETRO DOCK APPS (Tiger, Snow Leopard, Mountain Lion)
# =============================================================================

def svg_reminders_tiger() -> str:
    defs = """
  <linearGradient id="aq-hdr" x1="0" y1="0" x2="0" y2="1">
    <stop offset="0%" stop-color="#8cd3ff"/>
    <stop offset="48%" stop-color="#2b8ff7"/>
    <stop offset="52%" stop-color="#0a6de0"/>
    <stop offset="100%" stop-color="#2ba3ff"/>
  </linearGradient>
  <linearGradient id="pad-paper" x1="0" y1="0" x2="0" y2="1">
    <stop offset="0%" stop-color="#fffef9"/>
    <stop offset="100%" stop-color="#efe8d2"/>
  </linearGradient>
"""
    rows = ""
    for i, (col, checked) in enumerate([("#1e8cff", True), ("#34c759", True), ("#ff9500", False), ("#e5484d", False)]):
        ry = 200 + i * 62
        rows += f'<line x1="94" y1="{ry+24}" x2="420" y2="{ry+24}" stroke="#d6ceb4" stroke-width="2.5"/>'
        rows += f'<circle cx="136" cy="{ry}" r="18" fill="#ffffff" stroke="{col}" stroke-width="5"/>'
        if checked:
            rows += f'<circle cx="136" cy="{ry}" r="16" fill="{col}"/>'
            rows += f'<path d="M126 {ry} l7 7 l12 -14" fill="none" stroke="#ffffff" stroke-width="5" stroke-linecap="round" stroke-linejoin="round"/>'
        w = 215 if i % 2 == 0 else 172
        rows += f'<rect x="174" y="{ry-7}" width="{w}" height="14" rx="7" fill="#5e5a50" opacity="{0.65 if not checked else 0.35}"/>'
    body = f"""
  <g filter="url(#ds-icon)">
    <rect x="68" y="54" width="376" height="404" rx="34" fill="url(#pad-paper)" stroke="#bfb69c" stroke-width="3"/>
    <rect x="68" y="54" width="376" height="96" rx="34" fill="url(#aq-hdr)"/>
    <rect x="68" y="114" width="376" height="36" fill="url(#aq-hdr)"/>
    <rect x="80" y="62" width="352" height="38" rx="19" fill="#ffffff" opacity="0.38"/>
    <line x1="68" y1="150" x2="444" y2="150" stroke="#0854b5" stroke-width="3"/>
    <text x="256" y="116" text-anchor="middle" font-family="{FONT}" font-size="38" font-weight="700" fill="#ffffff">Reminders</text>
    {rows}
  </g>
"""
    return svg_wrap(body, defs)


def svg_reminders_sl() -> str:
    defs = """
  <linearGradient id="sl-paper" x1="0" y1="0" x2="0" y2="1">
    <stop offset="0%" stop-color="#fffdf4"/>
    <stop offset="100%" stop-color="#ede3c6"/>
  </linearGradient>
  <linearGradient id="ring-metal" x1="0" y1="0" x2="1" y2="0">
    <stop offset="0%" stop-color="#6b7280"/>
    <stop offset="35%" stop-color="#f3f4f6"/>
    <stop offset="65%" stop-color="#d1d5db"/>
    <stop offset="100%" stop-color="#4b5563"/>
  </linearGradient>
"""
    rings = ""
    for rx in range(106, 420, 48):
        rings += f'<ellipse cx="{rx}" cy="108" rx="10" ry="11" fill="#544b3c" opacity="0.65"/>'
        rings += f'<path d="M{rx-6} 106 C{rx-6} 56, {rx+8} 56, {rx+8} 106" fill="none" stroke="url(#ring-metal)" stroke-width="10" stroke-linecap="round"/>'
    rows = ""
    for i, (col, done) in enumerate([("#1b82f2", True), ("#30b857", True), ("#f5821f", False), ("#c2410c", False)]):
        ry = 188 + i * 64
        rows += f'<line x1="92" y1="{ry+26}" x2="420" y2="{ry+26}" stroke="#d5c8a7" stroke-width="2.5"/>'
        rows += f'<circle cx="134" cy="{ry}" r="18" fill="{"#fff" if not done else col}" stroke="{col}" stroke-width="4.5"/>'
        if done:
            rows += f'<path d="M124 {ry} l7 7 l12 -14" fill="none" stroke="#fff" stroke-width="5" stroke-linecap="round" stroke-linejoin="round"/>'
        w = 212 if i != 2 else 160
        rows += f'<rect x="172" y="{ry-7}" width="{w}" height="14" rx="7" fill="#5a4f3d" opacity="{0.66 if not done else 0.34}"/>'
    body = f"""
  <g filter="url(#ds-icon)">
    <rect x="70" y="76" width="372" height="384" rx="22" fill="url(#sl-paper)" stroke="#bfb18e" stroke-width="3"/>
    <rect x="70" y="422" width="372" height="38" rx="18" fill="#dfd3b1" opacity="0.7"/>
    <line x1="108" y1="126" x2="108" y2="452" stroke="#e2a3a3" stroke-width="2.5" opacity="0.55"/>
    {rows}
    {rings}
  </g>
"""
    return svg_wrap(body, defs)


def svg_reminders_ml() -> str:
    defs = """
  <linearGradient id="ml-leather" x1="0" y1="0" x2="0" y2="1">
    <stop offset="0%" stop-color="#8b5a34"/>
    <stop offset="50%" stop-color="#693f21"/>
    <stop offset="100%" stop-color="#482913"/>
  </linearGradient>
  <linearGradient id="ml-paper" x1="0" y1="0" x2="0" y2="1">
    <stop offset="0%" stop-color="#fffef8"/>
    <stop offset="100%" stop-color="#ece2c8"/>
  </linearGradient>
"""
    rows = ""
    for i, (col, done) in enumerate([("#f58a1f", True), ("#34a853", False), ("#1a73e8", True), ("#8e44ad", False)]):
        ry = 204 + i * 61
        rows += f'<line x1="94" y1="{ry+24}" x2="418" y2="{ry+24}" stroke="#d5cab0" stroke-width="2.5"/>'
        rows += f'<circle cx="136" cy="{ry}" r="18" fill="{col if done else "#fdfbf4"}" stroke="{col}" stroke-width="4.5"/>'
        if done:
            rows += f'<path d="M126 {ry} l7 7 l12 -13" fill="none" stroke="#fff" stroke-width="5" stroke-linecap="round" stroke-linejoin="round"/>'
        w = [210, 178, 224, 152][i]
        rows += f'<rect x="174" y="{ry-7}" width="{w}" height="13" rx="6.5" fill="#4b4235" opacity="{0.65 if not done else 0.35}"/>'
    body = f"""
  <g filter="url(#ds-icon)">
    <rect x="68" y="64" width="376" height="394" rx="28" fill="url(#ml-paper)" stroke="#baae8f" stroke-width="3"/>
    <rect x="68" y="64" width="376" height="84" rx="28" fill="url(#ml-leather)"/>
    <rect x="68" y="114" width="376" height="34" fill="url(#ml-leather)"/>
    <line x1="86" y1="136" x2="426" y2="136" stroke="#d5ad7b" stroke-width="2.5" stroke-dasharray="10 8" opacity="0.8"/>
    <rect x="68" y="148" width="376" height="8" fill="#000000" opacity="0.16"/>
    {rows}
  </g>
"""
    return svg_wrap(body, defs)


def svg_maps_era(era: str) -> str:
    if era == "tiger":
        park, road_main, water, border_c, rx = "#7ed957", "#ffcf40", "#3da5ff", "#0e67b8", 44
    elif era == "snow-leopard":
        park, road_main, water, border_c, rx = "#8fd06c", "#f5be3d", "#529de8", "#9c8e73", 28
    else:  # mountain-lion
        park, road_main, water, border_c, rx = "#98d46c", "#f6c13f", "#4aa0f0", "#c2b8a3", 86

    defs = f"""
  <clipPath id="map-clip"><rect x="60" y="60" width="392" height="392" rx="{rx}"/></clipPath>
  <linearGradient id="pin-red" x1="0" y1="0" x2="1" y2="1">
    <stop offset="0%" stop-color="#ff6b6b"/>
    <stop offset="55%" stop-color="#e02424"/>
    <stop offset="100%" stop-color="#991b1b"/>
  </linearGradient>
"""
    folds = ""
    if era == "snow-leopard":
        folds = (
            '<rect x="190" y="60" width="132" height="392" fill="#000" opacity="0.06"/>'
            '<line x1="190" y1="60" x2="190" y2="452" stroke="#000" stroke-width="2" opacity="0.18"/>'
            '<line x1="322" y1="60" x2="322" y2="452" stroke="#fff" stroke-width="2" opacity="0.45"/>'
        )
    gloss = (
        '<rect x="60" y="60" width="392" height="170" fill="url(#glass-sheen)" opacity="0.65"/>'
        if era == "tiger"
        else ""
    )
    body = f"""
  <g filter="url(#ds-icon)">
    <rect x="60" y="60" width="392" height="392" rx="{rx}" fill="#f5f1e6" stroke="{border_c}" stroke-width="4"/>
    <g clip-path="url(#map-clip)">
      <path d="M60 220 L250 180 L280 452 L60 452 Z" fill="{park}"/>
      <path d="M310 60 L452 60 L452 240 L330 220 Z" fill="{water}" opacity="0.9"/>
      <path d="M60 170 L452 108" fill="none" stroke="#ffffff" stroke-width="28"/>
      <path d="M168 60 L216 452" fill="none" stroke="#ffffff" stroke-width="24"/>
      <path d="M60 326 L452 268" fill="none" stroke="#ffffff" stroke-width="20"/>
      <path d="M60 170 L452 108" fill="none" stroke="{road_main}" stroke-width="14"/>
      <path d="M168 60 L216 452" fill="none" stroke="{water}" stroke-width="10" opacity="0.85"/>
      <path d="M60 326 L452 268" fill="none" stroke="#f095a8" stroke-width="10"/>
      <path d="M100 110 C180 120, 170 250, 290 250 C360 250, 390 190, 420 150" fill="none" stroke="#007aff" stroke-width="13" stroke-linecap="round"/>
      <!-- Route shield badge -->
      <rect x="116" y="294" width="66" height="52" rx="10" fill="#1d6de0" stroke="#ffffff" stroke-width="4"/>
      <rect x="116" y="294" width="66" height="14" rx="5" fill="#dc2626"/>
      <text x="149" y="334" text-anchor="middle" font-family="{FONT}" font-size="24" font-weight="800" fill="#fff">280</text>
      {folds}
      {gloss}
    </g>
    <!-- Red pin -->
    <g filter="url(#ds-sm)">
      <path d="M312 292 C312 292 254 222 254 176 A58 58 0 1 1 370 176 C370 222 312 292 312 292 Z" fill="url(#pin-red)" stroke="#ffffff" stroke-width="6"/>
      <circle cx="312" cy="176" r="22" fill="#ffffff"/>
      <circle cx="312" cy="176" r="10" fill="#e02424"/>
    </g>
  </g>
"""
    return svg_wrap(body, defs)


def svg_app_store_retro(era: str) -> str:
    defs = """
  <linearGradient id="as-blue" x1="0" y1="0" x2="0" y2="1">
    <stop offset="0%" stop-color="#60c8ff"/>
    <stop offset="48%" stop-color="#1982ef"/>
    <stop offset="100%" stop-color="#0b46b5"/>
  </linearGradient>
"""
    ring = (
        '<circle cx="256" cy="256" r="210" fill="url(#metal-silver)" stroke="#6b7280" stroke-width="4"/>'
        if era == "snow-leopard"
        else ""
    )
    inner_r = 186 if era == "snow-leopard" else 206
    body = f"""
  <g filter="url(#ds-icon)">
    {ring}
    <circle cx="256" cy="256" r="{inner_r}" fill="url(#as-blue)" stroke="#083b96" stroke-width="4"/>
    <ellipse cx="256" cy="156" rx="{inner_r-26}" ry="78" fill="url(#glass-sheen)" opacity="0.85"/>
    <!-- White A made of crossed pencil/brush/ruler bars -->
    <g stroke="#ffffff" stroke-width="34" stroke-linecap="round">
      <line x1="256" y1="146" x2="174" y2="338"/>
      <line x1="256" y1="146" x2="338" y2="338"/>
      <line x1="158" y1="286" x2="354" y2="286"/>
    </g>
    <path d="M164 360 L190 326 L156 326 Z" fill="#dbeafe" opacity="0.9"/>
  </g>
"""
    return svg_wrap(body, defs)


# =============================================================================
# SHARED VECTOR SYMBOLS (reused for Big Sur, GoldenGate Settings, Places, Devices)
# =============================================================================

def gear_path(cx: float, cy: float, r_outer: float, r_inner: float, teeth: int = 8) -> str:
    import math
    pts = []
    for i in range(teeth * 4):
        ang = (2 * math.pi * i) / (teeth * 4) - math.pi / 2
        r = r_outer if (i % 4 in (1, 2)) else r_inner
        pts.append(f"{cx + r * math.cos(ang):.1f},{cy + r * math.sin(ang):.1f}")
    return "M" + " L".join(pts) + " Z"


def svg_bigsur_software_update() -> str:
    gp = gear_path(256, 256, 134, 102, 10)
    inner = f"""
    <g filter="url(#ds-sm)">
      <path d="{gp}" fill="#6e7682"/>
      <circle cx="256" cy="256" r="88" fill="url(#metal-silver)" stroke="#525863" stroke-width="6"/>
      <circle cx="256" cy="256" r="46" fill="#4b5563"/>
      <circle cx="256" cy="256" r="24" fill="#d1d5db"/>
    </g>
    <g filter="url(#ds-sm)">
      <circle cx="384" cy="128" r="50" fill="#ff3b30" stroke="#ffffff" stroke-width="6"/>
      <text x="384" y="145" text-anchor="middle" font-family="{FONT}" font-size="52" font-weight="800" fill="#fff">1</text>
    </g>
"""
    return squircle_shell("bs-upd", "#f2f4f7", "#d3d8e0", "#a6aeb9", inner, glass=False, dark_rim=True)


def svg_bigsur_network() -> str:
    inner = """
    <g filter="url(#ds-sm)" fill="none" stroke="#ffffff" stroke-width="14" stroke-linecap="round">
      <circle cx="256" cy="256" r="126" fill="#ffffff" fill-opacity="0.16"/>
      <ellipse cx="256" cy="256" rx="58" ry="126"/>
      <line x1="130" y1="256" x2="382" y2="256"/>
      <path d="M148 194 Q256 226 364 194"/>
      <path d="M148 318 Q256 286 364 318"/>
    </g>
"""
    return squircle_shell("bs-net", "#43c5ff", "#0a84ff", "#0047cc", inner, glass=False)


# =============================================================================
# TIER 3 — GOLDEN GATE (macOS 27 Liquid Glass) SETTINGS, APPS, PLACES, DEVICES, STATUS
# =============================================================================

def svg_gg_setting(name: str) -> str:
    if name == "system-software-update":
        gp = gear_path(256, 256, 128, 96, 10)
        return squircle_shell("gg-upd", "#eef2f8", "#cfd6e3", "#98a2b3", f"""
          <g filter="url(#ds-sm)">
            <path d="{gp}" fill="#ffffff" fill-opacity="0.88" stroke="#64748b" stroke-width="5"/>
            <circle cx="256" cy="256" r="46" fill="#64748b"/>
            <circle cx="256" cy="256" r="22" fill="#e2e8f0"/>
          </g>
          <circle cx="382" cy="130" r="46" fill="#ff453a" stroke="#ffffff" stroke-width="6"/>
          <path d="M382 106 L382 146 M368 122 L382 106 L396 122" fill="none" stroke="#fff" stroke-width="9" stroke-linecap="round" stroke-linejoin="round"/>
        """)
    if name == "preferences-system-notifications":
        return squircle_shell("gg-notif", "#ff7a66", "#ff3b30", "#c91c2b", """
          <g filter="url(#ds-sm)" fill="#ffffff">
            <path d="M256 128 C206 128 176 168 176 222 L176 286 L144 328 L368 328 L336 286 L336 222 C336 168 306 128 256 128 Z"/>
            <circle cx="256" cy="356" r="30"/>
          </g>
        """)
    if name == "system-users":
        return squircle_shell("gg-users", "#8da4ff", "#4f6df5", "#2738b8", """
          <g filter="url(#ds-sm)" fill="#ffffff">
            <circle cx="308" cy="202" r="44" opacity="0.78"/>
            <path d="M242 362 C242 296 374 296 374 362 Z" opacity="0.78"/>
            <circle cx="218" cy="196" r="54"/>
            <path d="M126 376 C126 288 310 288 310 376 Z"/>
          </g>
        """)
    if name == "preferences-online-accounts":
        return squircle_shell("gg-acct", "#6fd8ff", "#0a84ff", "#1c4ed8", f"""
          <text x="256" y="330" text-anchor="middle" font-family="{FONT}" font-size="252" font-weight="700" fill="#ffffff" filter="url(#ds-sm)">@</text>
        """)
    if name == "printer":
        return squircle_shell("gg-prt", "#eef2f6", "#c9d2de", "#8e99aa", """
          <g filter="url(#ds-sm)">
            <rect x="172" y="112" width="168" height="90" rx="14" fill="#ffffff"/>
            <rect x="116" y="186" width="280" height="148" rx="28" fill="#475569" stroke="#e2e8f0" stroke-width="5"/>
            <rect x="166" y="280" width="180" height="118" rx="12" fill="#ffffff"/>
            <line x1="194" y1="316" x2="318" y2="316" stroke="#94a3b8" stroke-width="10" stroke-linecap="round"/>
            <line x1="194" y1="348" x2="290" y2="348" stroke="#94a3b8" stroke-width="10" stroke-linecap="round"/>
            <circle cx="348" cy="230" r="11" fill="#34d399"/>
          </g>
        """)
    if name == "preferences-desktop-accessibility":
        return squircle_shell("gg-acc", "#5cc2ff", "#007aff", "#0044b5", """
          <g filter="url(#ds-sm)" fill="none" stroke="#ffffff" stroke-width="18" stroke-linecap="round">
            <circle cx="256" cy="256" r="134"/>
            <line x1="176" y1="220" x2="336" y2="220"/>
            <line x1="256" y1="220" x2="256" y2="286"/>
            <line x1="256" y1="286" x2="210" y2="352"/>
            <line x1="256" y1="286" x2="302" y2="352"/>
          </g>
          <circle cx="256" cy="176" r="24" fill="#ffffff"/>
        """)
    if name == "applications-other":
        return squircle_shell("gg-apps", "#a29bfe", "#5b6cf9", "#3730a3", """
          <g filter="url(#ds-sm)" fill="#ffffff">
            <rect x="136" y="136" width="104" height="104" rx="28" opacity="0.95"/>
            <rect x="272" y="136" width="104" height="104" rx="28" opacity="0.72"/>
            <rect x="136" y="272" width="104" height="104" rx="28" opacity="0.72"/>
            <rect x="272" y="272" width="104" height="104" rx="28" opacity="0.95"/>
          </g>
        """)
    if name == "preferences-desktop-theme":
        return squircle_shell("gg-theme", "#f1f5f9", "#cbd5e1", "#64748b", """
          <g filter="url(#ds-sm)">
            <circle cx="256" cy="256" r="134" fill="#111827" stroke="#ffffff" stroke-width="10"/>
            <path d="M256 122 A134 134 0 0 0 256 390 Z" fill="#ffffff"/>
            <path d="M256 122 A134 134 0 0 1 390 256 L256 256 Z" fill="#38bdf8" opacity="0.72"/>
          </g>
        """)
    if name == "preferences-desktop-wallpaper":
        return squircle_shell("gg-wall", "#4ade80", "#0ea5e9", "#4f46e5", """
          <path d="M44 330 C130 220 220 350 320 245 C390 175 430 230 468 205 L468 468 L44 468 Z" fill="#ffffff" fill-opacity="0.34"/>
          <path d="M44 378 C150 285 260 390 380 285 C420 250 450 280 468 262 L468 468 L44 468 Z" fill="#ffffff" fill-opacity="0.52"/>
          <circle cx="348" cy="162" r="46" fill="#fef08a" opacity="0.92"/>
        """)
    if name == "preferences-desktop-sound":
        return squircle_shell("gg-snd", "#ff8fa3", "#ff2d55", "#be123c", """
          <g filter="url(#ds-sm)">
            <path d="M132 214 L196 214 L274 146 L274 366 L196 298 L132 298 Z" fill="#ffffff"/>
            <path d="M312 204 Q346 256 312 308" fill="none" stroke="#ffffff" stroke-width="20" stroke-linecap="round"/>
            <path d="M352 162 Q410 256 352 350" fill="none" stroke="#ffffff" stroke-width="20" stroke-linecap="round" opacity="0.82"/>
          </g>
        """)
    if name == "input-touchpad":
        return squircle_shell("gg-tp", "#f4f6f9", "#d5dce6", "#9ca6b5", """
          <g filter="url(#ds-sm)">
            <rect x="110" y="146" width="292" height="220" rx="28" fill="#ffffff" fill-opacity="0.92" stroke="#64748b" stroke-width="8"/>
            <line x1="126" y1="304" x2="386" y2="304" stroke="#94a3b8" stroke-width="5"/>
            <circle cx="256" cy="226" r="24" fill="#0a84ff" opacity="0.28"/>
            <circle cx="256" cy="226" r="10" fill="#0a84ff"/>
          </g>
        """)
    if name == "input-mouse":
        return squircle_shell("gg-ms", "#f1f5f9", "#d1d5db", "#94a3b8", """
          <g filter="url(#ds-sm)">
            <rect x="186" y="114" width="140" height="284" rx="70" fill="#ffffff" stroke="#64748b" stroke-width="8"/>
            <line x1="256" y1="148" x2="256" y2="212" stroke="#94a3b8" stroke-width="10" stroke-linecap="round"/>
          </g>
        """)
    if name == "input-keyboard":
        keys = ""
        for r in range(3):
            for c in range(6):
                keys += f'<rect x="{126 + c * 44}" y="{184 + r * 44}" width="34" height="32" rx="7" fill="#ffffff"/>'
        keys += '<rect x="170" y="316" width="172" height="28" rx="7" fill="#ffffff"/>'
        return squircle_shell("gg-kb", "#eef2f6", "#cfd6e1", "#98a2b3", f"""
          <g filter="url(#ds-sm)">
            <rect x="98" y="156" width="316" height="214" rx="28" fill="#475569" stroke="#e2e8f0" stroke-width="6"/>
            {keys}
          </g>
        """)
    if name == "preferences-system-power-management":
        return squircle_shell("gg-pwr", "#6ee7b7", "#16a34a", "#065f46", """
          <g filter="url(#ds-sm)">
            <rect x="122" y="182" width="244" height="148" rx="28" fill="none" stroke="#ffffff" stroke-width="18"/>
            <rect x="376" y="226" width="22" height="60" rx="10" fill="#ffffff"/>
            <rect x="150" y="210" width="188" height="92" rx="14" fill="#ffffff" fill-opacity="0.32"/>
            <path d="M266 196 L216 266 L252 266 L236 318 L292 246 L256 246 Z" fill="#fef08a"/>
          </g>
        """)
    if name == "preferences-desktop-display":
        return squircle_shell("gg-dsp", "#7dd3fc", "#0284c7", "#1e3a8a", """
          <g filter="url(#ds-sm)">
            <rect x="114" y="138" width="284" height="190" rx="22" fill="#0f172a" stroke="#e2e8f0" stroke-width="10"/>
            <rect x="128" y="152" width="256" height="162" rx="12" fill="#38bdf8" fill-opacity="0.82"/>
            <path d="M128 268 Q210 218 292 262 T384 226 L384 314 L128 314 Z" fill="#1d4ed8" opacity="0.65"/>
            <rect x="228" y="328" width="56" height="44" fill="#cbd5e1"/>
            <rect x="190" y="368" width="132" height="16" rx="8" fill="#e2e8f0"/>
          </g>
        """)
    if name == "preferences-desktop-virtual":
        return squircle_shell("gg-virt", "#5eead4", "#0284c7", "#1e40af", """
          <g filter="url(#ds-sm)">
            <rect x="122" y="142" width="124" height="96" rx="18" fill="#ffffff" fill-opacity="0.92"/>
            <rect x="266" y="142" width="124" height="96" rx="18" fill="#ffffff" fill-opacity="0.68"/>
            <rect x="122" y="262" width="124" height="96" rx="18" fill="#ffffff" fill-opacity="0.68"/>
            <rect x="266" y="262" width="124" height="96" rx="18" fill="#ffffff" fill-opacity="0.92"/>
          </g>
        """)
    if name == "preferences-plugin":
        return squircle_shell("gg-plug", "#fde047", "#f97316", "#c2410c", """
          <g filter="url(#ds-sm)" fill="#ffffff">
            <path d="M168 176 L226 176 A32 32 0 1 1 286 176 L344 176 L344 234 A32 32 0 1 1 344 294 L344 352 L168 352 L168 294 A32 32 0 1 0 168 234 Z"/>
          </g>
        """)
    if name == "preferences-system-network":
        return squircle_shell("gg-net", "#56ccf2", "#0a84ff", "#003da5", """
          <g filter="url(#ds-sm)" fill="none" stroke="#ffffff" stroke-width="15" stroke-linecap="round">
            <circle cx="256" cy="256" r="128" fill="#ffffff" fill-opacity="0.16"/>
            <ellipse cx="256" cy="256" rx="58" ry="128"/>
            <line x1="128" y1="256" x2="384" y2="256"/>
            <path d="M148 194 Q256 226 364 194"/>
            <path d="M148 318 Q256 286 364 318"/>
          </g>
        """)
    if name == "preferences-system-bluetooth":
        return squircle_shell("gg-bt", "#60a5fa", "#2563eb", "#1e3a8a", """
          <path d="M256 122 L338 196 L204 316 M256 122 L256 390 L338 316 L184 186" fill="none" stroke="#ffffff" stroke-width="26" stroke-linecap="round" stroke-linejoin="round" filter="url(#ds-sm)"/>
        """)
    if name == "preferences-system-startup":
        return squircle_shell("gg-start", "#93c5fd", "#475569", "#1e293b", """
          <g filter="url(#ds-sm)" fill="none" stroke="#ffffff" stroke-width="20" stroke-linecap="round" stroke-linejoin="round">
            <path d="M256 126 A130 130 0 1 1 144 322"/>
            <line x1="124" y1="256" x2="294" y2="256"/>
            <path d="M244 206 L296 256 L244 306"/>
          </g>
        """)
    raise ValueError(f"Unknown GG setting: {name}")


def svg_gg_app(name: str) -> str:
    if name == "ark":
        return squircle_shell("gg-ark", "#d6f29c", "#65a30d", "#3f6212", """
          <g filter="url(#ds-sm)">
            <rect x="228" y="88" width="56" height="336" rx="14" fill="#ffffff" fill-opacity="0.32"/>
            <path d="M244 106 h24 M244 136 h24 M244 166 h24 M244 196 h24 M244 226 h24 M244 256 h24" stroke="#ffffff" stroke-width="10" stroke-linecap="round"/>
            <rect x="220" y="274" width="72" height="90" rx="20" fill="#ffffff"/>
            <rect x="242" y="294" width="28" height="46" rx="8" fill="#4d7c0f"/>
          </g>
        """)
    if name == "vlc":
        return squircle_shell("gg-qt", "#67e8f9", "#0284c7", "#0f172a", """
          <g filter="url(#ds-sm)">
            <circle cx="256" cy="256" r="126" fill="none" stroke="#ffffff" stroke-width="34"/>
            <path d="M232 206 L312 256 L232 306 Z" fill="#ffffff"/>
            <line x1="308" y1="308" x2="366" y2="366" stroke="#67e8f9" stroke-width="32" stroke-linecap="round"/>
          </g>
        """)
    if name == "help-browser":
        return squircle_shell("gg-help", "#7dd3fc", "#0a84ff", "#1e3a8a", f"""
          <circle cx="256" cy="256" r="134" fill="#ffffff" fill-opacity="0.22" stroke="#ffffff" stroke-width="10"/>
          <text x="256" y="330" text-anchor="middle" font-family="{FONT}" font-size="226" font-weight="800" fill="#ffffff" filter="url(#ds-sm)">?</text>
        """)
    if name == "com.apple.Automator":
        return squircle_shell("gg-auto", "#e2e8f0", "#94a3b8", "#475569", """
          <g filter="url(#ds-sm)">
            <line x1="256" y1="108" x2="256" y2="152" stroke="#38bdf8" stroke-width="12" stroke-linecap="round"/>
            <circle cx="256" cy="98" r="18" fill="#38bdf8"/>
            <rect x="148" y="152" width="216" height="168" rx="48" fill="#ffffff"/>
            <rect x="180" y="196" width="152" height="58" rx="29" fill="#0f172a"/>
            <circle cx="222" cy="225" r="16" fill="#38bdf8"/>
            <circle cx="290" cy="225" r="16" fill="#38bdf8"/>
            <rect x="196" y="336" width="120" height="52" rx="22" fill="#e2e8f0"/>
          </g>
        """)
    if name == "com.apple.DVDPlayer":
        defs = """
  <linearGradient id="disc-sheen" x1="0" y1="0" x2="1" y2="1">
    <stop offset="0%" stop-color="#a5f3fc"/>
    <stop offset="40%" stop-color="#e0e7ff"/>
    <stop offset="70%" stop-color="#f5d0fe"/>
    <stop offset="100%" stop-color="#93c5fd"/>
  </linearGradient>
"""
        return squircle_shell("gg-dvd", "#c4b5fd", "#6366f1", "#1e1b4b", f"""
          <defs>{defs}</defs>
          <g filter="url(#ds-sm)">
            <circle cx="256" cy="256" r="134" fill="url(#disc-sheen)" stroke="#ffffff" stroke-width="8"/>
            <circle cx="256" cy="256" r="46" fill="#312e81" stroke="#ffffff" stroke-width="8"/>
            <path d="M242 232 L286 256 L242 280 Z" fill="#ffffff"/>
          </g>
        """)
    raise ValueError(f"Unknown GG app: {name}")


# --- GoldenGate Liquid Glass Places (Folders, Trash, Network, Symbolics) ---

def svg_gg_folder(emblem: str = "", *, open_flap: bool = False) -> str:
    defs = """
  <linearGradient id="gf-back" x1="0" y1="0" x2="0" y2="1">
    <stop offset="0%" stop-color="#76d4ff"/>
    <stop offset="100%" stop-color="#2e99f2"/>
  </linearGradient>
  <linearGradient id="gf-front" x1="0" y1="0" x2="0" y2="1">
    <stop offset="0%" stop-color="#a8e6ff" stop-opacity="0.92"/>
    <stop offset="45%" stop-color="#5bc0ff" stop-opacity="0.90"/>
    <stop offset="100%" stop-color="#1982e8" stop-opacity="0.96"/>
  </linearGradient>
"""
    front_path = (
        '<path d="M56 206 L456 206 L432 412 Q428 430 406 430 L106 430 Q84 430 80 412 Z" fill="url(#gf-front)" stroke="url(#glass-rim)" stroke-width="4"/>'
        if open_flap
        else '<rect x="52" y="156" width="408" height="274" rx="34" fill="url(#gf-front)" stroke="url(#glass-rim)" stroke-width="4"/>'
    )
    emb = ""
    if emblem:
        emb = f'<g fill="#0c4f9c" opacity="0.48">{emblem}</g><g transform="translate(0,3)" fill="#ffffff" opacity="0.28">{emblem}</g>'
    body = f"""
  <g filter="url(#ds-icon)">
    <path d="M52 132 Q52 96 88 96 L186 96 Q208 96 220 116 L236 138 L424 138 Q460 138 460 174 L460 396 Q460 430 426 430 L86 430 Q52 430 52 396 Z" fill="url(#gf-back)" stroke="#8bdcff" stroke-width="3"/>
    <rect x="64" y="138" width="384" height="34" rx="14" fill="#ffffff" opacity="0.58"/>
    {front_path}
    <rect x="62" y="168" width="388" height="90" rx="28" fill="url(#glass-sheen)" opacity="0.55"/>
    {emb}
  </g>
"""
    return svg_wrap(body, defs)


def folder_emblem(kind: str) -> str:
    if kind == "home":
        return '<path d="M256 226 L182 288 L202 288 L202 356 L242 356 L242 312 L270 312 L270 356 L310 356 L310 288 L330 288 Z"/>'
    if kind == "desktop":
        return '<rect x="190" y="236" width="132" height="90" rx="10"/><rect x="242" y="326" width="28" height="22"/><rect x="218" y="346" width="76" height="10" rx="5"/>'
    if kind == "documents":
        return '<path d="M208 228 L278 228 L308 258 L308 358 L208 358 Z"/>'
    if kind == "download":
        return '<path d="M242 224 L270 224 L270 302 L308 302 L256 358 L204 302 L242 302 Z"/>'
    if kind == "music":
        return '<path d="M232 238 L312 222 L312 326 A24 24 0 1 1 290 302 L290 258 L244 268 L244 340 A24 24 0 1 1 222 316 Z"/>'
    if kind == "pictures":
        return '<path d="M188 238 L324 238 L324 352 L188 352 Z M206 334 L244 290 L272 320 L292 300 L312 334 Z"/>'
    if kind == "videos":
        return '<path d="M188 242 L292 242 L292 346 L188 346 Z M292 278 L336 250 L336 338 L292 310 Z"/>'
    if kind == "applications":
        return '<text x="256" y="340" text-anchor="middle" font-family="' + FONT + '" font-size="136" font-weight="800">A</text>'
    if kind == "utilities":
        return '<path d="M286 226 A34 34 0 0 0 246 278 L194 330 L216 352 L268 300 A34 34 0 0 0 320 260 L298 282 L276 260 L298 238 Z"/>'
    if kind == "development":
        return '<path d="M224 248 L178 294 L224 340 L238 326 L206 294 L238 262 Z M288 248 L334 294 L288 340 L274 326 L306 294 L274 262 Z"/>'
    if kind == "publicshare":
        return '<circle cx="256" cy="260" r="28"/><path d="M204 348 C204 304 308 304 308 348 Z"/>'
    if kind == "search":
        return '<circle cx="242" cy="278" r="36" fill="none" stroke="#0c4f9c" stroke-width="18"/><line x1="270" y1="306" x2="314" y2="350" stroke="#0c4f9c" stroke-width="20" stroke-linecap="round"/>'
    return ""


def svg_gg_trash(full: bool = False) -> str:
    defs = """
  <linearGradient id="tr-glass" x1="0" y1="0" x2="1" y2="0">
    <stop offset="0%" stop-color="#e2e8f0" stop-opacity="0.88"/>
    <stop offset="50%" stop-color="#ffffff" stop-opacity="0.72"/>
    <stop offset="100%" stop-color="#94a3b8" stop-opacity="0.85"/>
  </linearGradient>
"""
    paper = ""
    if full:
        paper = (
            '<path d="M162 126 Q200 66 250 96 Q296 58 348 118 L340 166 L170 166 Z" fill="#ffffff" stroke="#cbd5e1" stroke-width="4"/>'
            '<path d="M196 116 L246 146 M280 100 L316 140" stroke="#cbd5e1" stroke-width="4"/>'
        )
    ribs = "".join(
        f'<line x1="{x}" y1="158" x2="{x + (256-x)*0.12:.1f}" y2="416" stroke="#64748b" stroke-width="7" opacity="0.28"/>'
        for x in (176, 214, 256, 298, 336)
    )
    body = f"""
  <g filter="url(#ds-icon)">
    {paper}
    <path d="M138 134 L374 134 L344 416 Q340 442 310 442 L202 442 Q172 442 168 416 Z" fill="url(#tr-glass)" stroke="#ffffff" stroke-width="5"/>
    {ribs}
    <ellipse cx="256" cy="134" rx="118" ry="26" fill="#cbd5e1" fill-opacity="0.55" stroke="#ffffff" stroke-width="5"/>
  </g>
"""
    return svg_wrap(body, defs)


def svg_gg_place_misc(kind: str) -> str:
    if kind == "network":
        return squircle_shell("gg-pn", "#67e8f9", "#0a84ff", "#0044b5", """
          <g fill="none" stroke="#ffffff" stroke-width="15" stroke-linecap="round">
            <circle cx="256" cy="256" r="126"/>
            <ellipse cx="256" cy="256" rx="56" ry="126"/>
            <line x1="130" y1="256" x2="382" y2="256"/>
          </g>
        """)
    if kind == "server":
        return squircle_shell("gg-ps", "#cbd5e1", "#64748b", "#334155", """
          <g fill="#ffffff" filter="url(#ds-sm)">
            <rect x="134" y="138" width="244" height="66" rx="16"/>
            <rect x="134" y="224" width="244" height="66" rx="16"/>
            <rect x="134" y="310" width="244" height="66" rx="16"/>
            <circle cx="176" cy="171" r="10" fill="#22c55e"/>
            <circle cx="176" cy="257" r="10" fill="#22c55e"/>
            <circle cx="176" cy="343" r="10" fill="#38bdf8"/>
          </g>
        """)
    if kind == "recent":
        return squircle_shell("gg-rec", "#e0f2fe", "#93c5fd", "#2563eb", """
          <g fill="none" stroke="#ffffff" stroke-width="22" stroke-linecap="round" filter="url(#ds-sm)">
            <circle cx="256" cy="256" r="126"/>
            <line x1="256" y1="256" x2="256" y2="178"/>
            <line x1="256" y1="256" x2="314" y2="288"/>
          </g>
        """)
    if kind == "calendar-day":
        return squircle_shell("gg-cd", "#ffffff", "#f1f5f9", "#cbd5e1", f"""
          <rect x="44" y="44" width="424" height="128" rx="40" fill="#ff3b30"/>
          <text x="256" y="130" text-anchor="middle" font-family="{FONT}" font-size="60" font-weight="800" fill="#ffffff">DAY</text>
          <text x="256" y="366" text-anchor="middle" font-family="{FONT}" font-size="210" font-weight="700" fill="#1e293b">17</text>
        """, dark_rim=True)
    raise ValueError(kind)


def svg_gg_symbolic(kind: str) -> str:
    """Clean vibrant Apple-blue sidebar glyph (legible on both light and dark sidebars)."""
    c = "#1688ff"
    glyphs = {
        "home": f'<path d="M256 96 L80 248 L128 248 L128 416 L220 416 L220 314 L292 314 L292 416 L384 416 L384 248 L432 248 Z" fill="{c}"/>',
        "desktop": f'<rect x="74" y="114" width="364" height="242" rx="28" fill="none" stroke="{c}" stroke-width="34"/><line x1="256" y1="356" x2="256" y2="412" stroke="{c}" stroke-width="34"/><line x1="176" y1="414" x2="336" y2="414" stroke="{c}" stroke-width="34" stroke-linecap="round"/>',
        "folder": f'<path d="M74 148 Q74 114 108 114 L204 114 L240 158 L404 158 Q438 158 438 192 L438 380 Q438 414 404 414 L108 414 Q74 414 74 380 Z" fill="none" stroke="{c}" stroke-width="32" stroke-linejoin="round"/>',
        "documents": f'<path d="M136 86 L296 86 L376 166 L376 426 L136 426 Z" fill="none" stroke="{c}" stroke-width="32" stroke-linejoin="round"/><line x1="192" y1="242" x2="320" y2="242" stroke="{c}" stroke-width="26" stroke-linecap="round"/><line x1="192" y1="318" x2="320" y2="318" stroke="{c}" stroke-width="26" stroke-linecap="round"/>',
        "download": f'<circle cx="256" cy="256" r="168" fill="none" stroke="{c}" stroke-width="32"/><path d="M256 154 L256 320 M184 252 L256 326 L328 252" fill="none" stroke="{c}" stroke-width="34" stroke-linecap="round" stroke-linejoin="round"/>',
        "music": f'<path d="M206 140 L376 108 L376 348" fill="none" stroke="{c}" stroke-width="34" stroke-linecap="round" stroke-linejoin="round"/><line x1="206" y1="140" x2="206" y2="380" stroke="{c}" stroke-width="34" stroke-linecap="round"/><circle cx="166" cy="380" r="44" fill="{c}"/><circle cx="336" cy="348" r="44" fill="{c}"/>',
        "pictures": f'<rect x="84" y="114" width="344" height="284" rx="34" fill="none" stroke="{c}" stroke-width="32"/><circle cx="182" cy="206" r="30" fill="{c}"/><path d="M114 360 L216 254 L288 326 L338 276 L402 360 Z" fill="{c}"/>',
        "videos": f'<rect x="74" y="138" width="268" height="236" rx="34" fill="none" stroke="{c}" stroke-width="32"/><path d="M342 222 L438 164 L438 348 L342 290 Z" fill="{c}"/>',
        "search": f'<circle cx="222" cy="222" r="120" fill="none" stroke="{c}" stroke-width="36"/><line x1="312" y1="312" x2="418" y2="418" stroke="{c}" stroke-width="40" stroke-linecap="round"/>',
        "network": f'<circle cx="256" cy="256" r="168" fill="none" stroke="{c}" stroke-width="30"/><ellipse cx="256" cy="256" rx="76" ry="168" fill="none" stroke="{c}" stroke-width="26"/><line x1="90" y1="256" x2="422" y2="256" stroke="{c}" stroke-width="26"/>',
        "recent": f'<circle cx="256" cy="256" r="168" fill="none" stroke="{c}" stroke-width="32"/><path d="M256 154 L256 256 L334 302" fill="none" stroke="{c}" stroke-width="34" stroke-linecap="round" stroke-linejoin="round"/>',
        "computer": f'<rect x="108" y="124" width="296" height="212" rx="26" fill="none" stroke="{c}" stroke-width="32"/><line x1="66" y1="378" x2="446" y2="378" stroke="{c}" stroke-width="36" stroke-linecap="round"/>',
        "harddisk": f'<rect x="92" y="142" width="328" height="228" rx="36" fill="none" stroke="{c}" stroke-width="32"/><line x1="100" y1="292" x2="412" y2="292" stroke="{c}" stroke-width="26"/><circle cx="348" cy="332" r="20" fill="{c}"/>',
        "removable": f'<rect x="148" y="96" width="216" height="320" rx="36" fill="none" stroke="{c}" stroke-width="32"/><path d="M256 168 L256 318 M208 214 L256 166 L304 214" fill="none" stroke="{c}" stroke-width="28" stroke-linecap="round" stroke-linejoin="round"/><line x1="212" y1="342" x2="300" y2="342" stroke="{c}" stroke-width="28" stroke-linecap="round"/>',
        "optical": f'<circle cx="256" cy="256" r="168" fill="none" stroke="{c}" stroke-width="32"/><circle cx="256" cy="256" r="56" fill="none" stroke="{c}" stroke-width="30"/>',
    }
    return svg_wrap(glyphs[kind])


# --- GoldenGate Devices ---

def svg_gg_device(kind: str) -> str:
    if kind == "drive-harddisk":
        return squircle_shell("gg-hd", "#f1f5f9", "#cbd5e1", "#64748b", """
          <g filter="url(#ds-sm)">
            <rect x="110" y="138" width="292" height="248" rx="38" fill="#ffffff" stroke="#94a3b8" stroke-width="8"/>
            <rect x="126" y="302" width="260" height="66" rx="16" fill="#475569"/>
            <circle cx="348" cy="335" r="14" fill="#38bdf8"/>
            <line x1="158" y1="335" x2="262" y2="335" stroke="#94a3b8" stroke-width="10" stroke-linecap="round"/>
          </g>
        """, dark_rim=True)
    if kind == "drive-removable-media":
        return squircle_shell("gg-rm", "#fde68a", "#f59e0b", "#b45309", """
          <g filter="url(#ds-sm)">
            <rect x="150" y="114" width="212" height="260" rx="34" fill="#ffffff" fill-opacity="0.92"/>
            <rect x="206" y="374" width="100" height="36" rx="10" fill="#fef3c7"/>
            <path d="M256 178 L256 312 M214 220 L256 176 L298 220" fill="none" stroke="#d97706" stroke-width="22" stroke-linecap="round" stroke-linejoin="round"/>
          </g>
        """)
    if kind == "media-optical":
        return svg_gg_app("com.apple.DVDPlayer")
    if kind == "computer":
        return squircle_shell("gg-cmp", "#e2e8f0", "#94a3b8", "#475569", """
          <g filter="url(#ds-sm)">
            <rect x="118" y="142" width="276" height="184" rx="22" fill="#0f172a" stroke="#f8fafc" stroke-width="10"/>
            <rect x="132" y="156" width="248" height="156" rx="12" fill="#38bdf8"/>
            <path d="M132 262 Q216 218 286 256 T380 218 L380 312 L132 312 Z" fill="#1d4ed8" opacity="0.6"/>
            <path d="M84 342 L428 342 Q418 366 388 366 L124 366 Q94 366 84 342 Z" fill="#f8fafc"/>
          </g>
        """)
    if kind == "video-display":
        return svg_gg_setting("preferences-desktop-display")
    if kind == "phone":
        return squircle_shell("gg-phn", "#93c5fd", "#2563eb", "#1e3a8a", """
          <g filter="url(#ds-sm)">
            <rect x="172" y="102" width="168" height="308" rx="34" fill="#0f172a" stroke="#f8fafc" stroke-width="10"/>
            <rect x="186" y="118" width="140" height="276" rx="24" fill="#38bdf8"/>
            <rect x="230" y="128" width="52" height="14" rx="7" fill="#0f172a"/>
          </g>
        """)
    if kind == "multimedia-player":
        return squircle_shell("gg-ipd", "#f9a8d4", "#ec4899", "#831843", """
          <g filter="url(#ds-sm)">
            <rect x="170" y="102" width="172" height="308" rx="32" fill="#ffffff"/>
            <rect x="188" y="124" width="136" height="118" rx="14" fill="#1e293b"/>
            <circle cx="256" cy="322" r="56" fill="#e2e8f0" stroke="#cbd5e1" stroke-width="5"/>
            <circle cx="256" cy="322" r="20" fill="#ffffff"/>
          </g>
        """)
    raise ValueError(kind)


# --- GoldenGate Status ---

def svg_gg_status(kind: str) -> str:
    if kind == "dialog-warning":
        return svg_wrap("""
  <g filter="url(#ds-icon)">
    <path d="M256 64 L454 418 Q466 440 440 440 L72 440 Q46 440 58 418 Z" fill="#facc15" stroke="#ffffff" stroke-width="12" stroke-linejoin="round"/>
    <path d="M256 78 L420 370 Q256 260 92 370 Z" fill="url(#glass-sheen)" opacity="0.55"/>
    <rect x="236" y="178" width="40" height="148" rx="20" fill="#78350f"/>
    <circle cx="256" cy="378" r="24" fill="#78350f"/>
  </g>
""")
    if kind == "dialog-error":
        return svg_wrap("""
  <g filter="url(#ds-icon)">
    <polygon points="172,62 340,62 450,172 450,340 340,450 172,450 62,340 62,172" fill="#ef4444" stroke="#ffffff" stroke-width="12" stroke-linejoin="round"/>
    <rect x="234" y="148" width="44" height="148" rx="22" fill="#ffffff"/>
    <circle cx="256" cy="356" r="24" fill="#ffffff"/>
  </g>
""")
    if kind == "dialog-information":
        return svg_wrap("""
  <g filter="url(#ds-icon)">
    <circle cx="256" cy="256" r="196" fill="#0a84ff" stroke="#ffffff" stroke-width="12"/>
    <ellipse cx="256" cy="158" rx="146" ry="74" fill="url(#glass-sheen)" opacity="0.65"/>
    <circle cx="256" cy="158" r="26" fill="#ffffff"/>
    <rect x="234" y="214" width="44" height="156" rx="22" fill="#ffffff"/>
  </g>
""")
    if kind == "dialog-question":
        return svg_wrap(f"""
  <g filter="url(#ds-icon)">
    <circle cx="256" cy="256" r="196" fill="#6366f1" stroke="#ffffff" stroke-width="12"/>
    <ellipse cx="256" cy="158" rx="146" ry="74" fill="url(#glass-sheen)" opacity="0.65"/>
    <text x="256" y="338" text-anchor="middle" font-family="{FONT}" font-size="250" font-weight="800" fill="#ffffff">?</text>
  </g>
""")
    if kind == "avatar-default":
        return svg_wrap("""
  <g filter="url(#ds-icon)">
    <circle cx="256" cy="256" r="196" fill="#60a5fa" stroke="#ffffff" stroke-width="12"/>
    <circle cx="256" cy="196" r="68" fill="#ffffff"/>
    <path d="M132 396 C132 304 380 304 380 396 A196 196 0 0 1 132 396 Z" fill="#ffffff"/>
  </g>
""")
    raise ValueError(kind)


# =============================================================================
# TIER 4 — MIMETYPE DOCUMENT GENERATOR (Big Sur + GoldenGate)
# =============================================================================

# (primary_stem, label, accent_hex, motif, symlinks)
MIMETYPES: list[tuple[str, str, str, str, list[str]]] = [
    ("text-x-generic", "", "#64748b", "lines", []),
    ("text-x-generic-template", "TPL", "#64748b", "lines", []),
    ("application-octet-stream", "BIN", "#475569", "binary", []),
    ("application-x-zerosize", "", "#94a3b8", "none", []),
    ("unknown", "?", "#64748b", "question", []),
    ("application-x-executable", "EXEC", "#334155", "term", []),
    ("application-vnd.iccprofile", "ICC", "#8b5cf6", "color", []),
    ("inode-directory", "", "#0a84ff", "folder", []),
    ("text-plain", "TXT", "#64748b", "lines", []),
    ("text-rtf", "RTF", "#2563eb", "lines", ["application-rtf"]),
    ("x-office-document", "DOC", "#1d4ed8", "lines", []),
    ("text-html", "HTML", "#ea580c", "code", []),
    ("text-x-log", "LOG", "#475569", "lines", []),
    ("text-x-script", "SH", "#0f172a", "term", ["application-x-shellscript"]),
    ("application-pdf", "PDF", "#dc2626", "pdf", []),
    ("application-postscript", "PS", "#b91c1c", "lines", []),
    ("text-calendar", "ICS", "#e11d48", "cal", []),
    ("text-vcard", "VCF", "#7c3aed", "person", ["text-x-vcard"]),
    ("message-rfc822", "EML", "#0284c7", "mail", []),
    ("image-x-generic", "IMG", "#0d9488", "image", []),
    ("image-jpeg", "JPG", "#0891b2", "image", []),
    ("image-png", "PNG", "#059669", "image", []),
    ("image-gif", "GIF", "#d97706", "image", []),
    ("image-tiff", "TIFF", "#4f46e5", "image", []),
    ("image-bmp", "BMP", "#0284c7", "image", []),
    ("image-x-icon", "ICO", "#7c3aed", "image", []),
    ("image-vnd.adobe.photoshop", "PSD", "#1d4ed8", "image", []),
    ("audio-x-generic", "AUD", "#ec4899", "audio", []),
    ("audio-mpeg", "MP3", "#db2777", "audio", []),
    ("audio-mp4", "M4A", "#e11d48", "audio", []),
    ("audio-x-wav", "WAV", "#9333ea", "audio", []),
    ("audio-x-aiff", "AIFF", "#c026d3", "audio", []),
    ("audio-x-mpegurl", "M3U", "#be123c", "audio", []),
    ("video-x-generic", "VID", "#6366f1", "video", []),
    ("video-mp4", "MP4", "#4f46e5", "video", []),
    ("video-mpeg", "MPG", "#4338ca", "video", []),
    ("video-quicktime", "MOV", "#0284c7", "video", []),
    ("video-x-msvideo", "AVI", "#7c3aed", "video", []),
    ("package-x-generic", "PKG", "#65a30d", "zip", []),
    ("application-zip", "ZIP", "#4d7c0f", "zip", []),
    ("application-x-tar", "TAR", "#a16207", "zip", []),
    ("application-x-compressed-tar", "TGZ", "#ca8a04", "zip", []),
    ("application-gzip", "GZ", "#65a30d", "zip", []),
    ("application-x-bzip", "BZ2", "#15803d", "zip", []),
    ("application-x-bzip-compressed-tar", "TBZ", "#0f766e", "zip", []),
    ("application-x-cpio", "CPIO", "#57534e", "zip", []),
    ("font-x-generic", "FNT", "#334155", "font", []),
    ("font-ttf", "TTF", "#1e293b", "font", []),
    ("font-otf", "OTF", "#0f172a", "font", []),
    ("font-collection", "TTC", "#475569", "font", []),
    ("application-x-apple-diskimage", "DMG", "#64748b", "disc", []),
    ("application-x-cd-image", "ISO", "#475569", "disc", []),
    ("application-x-raw-disk-image", "IMG", "#334155", "disc", []),
]


def svg_document(label: str, accent: str, motif: str, style: str) -> str:
    if motif == "folder":
        return svg_gg_folder() if style == "golden-gate" else svg_gg_folder()

    glass = style == "golden-gate"
    page_top = "#f5fbff" if glass else "#ffffff"
    page_bot = "#dbeafe" if glass else "#f1f5f9"
    stroke_c = "#93c5fd" if glass else "#cbd5e1"
    fold_c = "#bfdbfe" if glass else "#e2e8f0"

    art = ""
    if motif == "lines":
        art = "".join(
            f'<rect x="148" y="{y}" width="{w}" height="14" rx="7" fill="{accent}" opacity="0.28"/>'
            for y, w in [(152, 160), (186, 212), (220, 194), (254, 216), (288, 148)]
        )
    elif motif == "binary":
        art = f'<text x="256" y="250" text-anchor="middle" font-family="monospace" font-size="68" font-weight="700" fill="{accent}" opacity="0.7">01</text><text x="256" y="310" text-anchor="middle" font-family="monospace" font-size="52" font-weight="700" fill="{accent}" opacity="0.45">10</text>'
    elif motif == "question":
        art = f'<text x="256" y="294" text-anchor="middle" font-family="{FONT}" font-size="168" font-weight="700" fill="{accent}" opacity="0.65">?</text>'
    elif motif == "term":
        art = f'<rect x="150" y="156" width="212" height="146" rx="18" fill="#0f172a"/><path d="M182 204 L222 232 L182 260" fill="none" stroke="#38bdf8" stroke-width="14" stroke-linecap="round" stroke-linejoin="round"/><line x1="238" y1="260" x2="292" y2="260" stroke="#e2e8f0" stroke-width="12" stroke-linecap="round"/>'
    elif motif == "color":
        art = '<circle cx="230" cy="222" r="46" fill="#ef4444" opacity="0.75"/><circle cx="282" cy="222" r="46" fill="#3b82f6" opacity="0.75"/><circle cx="256" cy="264" r="46" fill="#22c55e" opacity="0.75"/>'
    elif motif == "code":
        art = f'<path d="M210 190 L158 242 L210 294 M302 190 L354 242 L302 294 M270 176 L242 308" fill="none" stroke="{accent}" stroke-width="18" stroke-linecap="round" stroke-linejoin="round"/>'
    elif motif == "pdf":
        art = f'<path d="M256 154 C216 250 162 292 178 308 C196 326 270 250 326 266 C348 274 340 246 284 226 C246 212 248 164 256 154 Z" fill="none" stroke="{accent}" stroke-width="18" stroke-linecap="round" stroke-linejoin="round"/>'
    elif motif == "cal":
        art = f'<rect x="172" y="168" width="168" height="142" rx="18" fill="none" stroke="{accent}" stroke-width="14"/><rect x="172" y="168" width="168" height="42" rx="14" fill="{accent}"/><text x="256" y="286" text-anchor="middle" font-family="{FONT}" font-size="68" font-weight="800" fill="{accent}">17</text>'
    elif motif == "person":
        art = f'<circle cx="256" cy="202" r="42" fill="{accent}" opacity="0.82"/><path d="M180 306 C180 252 332 252 332 306 Z" fill="{accent}" opacity="0.82"/>'
    elif motif == "mail":
        art = f'<rect x="158" y="182" width="196" height="128" rx="16" fill="none" stroke="{accent}" stroke-width="14"/><path d="M164 190 L256 262 L348 190" fill="none" stroke="{accent}" stroke-width="14" stroke-linejoin="round"/>'
    elif motif == "image":
        art = f'<rect x="154" y="164" width="204" height="144" rx="16" fill="{accent}" opacity="0.22" stroke="{accent}" stroke-width="10"/><circle cx="204" cy="212" r="18" fill="{accent}"/><path d="M166 296 L228 228 L270 272 L300 244 L348 296 Z" fill="{accent}" opacity="0.82"/>'
    elif motif == "audio":
        art = f'<path d="M222 174 L322 150 L322 276" fill="none" stroke="{accent}" stroke-width="18" stroke-linecap="round" stroke-linejoin="round"/><line x1="222" y1="174" x2="222" y2="294" stroke="{accent}" stroke-width="18" stroke-linecap="round"/><circle cx="198" cy="296" r="28" fill="{accent}"/><circle cx="298" cy="278" r="28" fill="{accent}"/>'
    elif motif == "video":
        art = f'<circle cx="256" cy="236" r="76" fill="{accent}" opacity="0.20" stroke="{accent}" stroke-width="12"/><path d="M236 196 L296 236 L236 276 Z" fill="{accent}"/>'
    elif motif == "zip":
        art = f'<rect x="234" y="114" width="44" height="180" rx="8" fill="{accent}" opacity="0.25"/><path d="M244 128 h24 M244 156 h24 M244 184 h24 M244 212 h24 M244 240 h24" stroke="{accent}" stroke-width="9" stroke-linecap="round"/><rect x="228" y="252" width="56" height="58" rx="12" fill="{accent}"/>'
    elif motif == "font":
        art = f'<text x="256" y="286" text-anchor="middle" font-family="{FONT}" font-size="148" font-weight="700" fill="{accent}">Aa</text>'
    elif motif == "disc":
        art = f'<circle cx="256" cy="236" r="78" fill="{accent}" opacity="0.24" stroke="{accent}" stroke-width="12"/><circle cx="256" cy="236" r="24" fill="#ffffff" stroke="{accent}" stroke-width="10"/>'

    badge = ""
    if label:
        fs = 64 if len(label) <= 3 else (52 if len(label) == 4 else 46)
        badge = f"""
    <rect x="128" y="346" width="256" height="86" rx="20" fill="{accent}"/>
    <text x="256" y="{346 + 43 + fs * 0.34:.1f}" text-anchor="middle" font-family="{FONT}" font-size="{fs}" font-weight="800" fill="#ffffff">{label}</text>
"""
    defs = f"""
  <linearGradient id="doc-bg" x1="0" y1="0" x2="0" y2="1">
    <stop offset="0%" stop-color="{page_top}"/>
    <stop offset="100%" stop-color="{page_bot}"/>
  </linearGradient>
"""
    body = f"""
  <g filter="url(#ds-icon)">
    <path d="M100 54 L318 54 L412 148 L412 436 Q412 460 388 460 L124 460 Q100 460 100 436 Z" fill="url(#doc-bg)" stroke="{stroke_c}" stroke-width="{6 if glass else 5}"/>
    <path d="M318 54 L318 134 Q318 148 332 148 L412 148 Z" fill="{fold_c}" stroke="{stroke_c}" stroke-width="3"/>
    {art}
    {badge}
  </g>
"""
    return svg_wrap(body, defs)


# =============================================================================
# RENDERING & INSTALLATION
# =============================================================================

def _render_svg_task(args: tuple[str, str]) -> str:
    svg_text, out_png = args
    with tempfile.NamedTemporaryFile("w", suffix=".svg", delete=False, encoding="utf-8") as tf:
        tf.write(svg_text)
        svg_path = Path(tf.name)
    try:
        res = subprocess.run(
            ["rsvg-convert", "-w", str(RENDER_SIZE), "-h", str(RENDER_SIZE), "-o", out_png, str(svg_path)],
            capture_output=True, text=True,
        )
        if res.returncode != 0:
            raise RuntimeError(f"rsvg-convert failed for {out_png}: {res.stderr}")
    finally:
        svg_path.unlink(missing_ok=True)
    return out_png


def write_resized(master: Path, out_dir: Path, sizes: tuple[int, ...], primary: str, symlinks: list[str], *, layout: str, ctx: str, overwrite: bool = True) -> int:
    """Write resized PNGs and symlinks.
    layout='size_first' -> out_dir/<sz>x<sz>/<ctx>/<name>.png (Tiger/SL/ML/BigSur)
    layout='ctx_first'  -> out_dir/<ctx>/<sz>x<sz>/<name>.png (GoldenGate)
    """
    written = 0
    with Image.open(master) as im:
        rgba = im.convert("RGBA")
        for sz in sizes:
            target_dir = (out_dir / f"{sz}x{sz}" / ctx) if layout == "size_first" else (out_dir / ctx / f"{sz}x{sz}")
            target_dir.mkdir(parents=True, exist_ok=True)
            primary_path = target_dir / f"{primary}.png"
            if overwrite or (not primary_path.exists() and not primary_path.is_symlink()):
                if primary_path.is_symlink() or primary_path.exists():
                    primary_path.unlink()
                out_im = rgba if sz == RENDER_SIZE else rgba.resize((sz, sz), Image.Resampling.LANCZOS)
                out_im.save(primary_path, optimize=True)
                written += 1
            for sym in symlinks:
                sym_path = target_dir / f"{sym}.png"
                if sym_path.is_symlink() or sym_path.exists():
                    if not overwrite:
                        continue
                    sym_path.unlink()
                os.symlink(primary_path.name, sym_path)
    return written


def registered_sizes(theme_dir: Path, ctx: str) -> tuple[int, ...]:
    sizes = []
    for child in sorted(theme_dir.iterdir()):
        if child.is_dir() and re.match(r"^(\d+)x\1$", child.name) and (child / ctx).is_dir():
            sizes.append(int(child.name.split("x")[0]))
    return tuple(sorted(sizes)) if sizes else (16, 32, 48, 64, 128, 256)


def update_goldengate_index(gg_dir: Path, gg_dark_dir: Path) -> None:
    ctx_map = {
        "apps": "Applications",
        "places": "Places",
        "devices": "Devices",
        "mimetypes": "MimeTypes",
        "status": "Status",
    }
    dirs: list[tuple[str, int]] = []
    present_cats: list[str] = []
    for ctx in ("apps", "devices", "mimetypes", "places", "status"):
        cat_dir = gg_dir / ctx
        if not cat_dir.is_dir():
            continue
        found = False
        for sz_dir in sorted(cat_dir.iterdir(), key=lambda p: int(p.name.split("x")[0]) if re.match(r"^\d+x\d+$", p.name) else 0):
            m = re.match(r"^(\d+)x\1$", sz_dir.name)
            if m and sz_dir.is_dir():
                dirs.append((ctx, int(m.group(1))))
                found = True
        if found:
            present_cats.append(ctx)

    def make_index(name: str, comment: str, inherits: str) -> str:
        lines = [
            "[Icon Theme]",
            f"Name={name}",
            f"Comment={comment}",
            f"Inherits={inherits}",
            "Example=org.kde.dolphin",
            f"Directories={','.join(f'{c}/{s}x{s}' for c, s in dirs)}",
            "",
        ]
        for c, s in dirs:
            lines += [
                f"[{c}/{s}x{s}]",
                f"Size={s}",
                f"Context={ctx_map[c]}",
                "Type=Fixed",
                "",
            ]
        return "\n".join(lines)

    (gg_dir / "index.theme").write_text(
        make_index("GoldenGate", "macOS 27 (Golden Gate) local icon theme", "WhiteSur-light,Adwaita,hicolor"),
        encoding="utf-8",
    )
    if gg_dark_dir.is_dir():
        (gg_dark_dir / "index.theme").write_text(
            make_index("GoldenGate-dark", "macOS 27 (Golden Gate) local dark icon theme", "WhiteSur-dark,Adwaita,hicolor"),
            encoding="utf-8",
        )
        for cat in present_cats:
            link = gg_dark_dir / cat
            if link.is_symlink() or link.exists():
                if link.is_symlink() or link.is_file():
                    link.unlink()
                else:
                    shutil.rmtree(link)
            os.symlink(f"../GoldenGate/{cat}", link)


def collect_existing_stems(theme_dir: Path, ctx: str) -> set[str]:
    stems: set[str] = set()
    for p in theme_dir.rglob("*.png"):
        if ctx in p.parts and (not p.is_symlink() or p.exists()):
            stems.add(p.stem)
    return stems


def build_jobs(only: str, data_home: Path) -> tuple[dict[str, str], list[tuple]]:
    """Returns (svg_map: key->svg_text, install_specs)."""
    svgs: dict[str, str] = {}
    # Each spec: (key, theme_dir, layout, ctx, sizes, primary, symlinks, overwrite)
    specs: list[tuple] = []

    tiger_dir = data_home / "icons" / "MacOS-Tiger"
    sl_dir = data_home / "icons" / "MacOS-SnowLeopard"
    ml_dir = data_home / "icons" / "MacOS-MountainLion"
    bs_dir = data_home / "icons" / "MacOS-BigSur"
    gg_dir = data_home / "icons" / "GoldenGate"

    if only in ("all", "tier2"):
        # Retro Reminders & Maps (Tiger, SL, ML)
        for era, tdir, rem_fn in (
            ("tiger", tiger_dir, svg_reminders_tiger),
            ("snow-leopard", sl_dir, svg_reminders_sl),
            ("mountain-lion", ml_dir, svg_reminders_ml),
        ):
            if not tdir.is_dir():
                continue
            szs = registered_sizes(tdir, "apps")
            k_rem = f"t2_rem_{era}"
            svgs[k_rem] = rem_fn()
            specs.append((k_rem, tdir, "size_first", "apps", szs, "gnome-todo",
                          ["mavernix-reminders", "com.apple.reminders", "org.gnome.Todo"], True))

            k_map = f"t2_map_{era}"
            svgs[k_map] = svg_maps_era(era)
            specs.append((k_map, tdir, "size_first", "apps", szs, "org.gnome.Maps",
                          ["mavernix-maps", "com.apple.Maps", "marble"], True))

        # Retro App Store (Tiger & Snow Leopard only)
        for era, tdir in (("tiger", tiger_dir), ("snow-leopard", sl_dir)):
            if not tdir.is_dir():
                continue
            szs = registered_sizes(tdir, "apps")
            k_as = f"t2_as_{era}"
            svgs[k_as] = svg_app_store_retro(era)
            specs.append((k_as, tdir, "size_first", "apps", szs, "mavernix-app-store",
                          ["system-software-install", "com.apple.AppStore", "org.gnome.Software", "plasmadiscover"], True))

        # Big Sur missing Settings panes
        if bs_dir.is_dir():
            bs_szs = registered_sizes(bs_dir, "apps")
            svgs["t2_bs_upd"] = svg_bigsur_software_update()
            specs.append(("t2_bs_upd", bs_dir, "size_first", "apps", bs_szs, "system-software-update",
                          ["com.apple.SoftwareUpdate"], True))
            svgs["t2_bs_net"] = svg_bigsur_network()
            specs.append(("t2_bs_net", bs_dir, "size_first", "apps", bs_szs, "preferences-system-network",
                          ["com.apple.preference.network"], True))

    if only in ("all", "tier3") and gg_dir.is_dir():
        gg_app_szs = (48, 128, 256)
        gg_place_szs = (22, 32, 48, 128, 256)
        gg_dev_szs = (22, 32, 48, 128, 256)
        gg_status_szs = (32, 48, 128, 256)

        # 20 missing Settings panes in GoldenGate
        gg_settings: list[tuple[str, list[str], bool]] = [
            ("system-software-update", ["com.apple.SoftwareUpdate"], False),
            ("preferences-system-notifications", ["preferences-desktop-notification"], False),
            ("system-users", ["preferences-system-users"], False),
            ("preferences-online-accounts", [], False),
            ("printer", ["preferences-devices-printer"], True),
            ("preferences-desktop-accessibility", [], False),
            ("applications-other", [], False),
            ("preferences-desktop-theme", [], False),
            ("preferences-desktop-wallpaper", ["preferences-desktop-screensaver"], False),
            ("preferences-desktop-sound", [], False),
            ("input-touchpad", [], True),
            ("input-mouse", [], True),
            ("input-keyboard", ["preferences-desktop-keyboard"], True),
            ("preferences-system-power-management", [], False),
            ("preferences-desktop-display", [], False),
            ("preferences-desktop-virtual", [], False),
            ("preferences-plugin", [], False),
            ("preferences-system-network", ["com.apple.preference.network"], False),
            ("preferences-system-bluetooth", ["bluetooth"], False),
            ("preferences-system-startup", ["preferences-system-login"], False),
        ]
        for primary, syms, also_dev in gg_settings:
            k = f"t3_gg_set_{primary}"
            svgs[k] = svg_gg_setting(primary)
            specs.append((k, gg_dir, "ctx_first", "apps", gg_app_szs, primary, syms, True))
            if also_dev:
                specs.append((k, gg_dir, "ctx_first", "devices", gg_dev_szs, primary, [], True))

        # 5 missing GoldenGate apps
        for primary, syms in (
            ("ark", ["org.gnome.FileRoller", "com.apple.archiveutility"]),
            ("vlc", ["mpv", "mavernix-quicktime", "com.apple.QuickTimePlayerX"]),
            ("help-browser", ["system-help", "com.apple.helpviewer"]),
            ("com.apple.Automator", []),
            ("com.apple.DVDPlayer", []),
        ):
            k = f"t3_gg_app_{primary}"
            svgs[k] = svg_gg_app(primary)
            specs.append((k, gg_dir, "ctx_first", "apps", gg_app_szs, primary, syms, True))

        # 36 GoldenGate places
        folder_specs = [
            ("folder", "", False, []),
            ("folder-open", "", True, []),
            ("folder-applications", "applications", False, []),
            ("folder-development", "development", False, []),
            ("folder-documents", "documents", False, []),
            ("folder-download", "download", False, ["folder-downloads"]),
            ("folder-music", "music", False, []),
            ("folder-pictures", "pictures", False, []),
            ("folder-publicshare", "publicshare", False, []),
            ("folder-saved-search", "search", False, []),
            ("folder-utilities", "utilities", False, []),
            ("folder-videos", "videos", False, []),
            ("user-home", "home", False, []),
            ("user-desktop", "desktop", False, []),
        ]
        for primary, emb, is_open, syms in folder_specs:
            k = f"t3_gg_pl_{primary}"
            svgs[k] = svg_gg_folder(folder_emblem(emb), open_flap=is_open)
            specs.append((k, gg_dir, "ctx_first", "places", gg_place_szs, primary, syms, True))

        for k_id, fn, primary, syms in (
            ("trash", lambda: svg_gg_trash(False), "user-trash", []),
            ("trash_full", lambda: svg_gg_trash(True), "user-trash-full", []),
            ("net", lambda: svg_gg_place_misc("network"), "network-workgroup", ["folder-network"]),
            ("srv", lambda: svg_gg_place_misc("server"), "network-server", ["folder-remote"]),
            ("rec", lambda: svg_gg_place_misc("recent"), "document-open-recent", []),
            ("calday", lambda: svg_gg_place_misc("calendar-day"), "view-calendar-day", []),
        ):
            k = f"t3_gg_pl_{k_id}"
            svgs[k] = fn()
            specs.append((k, gg_dir, "ctx_first", "places", gg_place_szs, primary, syms, True))

        # 12 blue symbolic places
        for kind, primary, syms in (
            ("home", "user-home-symbolic", []),
            ("desktop", "user-desktop-symbolic", []),
            ("folder", "folder-symbolic", []),
            ("documents", "folder-documents-symbolic", []),
            ("download", "folder-download-symbolic", ["folder-downloads-symbolic"]),
            ("music", "folder-music-symbolic", []),
            ("pictures", "folder-pictures-symbolic", []),
            ("videos", "folder-videos-symbolic", []),
            ("search", "folder-saved-search-symbolic", []),
            ("network", "network-workgroup-symbolic", []),
            ("recent", "document-open-recent-symbolic", []),
        ):
            k = f"t3_gg_psym_{kind}"
            svgs[k] = svg_gg_symbolic(kind)
            specs.append((k, gg_dir, "ctx_first", "places", gg_place_szs, primary, syms, True))

        # Devices (non-hardware-pane items; printer/kb/mouse/touchpad added above)
        for kind, primary, syms in (
            ("drive-harddisk", "drive-harddisk", ["drive-harddisk-root"]),
            ("drive-removable-media", "drive-removable-media", []),
            ("media-optical", "media-optical", []),
            ("computer", "computer", ["help-about"]),
            ("video-display", "video-display", []),
            ("phone", "phone", ["smartphone"]),
            ("multimedia-player", "multimedia-player", []),
        ):
            k = f"t3_gg_dev_{kind}"
            svgs[k] = svg_gg_device(kind)
            specs.append((k, gg_dir, "ctx_first", "devices", gg_dev_szs, primary, syms, True))

        # 4 blue symbolic devices
        for kind, primary in (
            ("computer", "computer-symbolic"),
            ("harddisk", "drive-harddisk-symbolic"),
            ("removable", "drive-removable-media-symbolic"),
            ("optical", "media-optical-symbolic"),
        ):
            k = f"t3_gg_dsym_{kind}"
            svgs[k] = svg_gg_symbolic(kind)
            specs.append((k, gg_dir, "ctx_first", "devices", gg_dev_szs, primary, [], True))

        # 6 status icons
        for kind, syms in (
            ("dialog-warning", []),
            ("dialog-error", []),
            ("dialog-information", []),
            ("dialog-question", []),
            ("avatar-default", ["user-identity"]),
        ):
            k = f"t3_gg_st_{kind}"
            svgs[k] = svg_gg_status(kind)
            specs.append((k, gg_dir, "ctx_first", "status", gg_status_szs, kind, syms, True))

    if only in ("all", "tier4"):
        # MacOS-BigSur missing mimetypes ONLY (never overwrite genuine extracted Apple PNGs).
        if bs_dir.is_dir():
            bs_mime_szs = registered_sizes(bs_dir, "mimetypes")
            existing_bs_mimes = collect_existing_stems(bs_dir, "mimetypes")
            for primary, label, accent, motif, syms in MIMETYPES:
                missing_names = [n for n in [primary, *syms] if n not in existing_bs_mimes]
                if not missing_names:
                    continue
                k = f"t4_bs_{primary}"
                svgs[k] = svg_document(label, accent, motif, "big-sur")
                specs.append((k, bs_dir, "size_first", "mimetypes", bs_mime_szs,
                              missing_names[0], missing_names[1:], False))

        # GoldenGate full 56-stem Liquid Glass mimetypes.
        if gg_dir.is_dir():
            gg_mime_szs = (32, 48, 128, 256)
            for primary, label, accent, motif, syms in MIMETYPES:
                k = f"t4_gg_{primary}"
                svgs[k] = svg_document(label, accent, motif, "golden-gate")
                specs.append((k, gg_dir, "ctx_first", "mimetypes", gg_mime_szs, primary, syms, True))

    return svgs, specs


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--data-home",
        type=Path,
        default=Path(os.environ.get("XDG_DATA_HOME") or Path.home() / ".local" / "share"),
    )
    parser.add_argument("--only", choices=("all", "tier2", "tier3", "tier4"), default="all")
    parser.add_argument("--dry-run", action="store_true")
    args = parser.parse_args()

    if shutil.which("rsvg-convert") is None:
        raise SystemExit("rsvg-convert is required")

    svgs, specs = build_jobs(args.only, args.data_home)
    print(f"Prepared {len(svgs)} unique master SVGs covering {len(specs)} install targets ({args.only}).")
    if args.dry_run:
        return 0

    with tempfile.TemporaryDirectory(prefix="mavernix-missing-icons-") as td:
        td_path = Path(td)
        render_tasks = [(svg_text, str(td_path / f"{key}.png")) for key, svg_text in svgs.items()]
        masters: dict[str, Path] = {}
        workers = min(len(render_tasks), max(2, min(12, os.cpu_count() or 4)))
        with concurrent.futures.ProcessPoolExecutor(max_workers=workers) as pool:
            key_by_out = {str(td_path / f"{key}.png"): key for key in svgs}
            for out_png in pool.map(_render_svg_task, render_tasks):
                masters[key_by_out[out_png]] = Path(out_png)

        total_written = 0
        for key, theme_dir, layout, ctx, sizes, primary, symlinks, overwrite in specs:
            total_written += write_resized(
                masters[key], theme_dir, sizes, primary, symlinks,
                layout=layout, ctx=ctx, overwrite=overwrite,
            )

        # Ensure GoldenGate places/folder-root.png points cleanly to devices/drive-harddisk-root.png
        gg_dir = args.data_home / "icons" / "GoldenGate"
        gg_dark_dir = args.data_home / "icons" / "GoldenGate-dark"
        if args.only in ("all", "tier3") and gg_dir.is_dir():
            for sz in (22, 32, 48, 128, 256):
                target = gg_dir / "places" / f"{sz}x{sz}" / "folder-root.png"
                src = gg_dir / "devices" / f"{sz}x{sz}" / "drive-harddisk-root.png"
                if src.exists():
                    target.parent.mkdir(parents=True, exist_ok=True)
                    if target.is_symlink() or target.exists():
                        target.unlink()
                    os.symlink(f"../../devices/{sz}x{sz}/drive-harddisk-root.png", target)
            update_goldengate_index(gg_dir, gg_dark_dir)

        print(f"Wrote {total_written} resized PNG files (+ symlinks).")

    # Refresh GTK icon caches on every touched theme.
    for theme_dir in (
        args.data_home / "icons" / "MacOS-Tiger",
        args.data_home / "icons" / "MacOS-SnowLeopard",
        args.data_home / "icons" / "MacOS-MountainLion",
        args.data_home / "icons" / "MacOS-BigSur",
        args.data_home / "icons" / "GoldenGate",
    ):
        if theme_dir.is_dir():
            res = subprocess.run(["gtk-update-icon-cache", "-f", "-t", str(theme_dir)], capture_output=True, text=True)
            if res.returncode != 0:
                print(f"WARN: gtk-update-icon-cache failed on {theme_dir}: {res.stderr.strip()}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
