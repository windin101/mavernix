#!/usr/bin/env python3
"""Generate period-authentic Apple menu bar logos for retro Mavernix themes.

Derives the Apple silhouette locally from the user's own imported Mojave theme
asset (~/.local/share/mavernix/themes/mojave/images/panel-logo@2x.png) and
writes styled PNGs into ~/.local/share/mavernix/theme-overrides/<theme>/images/.
No Apple artwork is stored in the repository.

Themes populated:
  - cheetah       (Mac OS X 10.0 deep glossy Aqua blue)
  - tiger         (Mac OS X 10.4 bright luminous Aqua blue; inherited by tiger-metal)
  - snow-leopard  (Mac OS X 10.6 glossy 3D graphite/black glass with lens highlight)
  - mountain-lion (Mac OS X 10.8 sleek dark obsidian metallic)
"""

from __future__ import annotations

import argparse
import os
import subprocess
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

RETRO_THEMES = ("cheetah", "tiger", "snow-leopard", "mountain-lion")
OUTPUT_FILENAMES = (
    "panel-logo.png",
    "panel-logo@2x.png",
    "panel-logo-highlighted.png",
    "panel-logo-highlighted@2x.png",
)

# Logical @1x canvas size fits cleanly inside the 22px retro menu bar (21px above separator).
W1X, H1X = 19, 20
SCALE_2X = 2
SS = 4  # 4x supersampling over @2x -> 152x160 working canvas.
W_SS, H_SS = W1X * SCALE_2X * SS, H1X * SCALE_2X * SS

# Apple silhouette target size inside the @2x canvas (before SS).
SIL_H_2X = 31.0


def default_data_home() -> Path:
    return Path(os.environ.get("XDG_DATA_HOME") or (Path.home() / ".local" / "share"))


def default_source_mask() -> Path:
    return default_data_home() / "mavernix" / "themes" / "mojave" / "images" / "panel-logo@2x.png"


def default_out_dir() -> Path:
    return default_data_home() / "mavernix" / "theme-overrides"


def load_silhouette_mask(source_path: Path) -> tuple[np.ndarray, tuple[int, int, int, int]]:
    """Returns float32 [0..1] alpha mask on (H_SS, W_SS) and its (x0, y0, x1, y1) bbox."""
    img = Image.open(source_path).convert("RGBA")
    alpha = img.getchannel("A")
    bbox = alpha.getbbox()
    if bbox is None:
        raise ValueError(f"{source_path} has an empty alpha channel")

    cropped = alpha.crop(bbox)
    cw, ch = cropped.size
    target_h = int(round(SIL_H_2X * SS))
    target_w = int(round(target_h * (cw / ch)))
    scaled = cropped.resize((target_w, target_h), Image.Resampling.LANCZOS)

    canvas = Image.new("L", (W_SS, H_SS), 0)
    ox = (W_SS - target_w) // 2
    # Slightly higher than geometric center so the leaf + body optically match bold "Finder".
    oy = int(round(3.5 * SCALE_2X * SS)) - 12
    oy = max(4, min(H_SS - target_h - 10, oy))
    canvas.paste(scaled, (ox, oy))

    # Crisp edge refinement while keeping smooth anti-aliasing.
    arr = np.asarray(canvas, dtype=np.float32) / 255.0
    # Slight S-curve around 0.5 avoids soft fuzzy fringe from upscaling a 38x44 mask.
    arr = np.clip((arr - 0.12) / 0.76, 0.0, 1.0)
    arr = arr * arr * (3.0 - 2.0 * arr)
    return arr, (ox, oy, ox + target_w, oy + target_h)


def blur_mask(arr: np.ndarray, radius: float) -> np.ndarray:
    img = Image.fromarray(np.clip(arr * 255.0, 0, 255).astype(np.uint8), mode="L")
    img = img.filter(ImageFilter.GaussianBlur(radius=radius))
    return np.asarray(img, dtype=np.float32) / 255.0


def shift_mask(arr: np.ndarray, dx: float, dy: float) -> np.ndarray:
    img = Image.fromarray(np.clip(arr * 255.0, 0, 255).astype(np.uint8), mode="L")
    shifted = img.transform(
        img.size,
        Image.Transform.AFFINE,
        (1, 0, -dx, 0, 1, -dy),
        resample=Image.Resampling.BICUBIC,
        fillcolor=0,
    )
    return np.asarray(shifted, dtype=np.float32) / 255.0


def smoothstep(edge0: float, edge1: float, x: np.ndarray) -> np.ndarray:
    t = np.clip((x - edge0) / (edge1 - edge0 + 1e-8), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def lerp_rgb(
    c0: tuple[float, float, float] | np.ndarray,
    c1: tuple[float, float, float] | np.ndarray,
    t: np.ndarray,
) -> np.ndarray:
    t = np.clip(t, 0.0, 1.0)[..., None]
    a = np.asarray(c0, dtype=np.float32)
    b = np.asarray(c1, dtype=np.float32)
    if a.ndim == 1:
        a = a[None, None, :]
    if b.ndim == 1:
        b = b[None, None, :]
    return a * (1.0 - t) + b * t


def blend_over_rgb(dst: np.ndarray, src_rgb: np.ndarray | tuple[float, float, float], weight: np.ndarray) -> np.ndarray:
    w = np.clip(weight, 0.0, 1.0)[..., None]
    if isinstance(src_rgb, tuple):
        src = np.asarray(src_rgb, dtype=np.float32)[None, None, :]
    else:
        src = src_rgb
    return dst * (1.0 - w) + src * w


def composite_rgba(fg_rgb: np.ndarray, fg_a: np.ndarray, bg_rgb: np.ndarray, bg_a: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """Standard Porter-Duff src-over compositing on unpremultiplied float32 arrays."""
    out_a = fg_a + bg_a * (1.0 - fg_a)
    safe_a = np.where(out_a > 1e-6, out_a, 1.0)[..., None]
    out_rgb = (fg_rgb * fg_a[..., None] + bg_rgb * (bg_a * (1.0 - fg_a))[..., None]) / safe_a
    return np.clip(out_rgb, 0.0, 1.0), np.clip(out_a, 0.0, 1.0)


def hex_f(code: str) -> tuple[float, float, float]:
    h = code.lstrip("#")
    return (int(h[0:2], 16) / 255.0, int(h[2:4], 16) / 255.0, int(h[4:6], 16) / 255.0)


def normalized_coords(bbox: tuple[int, int, int, int]) -> tuple[np.ndarray, np.ndarray]:
    x0, y0, x1, y1 = bbox
    yy, xx = np.mgrid[0:H_SS, 0:W_SS].astype(np.float32)
    u = (xx - x0) / max(1.0, float(x1 - x0))
    v = (yy - y0) / max(1.0, float(y1 - y0))
    return u, v


def render_aqua_logo(
    mask: np.ndarray,
    bbox: tuple[int, int, int, int],
    *,
    top_color: str,
    mid_color: str,
    bot_color: str,
    rim_color: str,
    caustic_color: str,
    caustic_peak: str,
    caustic_strength: float,
    caustic_center_v: float,
    caustic_ry: float,
    spec_strength: float,
    leaf_spec_strength: float,
    shadow_color: str,
    shadow_alpha: float,
    shadow_dy_px: float,
    shadow_blur: float,
    rim_strength: float,
) -> Image.Image:
    u, v = normalized_coords(bbox)

    # Vertical rich blue body gradient.
    top_mid = lerp_rgb(hex_f(top_color), hex_f(mid_color), smoothstep(0.05, 0.48, v))
    body = lerp_rgb(top_mid, hex_f(bot_color), smoothstep(0.42, 0.96, v))

    # Inner thickness / bevel using blurred mask so edges stay deep royal blue.
    inner_soft = blur_mask(mask, 9.0)
    inner_tight = blur_mask(mask, 3.8)
    edge_rim = np.clip((1.0 - inner_soft) * 1.45, 0.0, 1.0)
    edge_bevel = np.clip((1.0 - inner_tight) * 1.25, 0.0, 1.0)

    # Subtle radial lobe sheen on upper-left & upper-right apples lobes.
    lobe_left = np.exp(-(((u - 0.31) / 0.25) ** 2 + ((v - 0.43) / 0.20) ** 2))
    lobe_right = np.exp(-(((u - 0.67) / 0.22) ** 2 + ((v - 0.43) / 0.17) ** 2))
    leaf_glow = np.exp(-(((u - 0.61) / 0.16) ** 2 + ((v - 0.11) / 0.12) ** 2))

    # Lower Aqua internal refraction caustic (bright sky-blue/cyan inner crescent).
    dx_c = (u - 0.49) / 0.34
    dy_c = (v - caustic_center_v) / caustic_ry
    caustic_oval = np.exp(-(dx_c ** 2 + dy_c ** 2) * 1.25)
    # Keep the caustic nestled inside the rim for genuine glass gel depth.
    caustic_mask = caustic_oval * smoothstep(0.28, 0.88, inner_soft) * smoothstep(0.45, 0.72, v)
    caustic_core = caustic_mask * np.exp(-(((u - 0.49) / 0.22) ** 2 + ((v - (caustic_center_v + 0.06)) / (caustic_ry * 0.55)) ** 2))
    body = blend_over_rgb(body, hex_f(caustic_color), caustic_mask * caustic_strength)
    body = blend_over_rgb(body, hex_f(caustic_peak), caustic_core * caustic_strength * 0.82)

    # Dark cobalt rim hugging the outer contour.
    rim_weight = np.clip(edge_rim * rim_strength * (0.55 + 0.45 * smoothstep(0.25, 0.90, v)), 0.0, 1.0)
    body = blend_over_rgb(body, hex_f(rim_color), rim_weight)

    # Classic Aqua curved top-dome specular highlight (strongest on top-left lobe & leaf).
    # Create an offset inner mask from slightly below top edge to catch the rounded shoulder.
    upper_dome_curve = 0.54 - 0.14 * ((u - 0.42) ** 2)
    upper_zone = 1.0 - smoothstep(upper_dome_curve - 0.18, upper_dome_curve + 0.06, v)
    dome_spot = (0.85 * lobe_left + 0.45 * lobe_right) * upper_zone * smoothstep(0.16, 0.62, inner_tight)

    # Sharp bright specular glints on top of upper-left lobe and top-right shoulder.
    glint_left = np.exp(-(((u - 0.30) / 0.13) ** 2 + ((v - 0.34) / 0.068) ** 2))
    glint_right = np.exp(-(((u - 0.65) / 0.11) ** 2 + ((v - 0.33) / 0.060) ** 2))
    glint_leaf = np.exp(-(((u - 0.58) / 0.10) ** 2 + ((v - 0.08) / 0.055) ** 2))

    ice_blue = hex_f("#b8e2ff")
    white = (1.0, 1.0, 1.0)
    body = blend_over_rgb(body, ice_blue, np.clip(dome_spot * 0.42 * spec_strength, 0.0, 0.60))
    body = blend_over_rgb(body, white, np.clip((glint_left * 0.90 + glint_right * 0.48) * spec_strength, 0.0, 0.90))
    body = blend_over_rgb(body, white, np.clip((glint_leaf * 0.72 + leaf_glow * 0.22) * leaf_spec_strength, 0.0, 0.82))

    # Crisp thin dark edge framing for 1x legibility against bright white pinstriped bars.
    body = blend_over_rgb(body, hex_f(rim_color), edge_bevel * 0.28)

    # Soft bottom drop shadow beneath the silhouette.
    sh_mask = blur_mask(shift_mask(mask, 0.0, shadow_dy_px), shadow_blur) * shadow_alpha
    sh_rgb = np.broadcast_to(np.asarray(hex_f(shadow_color), dtype=np.float32)[None, None, :], body.shape).copy()

    out_rgb, out_a = composite_rgba(body, mask, sh_rgb, sh_mask)
    rgba = np.dstack([out_rgb, out_a])
    return Image.fromarray(np.clip(rgba * 255.0 + 0.5, 0, 255).astype(np.uint8), mode="RGBA")


def render_snow_leopard_logo(mask: np.ndarray, bbox: tuple[int, int, int, int]) -> Image.Image:
    """Glossy 3D dark graphite/black glass Apple with curved silver-grey lens reflection."""
    u, v = normalized_coords(bbox)
    inner_tight = blur_mask(mask, 3.0)
    inner_soft = blur_mask(mask, 8.0)
    edge_bevel = np.clip((1.0 - inner_tight) * 1.1, 0.0, 1.0)

    # Deep obsidian lower body base.
    lower_body = lerp_rgb(hex_f("#18191c"), hex_f("#040406"), smoothstep(0.45, 0.88, v))

    # Subtle bottom glass bounce inside the lower curve.
    bot_bounce = np.exp(-(((u - 0.50) / 0.34) ** 2 + ((v - 0.90) / 0.14) ** 2)) * smoothstep(0.25, 0.85, inner_soft)
    lower_body = blend_over_rgb(lower_body, hex_f("#3c3e44"), bot_bounce * 0.52)

    # Iconic Snow Leopard curved upper lens reflection across the top ~46% + leaf.
    # Slight upward bow matching the classic Apple glossy reflection horizon.
    horizon_v = 0.51 + 0.07 * ((u - 0.52) ** 2)
    upper_lens = 1.0 - smoothstep(horizon_v - 0.025, horizon_v + 0.025, v)

    upper_grad = lerp_rgb(hex_f("#9e9fa4"), hex_f("#4e5055"), smoothstep(0.05, 0.50, v))
    # Bright specular highlight arc across upper-left lobe and leaf.
    spec_lobe = np.exp(-(((u - 0.31) / 0.22) ** 2 + ((v - 0.36) / 0.11) ** 2))
    spec_right = np.exp(-(((u - 0.68) / 0.18) ** 2 + ((v - 0.36) / 0.10) ** 2))
    spec_leaf = np.exp(-(((u - 0.57) / 0.14) ** 2 + ((v - 0.08) / 0.09) ** 2))
    upper_grad = blend_over_rgb(upper_grad, hex_f("#d4d6db"), np.clip(spec_lobe * 0.68 + spec_right * 0.36 + spec_leaf * 0.62, 0.0, 0.78))

    body = blend_over_rgb(lower_body, upper_grad, upper_lens)

    # Thin crisp dark inner outline for contrast on glossy grey menu bar.
    body = blend_over_rgb(body, hex_f("#09090b"), edge_bevel * 0.48)

    # Crisp white bottom emboss highlight (classic OS X engraved menu bar icon look).
    emboss_mask = blur_mask(shift_mask(mask, 0.0, 6.2), 1.6) * 0.62
    emboss_rgb = np.ones_like(body)

    out_rgb, out_a = composite_rgba(body, mask, emboss_rgb, emboss_mask)
    rgba = np.dstack([out_rgb, out_a])
    return Image.fromarray(np.clip(rgba * 255.0 + 0.5, 0, 255).astype(np.uint8), mode="RGBA")


def render_mountain_lion_logo(mask: np.ndarray, bbox: tuple[int, int, int, int]) -> Image.Image:
    """Sleek dark obsidian metallic Apple with smooth vertical sheen and subtle emboss."""
    u, v = normalized_coords(bbox)
    inner_tight = blur_mask(mask, 2.8)
    edge_bevel = np.clip((1.0 - inner_tight) * 1.1, 0.0, 1.0)

    # Smooth continuous vertical metallic gradient (no sharp Snow Leopard lens horizon).
    top_mid = lerp_rgb(hex_f("#56585e"), hex_f("#1f2024"), smoothstep(0.02, 0.52, v))
    body = lerp_rgb(top_mid, hex_f("#050507"), smoothstep(0.45, 0.94, v))

    # Very subtle top-curve sheen across upper shoulders and leaf.
    sheen_left = np.exp(-(((u - 0.32) / 0.24) ** 2 + ((v - 0.32) / 0.14) ** 2))
    sheen_right = np.exp(-(((u - 0.67) / 0.20) ** 2 + ((v - 0.32) / 0.12) ** 2))
    sheen_leaf = np.exp(-(((u - 0.58) / 0.15) ** 2 + ((v - 0.08) / 0.10) ** 2))
    body = blend_over_rgb(body, hex_f("#7a7d84"), np.clip(sheen_left * 0.42 + sheen_right * 0.24 + sheen_leaf * 0.45, 0.0, 0.50))

    # Slight crisp rim sharpening.
    body = blend_over_rgb(body, hex_f("#08080a"), edge_bevel * 0.38)

    # Subtle white bottom emboss underneath the silhouette.
    emboss_mask = blur_mask(shift_mask(mask, 0.0, 6.2), 1.8) * 0.50
    emboss_rgb = np.ones_like(body)

    out_rgb, out_a = composite_rgba(body, mask, emboss_rgb, emboss_mask)
    rgba = np.dstack([out_rgb, out_a])
    return Image.fromarray(np.clip(rgba * 255.0 + 0.5, 0, 255).astype(np.uint8), mode="RGBA")


def render_highlighted_logo(mask: np.ndarray) -> Image.Image:
    """Crisp white silhouette with soft shadow for legibility on the blue menu highlight."""
    fg_rgb = np.ones((H_SS, W_SS, 3), dtype=np.float32)
    sh_mask = blur_mask(shift_mask(mask, 0.0, 4.0), 3.2) * 0.28
    sh_rgb = np.zeros_like(fg_rgb)
    out_rgb, out_a = composite_rgba(fg_rgb, mask, sh_rgb, sh_mask)
    rgba = np.dstack([out_rgb, out_a])
    return Image.fromarray(np.clip(rgba * 255.0 + 0.5, 0, 255).astype(np.uint8), mode="RGBA")


def render_theme_logo(theme: str, mask: np.ndarray, bbox: tuple[int, int, int, int]) -> Image.Image:
    if theme == "cheetah":
        return render_aqua_logo(
            mask,
            bbox,
            top_color="#1255d6",
            mid_color="#0530a8",
            bot_color="#0d52db",
            rim_color="#062888",
            caustic_color="#2a94ff",
            caustic_peak="#74d0ff",
            caustic_strength=0.92,
            caustic_center_v=0.77,
            caustic_ry=0.19,
            spec_strength=1.00,
            leaf_spec_strength=0.95,
            shadow_color="#001240",
            shadow_alpha=0.34,
            shadow_dy_px=7.0,
            shadow_blur=4.8,
            rim_strength=0.68,
        )
    if theme == "tiger":
        return render_aqua_logo(
            mask,
            bbox,
            top_color="#1266f2",
            mid_color="#0750e8",
            bot_color="#1c74fa",
            rim_color="#0b46c4",
            caustic_color="#38aaff",
            caustic_peak="#84dcff",
            caustic_strength=0.98,
            caustic_center_v=0.73,
            caustic_ry=0.22,
            spec_strength=0.94,
            leaf_spec_strength=0.88,
            shadow_color="#00236e",
            shadow_alpha=0.14,
            shadow_dy_px=5.5,
            shadow_blur=4.0,
            rim_strength=0.48,
        )
    if theme == "snow-leopard":
        return render_snow_leopard_logo(mask, bbox)
    if theme == "mountain-lion":
        return render_mountain_lion_logo(mask, bbox)
    raise ValueError(f"Unknown theme: {theme}")


def make_gradient_bar(width: int, height: int, stops: list[tuple[float, str]]) -> Image.Image:
    ys = np.linspace(0.0, 1.0, height, dtype=np.float32)
    rgb = np.zeros((height, 3), dtype=np.float32)
    for idx in range(len(stops) - 1):
        p0, c0 = stops[idx]
        p1, c1 = stops[idx + 1]
        mask = (ys >= p0) & (ys <= p1)
        t = (ys[mask] - p0) / max(1e-6, p1 - p0)
        a = np.asarray(hex_f(c0), dtype=np.float32)
        b = np.asarray(hex_f(c1), dtype=np.float32)
        rgb[mask] = a * (1.0 - t[:, None]) + b * t[:, None]
    arr = np.broadcast_to(rgb[:, None, :], (height, width, 3))
    alpha = np.full((height, width, 1), 255, dtype=np.uint8)
    out = np.concatenate([np.clip(arr * 255.0 + 0.5, 0, 255).astype(np.uint8), alpha], axis=2)
    return Image.fromarray(out, mode="RGBA")


def find_font(pattern: str, size: int) -> ImageFont.FreeTypeFont | ImageFont.ImageFont:
    try:
        out = subprocess.check_output(["fc-match", "-f", "%{file}", pattern], text=True).strip()
        if out and Path(out).is_file():
            return ImageFont.truetype(out, size)
    except Exception:
        pass
    return ImageFont.load_default()


def render_preview(
    preview_path: Path,
    repo_root: Path,
    rendered_2x: dict[str, tuple[Image.Image, Image.Image]],
) -> None:
    """Renders era menu bar mockups at @2x plus 4x zoomed normal/highlighted swatches."""
    bar_w, bar_h = 760, 44
    row_h = 92
    swatch_section_h = 280
    total_w = 820
    total_h = 56 + len(RETRO_THEMES) * row_h + swatch_section_h

    canvas = Image.new("RGBA", (total_w, total_h), (28, 30, 34, 255))
    draw = ImageDraw.Draw(canvas)

    title_font = find_font("Noto Sans:bold", 20)
    label_font = find_font("Noto Sans:bold", 14)
    small_font = find_font("Noto Sans:regular", 12)
    menu_bold = find_font("Noto Sans:bold", 26)
    menu_reg = find_font("Noto Sans:regular", 26)

    draw.text((28, 16), "Retro Apple Menu Bar Logos — Preview (2x Menu Bars + 3x Zoom)", fill=(240, 242, 246, 255), font=title_font)

    bar_specs = {
        "cheetah": {
            "label": "Cheetah (10.0) — Deep Aqua + Pinstripe",
            "stops": [(0.0, "#fefefe"), (1.0, "#e8e8e8")],
            "sep": "#8a8a8a",
            "pinstripe": True,
            "bg_under": "#345996",
        },
        "tiger": {
            "label": "Tiger (10.4) & Tiger Brushed Metal — Bright Aqua",
            "stops": [(0.0, "#ffffff"), (0.48, "#f1f1f1"), (0.52, "#e4e4e4"), (1.0, "#f2f2f2")],
            "sep": "#8f8f8f",
            "pinstripe": False,
            "bg_under": "#2a69b0",
        },
        "snow-leopard": {
            "label": "Snow Leopard (10.6) — Glossy Graphite Glass",
            "stops": [(0.0, "#eceef2"), (1.0, "#d1d4da")],
            "sep": "#4a4b4f",
            "pinstripe": False,
            "bg_under": "#3d2f52",
        },
        "mountain-lion": {
            "label": "Mountain Lion (10.8) — Sleek Obsidian Metallic",
            "stops": [(0.0, "#eef0f3"), (1.0, "#cecfd4")],
            "sep": "#4c4d52",
            "pinstripe": False,
            "bg_under": "#162440",
        },
    }

    y = 56
    for theme in RETRO_THEMES:
        spec = bar_specs[theme]
        norm_2x, hl_2x = rendered_2x[theme]
        draw.text((28, y), spec["label"], fill=(210, 214, 222, 255), font=label_font)

        # Strip backdrop representing desktop wallpaper right below menu bar.
        bar_y = y + 22
        draw.rectangle((28, bar_y, 28 + bar_w, bar_y + bar_h + 16), fill=tuple(int(spec["bg_under"][i:i+2], 16) for i in (1, 3, 5)) + (255,))

        # Normal menu bar on left (width 470) + Highlighted section on right (width 290).
        bar = make_gradient_bar(bar_w, bar_h - 2, spec["stops"])
        if spec["pinstripe"]:
            pin_path = repo_root / "data" / "themes" / "cheetah" / "images" / "panel-pinstripe@2x.png"
            if pin_path.is_file():
                pin = Image.open(pin_path).convert("RGBA")
                pw, ph = pin.size
                tile = Image.new("RGBA", bar.size, (0, 0, 0, 0))
                for tx in range(0, bar.width, pw):
                    for ty in range(0, bar.height, ph):
                        tile.paste(pin, (tx, ty))
                t_arr = np.asarray(tile, dtype=np.float32)
                t_arr[..., 3] *= 0.65
                bar = Image.alpha_composite(bar, Image.fromarray(t_arr.astype(np.uint8), mode="RGBA"))

        sep_rgb = tuple(int(spec["sep"][i:i+2], 16) for i in (1, 3, 5)) + (255,)
        bar_draw = ImageDraw.Draw(bar)

        # Normal left side: Apple logo + Finder File Edit View.
        lx = 20
        ly = (bar_h - 2 - norm_2x.height) // 2
        bar.alpha_composite(norm_2x, (lx, ly))
        tx = lx + norm_2x.width + 20
        bar_draw.text((tx, 6), "Finder", fill=(0, 0, 0, 255), font=menu_bold)
        tx += int(bar_draw.textlength("Finder", font=menu_bold)) + 24
        for word in ("File", "Edit", "View", "Go"):
            bar_draw.text((tx, 6), word, fill=(0, 0, 0, 255), font=menu_reg)
            tx += int(bar_draw.textlength(word, font=menu_reg)) + 24

        # Divider.
        bar_draw.line((490, 0, 490, bar.height), fill=(90, 90, 95, 160), width=2)

        # Highlighted state preview on right.
        hl_path = repo_root / "data" / "themes" / theme / "images" / "menu-highlight@2x.png"
        if hl_path.is_file():
            hl_img = Image.open(hl_path).convert("RGBA").resize((62, bar.height), Image.Resampling.BILINEAR)
            bar.alpha_composite(hl_img, (506, 0))
        bar.alpha_composite(hl_2x, (506 + (62 - hl_2x.width) // 2, ly))
        bar_draw.text((584, 6), "Finder", fill=(0, 0, 0, 255), font=menu_bold)
        bar_draw.text((682, 12), "highlighted", fill=(80, 82, 88, 255), font=small_font)

        canvas.alpha_composite(bar, (28, bar_y))
        draw.rectangle((28, bar_y + bar_h - 2, 28 + bar_w, bar_y + bar_h), fill=sep_rgb)
        y += row_h

    # 3x zoomed comparison gallery.
    gy = y + 10
    draw.text((28, gy), "3x Zoomed Inspection (Normal) & Highlighted Preview", fill=(240, 242, 246, 255), font=label_font)
    gy += 28
    cell_w = 186
    for i, theme in enumerate(RETRO_THEMES):
        norm_2x, hl_2x = rendered_2x[theme]
        cx = 28 + i * (cell_w + 10)
        # Light card for normal icon.
        draw.rounded_rectangle((cx, gy, cx + cell_w, gy + 190), radius=8, fill=(238, 239, 242, 255))
        # Blue bottom strip for highlighted icon.
        draw.rounded_rectangle((cx, gy + 126, cx + cell_w, gy + 190), radius=8, fill=(32, 108, 224, 255))
        draw.rectangle((cx, gy + 126, cx + cell_w, gy + 138), fill=(32, 108, 224, 255))

        n_zoom = norm_2x.resize((norm_2x.width * 3, norm_2x.height * 3), Image.Resampling.NEAREST)
        canvas.alpha_composite(n_zoom, (cx + (cell_w - n_zoom.width) // 2, gy + 4))

        h_zoom = hl_2x.resize((int(hl_2x.width * 1.45), int(hl_2x.height * 1.45)), Image.Resampling.NEAREST)
        canvas.alpha_composite(h_zoom, (cx + (cell_w - h_zoom.width) // 2, gy + 129))

        draw.text((cx + 10, gy + 196), theme, fill=(220, 224, 232, 255), font=label_font)

    preview_path.parent.mkdir(parents=True, exist_ok=True)
    canvas.convert("RGB").save(preview_path, "PNG")


def clean_overrides(out_dir: Path) -> None:
    removed = 0
    for theme in RETRO_THEMES:
        img_dir = out_dir / theme / "images"
        for filename in OUTPUT_FILENAMES:
            target = img_dir / filename
            if target.exists() or target.is_symlink():
                target.unlink()
                removed += 1
        # Remove empty directories left behind.
        for folder in (img_dir, out_dir / theme):
            if folder.is_dir():
                try:
                    folder.rmdir()
                except OSError:
                    pass
    print(f"Removed {removed} generated logo file(s) from {out_dir}")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--source-mask",
        type=Path,
        default=default_source_mask(),
        help="Path to locally imported Mojave panel-logo@2x.png silhouette source",
    )
    parser.add_argument(
        "--out-dir",
        type=Path,
        default=default_out_dir(),
        help="Directory for per-theme asset overrides (default: ~/.local/share/mavernix/theme-overrides)",
    )
    parser.add_argument(
        "--preview",
        type=Path,
        default=None,
        help="Optional path to save a composite menu bar preview PNG",
    )
    parser.add_argument(
        "--clean",
        action="store_true",
        help="Remove generated panel-logo*.png files from retro theme-overrides",
    )
    args = parser.parse_args()

    if args.clean:
        clean_overrides(args.out_dir)
        return 0

    if not args.source_mask.is_file():
        print(
            f"error: silhouette source not found: {args.source_mask}\n"
            "Run the Mavernix Theme Installer first to import a local Mojave theme, "
            "or pass --source-mask PATH.",
            file=sys.stderr,
        )
        return 1

    mask, bbox = load_silhouette_mask(args.source_mask)
    hl_ss = render_highlighted_logo(mask)
    hl_2x = hl_ss.resize((W1X * SCALE_2X, H1X * SCALE_2X), Image.Resampling.LANCZOS)
    hl_1x = hl_ss.resize((W1X, H1X), Image.Resampling.LANCZOS)

    rendered_2x: dict[str, tuple[Image.Image, Image.Image]] = {}
    for theme in RETRO_THEMES:
        norm_ss = render_theme_logo(theme, mask, bbox)
        norm_2x = norm_ss.resize((W1X * SCALE_2X, H1X * SCALE_2X), Image.Resampling.LANCZOS)
        norm_1x = norm_ss.resize((W1X, H1X), Image.Resampling.LANCZOS)
        rendered_2x[theme] = (norm_2x, hl_2x)

        dest = args.out_dir / theme / "images"
        dest.mkdir(parents=True, exist_ok=True)
        norm_1x.save(dest / "panel-logo.png", "PNG")
        norm_2x.save(dest / "panel-logo@2x.png", "PNG")
        hl_1x.save(dest / "panel-logo-highlighted.png", "PNG")
        hl_2x.save(dest / "panel-logo-highlighted@2x.png", "PNG")
        print(f"wrote {dest}/panel-logo{{,-highlighted}}{{,@2x}}.png ({W1X}x{H1X} / {W1X*2}x{H1X*2})")

    if args.preview is not None:
        repo_root = Path(__file__).resolve().parent.parent
        render_preview(args.preview, repo_root, rendered_2x)
        print(f"wrote preview: {args.preview}")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
