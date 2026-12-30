#!/usr/bin/env python3
"""Generate clean-room HiDPI (1x + @2x) PNG assets and SVG wallpapers for the
four flagship retro OS X themes: cheetah, tiger, snow-leopard, mountain-lion.

All raster assets are supersampled at 4x and Lanczos-downsampled to @2x and 1x
so every `foo.png` / `foo@2x.png` pair has exact 2x dimensions and crisp edges.
"""

from __future__ import annotations

import math
import random
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter, ImageFont

REPO_ROOT = Path(__file__).resolve().parent.parent
THEMES_DIR = REPO_ROOT / "data" / "themes"
SUPERSAMPLE = 4


def save_pair(path_1x: Path, img_4x: Image.Image, w1: int, h1: int) -> None:
    """Save exact 1x and @2x PNGs from a 4x supersampled RGBA image."""
    path_1x.parent.mkdir(parents=True, exist_ok=True)
    img_2x = img_4x.resize((w1 * 2, h1 * 2), Image.Resampling.LANCZOS)
    img_1x = img_4x.resize((w1, h1), Image.Resampling.LANCZOS)
    img_1x.save(path_1x, optimize=True)
    path_2x = path_1x.with_name(f"{path_1x.stem}@2x{path_1x.suffix}")
    img_2x.save(path_2x, optimize=True)


def lerp(a: float, b: float, t: float) -> float:
    return a + (b - a) * t


def lerp_rgba(c1: tuple[int, ...], c2: tuple[int, ...], t: float) -> tuple[int, int, int, int]:
    t = max(0.0, min(1.0, t))
    a1 = c1[3] if len(c1) > 3 else 255
    a2 = c2[3] if len(c2) > 3 else 255
    return (
        int(round(lerp(c1[0], c2[0], t))),
        int(round(lerp(c1[1], c2[1], t))),
        int(round(lerp(c1[2], c2[2], t))),
        int(round(lerp(a1, a2, t))),
    )


def sample_gradient(stops: list[tuple[float, tuple[int, ...]]], t: float) -> tuple[int, int, int, int]:
    t = max(0.0, min(1.0, t))
    for i in range(len(stops) - 1):
        p0, c0 = stops[i]
        p1, c1 = stops[i + 1]
        if t <= p1:
            local = 0.0 if p1 == p0 else (t - p0) / (p1 - p0)
            return lerp_rgba(c0, c1, local)
    c = stops[-1][1]
    return (c[0], c[1], c[2], c[3] if len(c) > 3 else 255)


def make_vertical_gradient(w: int, h: int, stops: list[tuple[float, tuple[int, ...]]]) -> Image.Image:
    col = Image.new("RGBA", (1, h))
    px = col.load()
    for y in range(h):
        t = y / max(1, h - 1)
        px[0, y] = sample_gradient(stops, t)
    return col.resize((w, h), Image.Resampling.NEAREST)


def rounded_mask(w: int, h: int, radius: float, inset: float = 0.0) -> Image.Image:
    mask = Image.new("L", (w, h), 0)
    d = ImageDraw.Draw(mask)
    d.rounded_rectangle([inset, inset, w - 1 - inset, h - 1 - inset], radius=radius, fill=255)
    return mask


def draw_aqua_pill(
    w1: int,
    h1: int,
    radius1: float,
    stops: list[tuple[float, tuple[int, ...]]],
    border_rgba: tuple[int, int, int, int],
    gloss_alpha: int = 185,
    bottom_glow_rgba: tuple[int, int, int, int] | None = None,
    inner_border_rgba: tuple[int, int, int, int] | None = None,
    stripe: bool = False,
) -> Image.Image:
    s = SUPERSAMPLE
    w, h = w1 * s, h1 * s
    r = radius1 * s
    out = Image.new("RGBA", (w, h), (0, 0, 0, 0))

    # Outer border shape
    outer_mask = rounded_mask(w, h, r, inset=0.5 * s)
    border_layer = Image.new("RGBA", (w, h), border_rgba)
    out.paste(border_layer, (0, 0), outer_mask)

    # Inner body gradient
    inset = 1.0 * s
    inner_mask = rounded_mask(w, h, max(1.0, r - 0.8 * s), inset=inset)
    grad = make_vertical_gradient(w, h, stops)

    if stripe:
        stripe_layer = Image.new("RGBA", (w, h), (0, 0, 0, 0))
        sd = ImageDraw.Draw(stripe_layer)
        step = int(12 * s)
        for x in range(-h, w + h, step):
            sd.polygon(
                [(x, h), (x + step // 2, h), (x + step // 2 + h // 2, 0), (x + h // 2, 0)],
                fill=(255, 255, 255, 58),
            )
        grad = Image.alpha_composite(grad, stripe_layer)

    if bottom_glow_rgba is not None:
        glow = Image.new("RGBA", (w, h), (0, 0, 0, 0))
        gd = ImageDraw.Draw(glow)
        gd.ellipse(
            [w * 0.08, h * 0.56, w * 0.92, h * 1.18],
            fill=bottom_glow_rgba,
        )
        glow = glow.filter(ImageFilter.GaussianBlur(radius=1.8 * s))
        grad = Image.alpha_composite(grad, glow)

    # Upper Aqua specular glass sheen
    if gloss_alpha > 0:
        sheen = Image.new("RGBA", (w, h), (0, 0, 0, 0))
        sheen_h = int(h * 0.46)
        sheen_grad = make_vertical_gradient(
            w,
            sheen_h,
            [
                (0.0, (255, 255, 255, gloss_alpha)),
                (0.65, (255, 255, 255, int(gloss_alpha * 0.42))),
                (1.0, (255, 255, 255, 0)),
            ],
        )
        sheen_mask = rounded_mask(w, sheen_h, max(1.0, r - 1.5 * s), inset=1.5 * s)
        sheen.paste(sheen_grad, (0, int(1.0 * s)), sheen_mask)
        grad = Image.alpha_composite(grad, sheen)

    out.paste(grad, (0, 0), inner_mask)

    if inner_border_rgba is not None:
        ring = Image.new("RGBA", (w, h), (0, 0, 0, 0))
        rd = ImageDraw.Draw(ring)
        rd.rounded_rectangle(
            [inset + 0.5 * s, inset + 0.5 * s, w - 1 - inset - 0.5 * s, h - 1 - inset - 0.5 * s],
            radius=max(1.0, r - 1.2 * s),
            outline=inner_border_rgba,
            width=max(1, int(0.75 * s)),
        )
        out = Image.alpha_composite(out, ring)

    return out


def draw_traffic_light(
    size1: int,
    base_rgb: tuple[int, int, int],
    dark_rgb: tuple[int, int, int],
    glow_rgb: tuple[int, int, int],
    border_rgba: tuple[int, int, int, int],
    state: str,
    glyph: str,
    matte_factor: float = 0.0,
) -> Image.Image:
    s = SUPERSAMPLE
    n = size1 * s
    out = Image.new("RGBA", (n, n), (0, 0, 0, 0))

    if state in ("inactive", "disabled"):
        base_rgb = (214, 216, 220)
        dark_rgb = (168, 171, 176)
        glow_rgb = (242, 244, 246)
        border_rgba = (130, 134, 140, 215)
    elif state == "pressed":
        base_rgb = tuple(max(0, int(c * 0.78)) for c in base_rgb)
        dark_rgb = tuple(max(0, int(c * 0.65)) for c in dark_rgb)
        glow_rgb = tuple(max(0, int(c * 0.85)) for c in glow_rgb)

    cx = (n - 1) / 2.0
    cy = (n - 1) / 2.0
    rad = (n / 2.0) - 0.8 * s

    # Base circle mask
    sphere = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    px = sphere.load()
    for y in range(n):
        for x in range(n):
            dx = (x - cx) / rad
            dy = (y - cy) / rad
            d = math.hypot(dx, dy)
            if d > 1.02:
                continue
            # Vertical + radial lighting (dark crown, bright base caustic)
            v = (dy + 1.0) * 0.5
            r_mix = min(1.0, max(0.0, 0.55 * v + 0.45 * (1.0 - min(1.0, d))))
            c = lerp_rgba(dark_rgb, base_rgb, r_mix)
            # Bottom caustic glow
            caustic_dist = math.hypot(dx * 0.9, (dy - 0.52) * 1.4)
            if caustic_dist < 0.75:
                ct = (1.0 - caustic_dist / 0.75) ** 1.8 * lerp(0.72, 0.35, matte_factor)
                c = lerp_rgba(c, glow_rgb, ct)
            # Slight rim darkening
            if d > 0.78:
                rt = (d - 0.78) / 0.24
                c = lerp_rgba(c, dark_rgb, min(1.0, rt * 0.65))
            alpha = 255 if d <= 0.96 else int(max(0.0, min(1.0, (1.02 - d) / 0.06)) * 255)
            px[x, y] = (c[0], c[1], c[2], alpha)

    # Top glassy Aqua specular highlight
    spec_alpha = int(lerp(235, 165, matte_factor))
    if state in ("inactive", "disabled"):
        spec_alpha = 150
    elif state == "pressed":
        spec_alpha = int(spec_alpha * 0.65)
    spec = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    sd = ImageDraw.Draw(spec)
    sd.ellipse(
        [n * 0.22, n * 0.12, n * 0.78, n * 0.48],
        fill=(255, 255, 255, spec_alpha),
    )
    spec = spec.filter(ImageFilter.GaussianBlur(radius=0.55 * s))
    sphere = Image.alpha_composite(sphere, spec)

    # Soft inner dot for classic Aqua jewel center on hover
    if state in ("hover", "pressed"):
        gd = ImageDraw.Draw(sphere)
        gc = (56, 12, 10, 215) if glyph == "x" else ((68, 42, 4, 215) if glyph == "-" else (14, 58, 12, 215))
        lw = max(1, int(1.25 * s))
        span = n * 0.18
        if glyph == "x":
            gd.line([(cx - span, cy - span), (cx + span, cy + span)], fill=gc, width=lw)
            gd.line([(cx - span, cy + span), (cx + span, cy - span)], fill=gc, width=lw)
        elif glyph == "-":
            gd.line([(cx - span * 1.15, cy), (cx + span * 1.15, cy)], fill=gc, width=lw)
        elif glyph == "+":
            gd.line([(cx - span * 1.1, cy), (cx + span * 1.1, cy)], fill=gc, width=lw)
            gd.line([(cx, cy - span * 1.1), (cx, cy + span * 1.1)], fill=gc, width=lw)

    # Crisp rim ring
    od = ImageDraw.Draw(out)
    out = Image.alpha_composite(out, sphere)
    od = ImageDraw.Draw(out)
    od.ellipse(
        [0.65 * s, 0.65 * s, n - 1 - 0.65 * s, n - 1 - 0.65 * s],
        outline=border_rgba,
        width=max(1, int(0.8 * s)),
    )
    return out


def draw_checkbox(state: str, mode: str, accent_top: tuple[int, int, int], accent_bot: tuple[int, int, int], radius1: float) -> Image.Image:
    s = SUPERSAMPLE
    w1, h1 = 16, 16
    if mode in ("on", "mixed"):
        if state == "disabled":
            stops = [(0.0, (218, 224, 232)), (1.0, (192, 200, 212))]
            border = (148, 156, 168, 230)
            glow = (232, 238, 245, 160)
        elif state == "pressed":
            stops = [(0.0, tuple(int(c * 0.82) for c in accent_top)), (1.0, tuple(int(c * 0.82) for c in accent_bot))]
            border = (28, 72, 148, 255)
            glow = (120, 185, 255, 175)
        else:
            stops = [(0.0, accent_top), (0.55, lerp_rgba(accent_top, accent_bot, 0.55)[:3]), (1.0, accent_bot)]
            border = (34, 88, 178, 255)
            glow = (155, 218, 255, 185)
        img = draw_aqua_pill(w1, h1, radius1, stops, border, gloss_alpha=185, bottom_glow_rgba=glow)
    else:
        if state == "disabled":
            stops = [(0.0, (240, 240, 242)), (1.0, (228, 228, 232))]
            border = (176, 176, 182, 220)
        elif state == "pressed":
            stops = [(0.0, (208, 214, 224)), (1.0, (226, 230, 238))]
            border = (104, 118, 142, 255)
        else:
            stops = [(0.0, (238, 238, 240)), (0.5, (255, 255, 255)), (1.0, (242, 244, 248))]
            border = (128, 132, 140, 255)
        img = draw_aqua_pill(w1, h1, radius1, stops, border, gloss_alpha=100)

    d = ImageDraw.Draw(img)
    mark = (70, 74, 82, 200) if state == "disabled" else (24, 32, 48, 235)
    if mode == "on":
        # Crisp dark Aqua checkmark (or white on darker themes)
        mark = (96, 102, 112, 190) if state == "disabled" else (255, 255, 255, 245)
        pts = [(4.2 * s, 8.6 * s), (6.9 * s, 11.4 * s), (12.1 * s, 4.9 * s)]
        if state != "disabled":
            sh = [(p[0], p[1] + 0.55 * s) for p in pts]
            d.line(sh, fill=(14, 48, 108, 130), width=int(2.0 * s), joint="curve")
        d.line(pts, fill=mark, width=int(1.9 * s), joint="curve")
    elif mode == "mixed":
        mark = (96, 102, 112, 190) if state == "disabled" else (255, 255, 255, 245)
        d.line([(4.2 * s, 8.0 * s), (11.8 * s, 8.0 * s)], fill=mark, width=int(2.0 * s))
    return img


def draw_radio(state: str, mode: str, accent_top: tuple[int, int, int], accent_bot: tuple[int, int, int]) -> Image.Image:
    s = SUPERSAMPLE
    w1, h1 = 16, 16
    img = draw_checkbox(state, "on" if mode == "on" else "off", accent_top, accent_bot, radius1=8.0)
    if mode == "on":
        # Redraw sphere without checkmark, add centered glossy white/dark dot
        if state == "disabled":
            stops = [(0.0, (218, 224, 232)), (1.0, (192, 200, 212))]
            border = (148, 156, 168, 230)
            glow = (232, 238, 245, 160)
            dot_c = (108, 114, 124, 210)
        elif state == "pressed":
            stops = [(0.0, tuple(int(c * 0.82) for c in accent_top)), (1.0, tuple(int(c * 0.82) for c in accent_bot))]
            border = (28, 72, 148, 255)
            glow = (120, 185, 255, 175)
            dot_c = (255, 255, 255, 245)
        else:
            stops = [(0.0, accent_top), (0.55, lerp_rgba(accent_top, accent_bot, 0.55)[:3]), (1.0, accent_bot)]
            border = (34, 88, 178, 255)
            glow = (155, 218, 255, 185)
            dot_c = (255, 255, 255, 245)
        img = draw_aqua_pill(w1, h1, 8.0, stops, border, gloss_alpha=185, bottom_glow_rgba=glow)
        d = ImageDraw.Draw(img)
        if state != "disabled":
            d.ellipse([5.3 * s, 5.7 * s, 10.7 * s, 11.1 * s], fill=(12, 46, 106, 130))
        d.ellipse([5.3 * s, 5.3 * s, 10.7 * s, 10.7 * s], fill=dot_c)
    return img


def draw_popup_button(
    w1: int,
    h1: int,
    radius1: float,
    state: str,
    accent_top: tuple[int, int, int],
    accent_bot: tuple[int, int, int],
    cap_blue: bool,
) -> Image.Image:
    s = SUPERSAMPLE
    w, h = w1 * s, h1 * s
    if state == "disabled":
        stops = [(0.0, (242, 242, 244)), (1.0, (226, 226, 230))]
        border = (178, 178, 184, 230)
        gloss = 100
    elif state == "pressed":
        stops = [(0.0, (206, 214, 226)), (0.5, (224, 230, 238)), (1.0, (238, 242, 248))]
        border = (104, 118, 142, 255)
        gloss = 120
    else:
        stops = [(0.0, (254, 254, 255)), (0.48, (238, 239, 242)), (0.52, (228, 230, 235)), (1.0, (248, 249, 252))]
        border = (128, 132, 140, 255)
        gloss = 160

    img = draw_aqua_pill(w1, h1, radius1, stops, border, gloss_alpha=gloss)

    # Right cap for Aqua double-chevron arrows
    cap_w = 18 * s
    cap_x = w - cap_w
    if cap_blue and state != "disabled":
        cap_stops = (
            [(0.0, tuple(int(c * 0.85) for c in accent_top)), (1.0, tuple(int(c * 0.85) for c in accent_bot))]
            if state == "pressed"
            else [(0.0, accent_top), (0.5, lerp_rgba(accent_top, accent_bot, 0.5)[:3]), (1.0, accent_bot)]
        )
        cap_grad = make_vertical_gradient(w, h, cap_stops)
        # Apply Aqua sheen inside cap
        sheen_h = int(h * 0.45)
        sheen_grad = make_vertical_gradient(
            w,
            sheen_h,
            [(0.0, (255, 255, 255, 195)), (1.0, (255, 255, 255, 0))],
        )
        cap_grad.alpha_composite(sheen_grad, (0, int(1.0 * s)))
        mask = Image.new("L", (w, h), 0)
        base_mask = rounded_mask(w, h, max(1.0, (radius1 - 0.8) * s), inset=1.0 * s)
        md = ImageDraw.Draw(mask)
        md.rectangle([cap_x, 0, w, h], fill=255)
        # Intersect cap rectangle with inner rounded rect
        clipped = Image.new("L", (w, h), 0)
        clipped.paste(base_mask, (0, 0), mask)
        img.paste(cap_grad, (0, 0), clipped)
        d = ImageDraw.Draw(img)
        d.line([(cap_x, 1.0 * s), (cap_x, h - 1.5 * s)], fill=(38, 86, 168, 220), width=max(1, int(0.8 * s)))
        arrow_c = (255, 255, 255, 245)
    else:
        d = ImageDraw.Draw(img)
        d.line([(cap_x, 2.0 * s), (cap_x, h - 2.0 * s)], fill=(176, 178, 184, 150), width=max(1, int(0.8 * s)))
        arrow_c = (138, 142, 148, 210) if state == "disabled" else (46, 52, 62, 235)

    # Double chevron arrows centered in right cap
    ax = cap_x + cap_w * 0.5
    ay = h * 0.5
    aw = 2.8 * s
    ah = 2.2 * s
    lw = max(1, int(1.25 * s))
    d.line([(ax - aw, ay - 2.2 * s), (ax, ay - 2.2 * s - ah), (ax + aw, ay - 2.2 * s)], fill=arrow_c, width=lw, joint="curve")
    d.line([(ax - aw, ay + 2.2 * s), (ax, ay + 2.2 * s + ah), (ax + aw, ay + 2.2 * s)], fill=arrow_c, width=lw, joint="curve")
    return img


def draw_slider_thumb(state: str, accent_top: tuple[int, int, int], accent_bot: tuple[int, int, int], aqua_blue: bool) -> Image.Image:
    s = SUPERSAMPLE
    w1, h1 = 16, 16
    if state == "disabled":
        stops = [(0.0, (238, 238, 242)), (1.0, (218, 220, 226))]
        border = (172, 174, 180, 230)
        glow = None
    elif state == "pressed":
        if aqua_blue:
            stops = [(0.0, tuple(int(c * 0.85) for c in accent_top)), (1.0, tuple(int(c * 0.85) for c in accent_bot))]
            border = (32, 78, 156, 255)
            glow = (145, 208, 255, 190)
        else:
            stops = [(0.0, (206, 212, 222)), (1.0, (186, 194, 206))]
            border = (100, 108, 120, 255)
            glow = (255, 255, 255, 120)
    else:
        if aqua_blue:
            stops = [(0.0, accent_top), (0.55, lerp_rgba(accent_top, accent_bot, 0.55)[:3]), (1.0, accent_bot)]
            border = (34, 86, 172, 255)
            glow = (168, 224, 255, 200)
        else:
            stops = [(0.0, (255, 255, 255)), (0.5, (236, 238, 242)), (1.0, (214, 218, 224))]
            border = (118, 122, 130, 255)
            glow = (255, 255, 255, 180)
    return draw_aqua_pill(w1, h1, 8.0, stops, border, gloss_alpha=215, bottom_glow_rgba=glow)


def draw_pinstripe(w1: int, h1: int, line_rgb: tuple[int, int, int], alpha: int, spacing: int) -> Image.Image:
    s = SUPERSAMPLE
    img = Image.new("RGBA", (w1 * s, h1 * s), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    for y in range(0, h1 * s, spacing * s):
        d.rectangle([0, y, w1 * s - 1, y + max(1, s) - 1], fill=(*line_rgb, alpha))
    return img


def draw_brushed(w1: int, h1: int, seed: int) -> Image.Image:
    rng = random.Random(seed)
    w, h = w1 * 2, h1 * 2
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    px = img.load()
    for y in range(h):
        base = rng.randint(-18, 18)
        for x in range(w):
            v = base + rng.randint(-9, 9)
            if v >= 0:
                px[x, y] = (255, 255, 255, min(62, v * 2))
            else:
                px[x, y] = (32, 36, 42, min(58, (-v) * 2))
    img_2x = img
    img_1x = img.resize((w1, h1), Image.Resampling.LANCZOS)
    return img_1x, img_2x  # type: ignore[return-value]


def draw_linen(w1: int, h1: int, seed: int) -> tuple[Image.Image, Image.Image]:
    rng = random.Random(seed)
    w, h = w1 * 2, h1 * 2
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    px = img.load()
    for y in range(h):
        for x in range(w):
            weave = (1 if (x // 2 + y // 2) % 2 == 0 else -1) * 14
            streak = (1 if y % 4 == 0 else -1) * 6 + (1 if x % 5 == 0 else 0) * 5
            n = rng.randint(-8, 8) + weave + streak
            if n >= 0:
                px[x, y] = (255, 255, 255, min(54, n))
            else:
                px[x, y] = (0, 0, 0, min(68, -n))
    return img.resize((w1, h1), Image.Resampling.LANCZOS), img


def draw_panel_logo(color_rgba: tuple[int, int, int, int], highlight_rgba: tuple[int, int, int, int] | None = None) -> Image.Image:
    s = SUPERSAMPLE
    n = 18 * s
    img = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    cx = n * 0.5
    # Clean-room diamond-orb classic emblem (distinct from Apple's logo)
    pts = [
        (cx, n * 0.16),
        (n * 0.80, n * 0.50),
        (cx, n * 0.84),
        (n * 0.20, n * 0.50),
    ]
    d.polygon(pts, fill=color_rgba)
    if highlight_rgba is not None:
        # Subtle Aqua top gloss facet
        top_pts = [
            (cx, n * 0.20),
            (n * 0.72, n * 0.48),
            (cx, n * 0.52),
            (n * 0.28, n * 0.48),
        ]
        d.polygon(top_pts, fill=highlight_rgba)
    # Inner bright spark
    d.ellipse([cx - 1.3 * s, n * 0.42, cx + 1.3 * s, n * 0.58], fill=(255, 255, 255, 210))
    return img


def draw_triangle_indicator() -> Image.Image:
    s = SUPERSAMPLE
    w, h = 10 * s, 6 * s
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    # Subtle white halo for readability over dark wallpapers
    d.polygon([(0.5 * s, 5.4 * s), (5.0 * s, 0.5 * s), (9.5 * s, 5.4 * s)], fill=(255, 255, 255, 195))
    d.polygon([(1.6 * s, 5.0 * s), (5.0 * s, 1.3 * s), (8.4 * s, 5.0 * s)], fill=(22, 24, 28, 245))
    return img


def draw_orb_indicator(w1: int, h1: int, core_rgb: tuple[int, int, int], halo_rgb: tuple[int, int, int]) -> Image.Image:
    s = SUPERSAMPLE
    w, h = w1 * s, h1 * s
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    # Outer wide cyan/blue bloom
    d = ImageDraw.Draw(img)
    d.ellipse([w * 0.14, h * 0.08, w * 0.86, h * 0.92], fill=(*halo_rgb, 155))
    img = img.filter(ImageFilter.GaussianBlur(radius=w * 0.085))
    # Mid bright ring
    mid = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    md = ImageDraw.Draw(mid)
    md.ellipse([w * 0.30, h * 0.16, w * 0.70, h * 0.84], fill=(*halo_rgb, 230))
    mid = mid.filter(ImageFilter.GaussianBlur(radius=w * 0.032))
    img = Image.alpha_composite(img, mid)
    # Crisp luminous white core
    core = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    cd = ImageDraw.Draw(core)
    cd.ellipse([w * 0.39, h * 0.25, w * 0.61, h * 0.75], fill=(*core_rgb, 255))
    core = core.filter(ImageFilter.GaussianBlur(radius=w * 0.012))
    img = Image.alpha_composite(img, core)
    return img


def draw_slab_separator(color_rgba: tuple[int, int, int, int]) -> Image.Image:
    s = SUPERSAMPLE
    w, h = 16 * s, 48 * s
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    cx = w * 0.5
    # Classic perspective dotted glass divider on 3D slab shelf
    rows = [
        (0.08, 0.20, 1.0),
        (0.28, 0.42, 1.2),
        (0.50, 0.66, 1.45),
        (0.74, 0.92, 1.75),
    ]
    for y0, y1, half_w in rows:
        hw = half_w * s
        # Soft dark shadow right beside bright glass dash
        d.rectangle([cx + hw * 0.4, y0 * h, cx + hw * 1.4, y1 * h], fill=(0, 0, 0, 62))
        d.rectangle([cx - hw, y0 * h, cx + hw * 0.6, y1 * h], fill=color_rgba)
    img = img.filter(ImageFilter.GaussianBlur(radius=0.35 * s))
    return img


def generate_controls(
    out_dir: Path,
    btn_radius: float,
    accent_top: tuple[int, int, int],
    accent_mid: tuple[int, int, int],
    accent_bot: tuple[int, int, int],
    cap_blue: bool,
    candy_stripe: bool,
    aqua_slider_thumb: bool,
    gloss_scale: float = 1.0,
) -> None:
    cdir = out_dir / "images" / "controls"
    cdir.mkdir(parents=True, exist_ok=True)
    g = lambda a: int(round(a * gloss_scale))

    # Push buttons: 48x22, slice=[5, 11, 5, 11]
    save_pair(
        cdir / "button.png",
        draw_aqua_pill(
            48, 22, btn_radius,
            [(0.0, (254, 254, 255)), (0.48, (238, 239, 242)), (0.52, (226, 228, 233)), (1.0, (249, 250, 252))],
            (128, 132, 140, 255),
            gloss_alpha=g(175),
            bottom_glow_rgba=(255, 255, 255, 145),
        ),
        48, 22,
    )
    save_pair(
        cdir / "button-pressed.png",
        draw_aqua_pill(
            48, 22, btn_radius,
            [(0.0, (198, 210, 226)), (0.5, (218, 226, 238)), (1.0, (236, 242, 250))],
            (92, 112, 144, 255),
            gloss_alpha=g(125),
            bottom_glow_rgba=(208, 226, 250, 140),
        ),
        48, 22,
    )
    save_pair(
        cdir / "button-disabled.png",
        draw_aqua_pill(
            48, 22, btn_radius,
            [(0.0, (242, 242, 244)), (1.0, (230, 230, 234))],
            (182, 182, 188, 225),
            gloss_alpha=g(85),
        ),
        48, 22,
    )
    save_pair(
        cdir / "button-default.png",
        draw_aqua_pill(
            48, 22, btn_radius,
            [(0.0, accent_top), (0.48, accent_mid), (1.0, accent_bot)],
            (32, 82, 168, 255),
            gloss_alpha=g(210),
            bottom_glow_rgba=(164, 224, 255, 200),
        ),
        48, 22,
    )
    save_pair(
        cdir / "button-default-pressed.png",
        draw_aqua_pill(
            48, 22, btn_radius,
            [(0.0, tuple(int(c * 0.80) for c in accent_top)), (0.5, tuple(int(c * 0.80) for c in accent_mid)), (1.0, tuple(int(c * 0.84) for c in accent_bot))],
            (22, 62, 136, 255),
            gloss_alpha=g(155),
            bottom_glow_rgba=(132, 198, 255, 170),
        ),
        48, 22,
    )

    # Text field: 24x22, slice=[4, 4, 4, 4]
    save_pair(
        cdir / "text-field.png",
        draw_aqua_pill(
            24, 22, 2.0,
            [(0.0, (226, 228, 232)), (0.14, (250, 250, 252)), (1.0, (255, 255, 255))],
            (132, 136, 144, 255),
            gloss_alpha=0,
        ),
        24, 22,
    )
    save_pair(
        cdir / "text-field-disabled.png",
        draw_aqua_pill(
            24, 22, 2.0,
            [(0.0, (238, 238, 240)), (1.0, (244, 244, 246))],
            (182, 182, 188, 220),
            gloss_alpha=0,
        ),
        24, 22,
    )

    # Popup button: 44x22, slice=[5, 18, 5, 8]
    for state, fname in (("normal", "popup.png"), ("pressed", "popup-pressed.png"), ("disabled", "popup-disabled.png")):
        save_pair(cdir / fname, draw_popup_button(44, 22, min(btn_radius, 6.0), state, accent_top, accent_bot, cap_blue), 44, 22)

    # Tabs: 32x22, slice=[5, 6, 5, 6]
    tab_r = min(btn_radius, 5.0)
    save_pair(
        cdir / "tab.png",
        draw_aqua_pill(
            32, 22, tab_r,
            [(0.0, (250, 250, 252)), (0.5, (234, 236, 240)), (1.0, (226, 228, 232))],
            (138, 142, 150, 255),
            gloss_alpha=g(140),
        ),
        32, 22,
    )
    save_pair(
        cdir / "tab-pressed.png",
        draw_aqua_pill(
            32, 22, tab_r,
            [(0.0, (214, 220, 230)), (1.0, (228, 232, 238))],
            (110, 120, 138, 255),
            gloss_alpha=g(100),
        ),
        32, 22,
    )
    save_pair(
        cdir / "tab-selected.png",
        draw_aqua_pill(
            32, 22, tab_r,
            [(0.0, accent_top), (0.5, accent_mid), (1.0, accent_bot)],
            (32, 82, 168, 255),
            gloss_alpha=g(195),
            bottom_glow_rgba=(162, 220, 255, 185),
        ),
        32, 22,
    )
    save_pair(
        cdir / "tab-selected-pressed.png",
        draw_aqua_pill(
            32, 22, tab_r,
            [(0.0, tuple(int(c * 0.82) for c in accent_top)), (1.0, tuple(int(c * 0.82) for c in accent_bot))],
            (24, 66, 140, 255),
            gloss_alpha=g(140),
        ),
        32, 22,
    )
    save_pair(
        cdir / "tab-disabled.png",
        draw_aqua_pill(
            32, 22, tab_r,
            [(0.0, (240, 240, 242)), (1.0, (230, 230, 232))],
            (184, 184, 188, 220),
            gloss_alpha=g(75),
        ),
        32, 22,
    )
    save_pair(
        cdir / "tab-pane.png",
        draw_aqua_pill(
            20, 20, 4.0,
            [(0.0, (242, 242, 245)), (1.0, (234, 235, 238))],
            (172, 174, 180, 220),
            gloss_alpha=0,
        ),
        20, 20,
    )

    # Tool buttons: 26x22, slice=[4, 6, 4, 6]
    save_pair(
        cdir / "tool-button.png",
        draw_aqua_pill(
            26, 22, 4.5,
            [(0.0, (254, 254, 255)), (0.5, (236, 236, 238)), (1.0, (224, 224, 228))],
            (136, 138, 144, 235),
            gloss_alpha=g(130),
        ),
        26, 22,
    )
    save_pair(
        cdir / "tool-button-pressed.png",
        draw_aqua_pill(
            26, 22, 4.5,
            [(0.0, (194, 198, 206)), (0.5, (212, 216, 224)), (1.0, (224, 228, 234))],
            (96, 102, 112, 255),
            gloss_alpha=g(80),
        ),
        26, 22,
    )
    save_pair(
        cdir / "tool-button-disabled.png",
        draw_aqua_pill(
            26, 22, 4.5,
            [(0.0, (244, 244, 246)), (1.0, (234, 234, 236))],
            (184, 184, 188, 190),
            gloss_alpha=g(60),
        ),
        26, 22,
    )

    # Progress bar: track 20x12 slice=[2, 3, 2, 3], fill 24x8
    save_pair(
        cdir / "progress-track.png",
        draw_aqua_pill(
            20, 12, 5.5,
            [(0.0, (206, 208, 212)), (0.45, (234, 236, 240)), (1.0, (248, 248, 250))],
            (142, 146, 154, 255),
            gloss_alpha=0,
        ),
        20, 12,
    )
    save_pair(
        cdir / "progress-fill.png",
        draw_aqua_pill(
            24, 8, 3.5,
            [(0.0, accent_top), (0.48, accent_mid), (1.0, accent_bot)],
            (36, 92, 182, 255),
            gloss_alpha=g(210),
            bottom_glow_rgba=(175, 228, 255, 190),
            stripe=candy_stripe,
        ),
        24, 8,
    )

    # Slider: track 20x6 slice=[2, 3, 2, 3], thumb 16x16
    save_pair(
        cdir / "slider-track.png",
        draw_aqua_pill(
            20, 6, 3.0,
            [(0.0, (176, 180, 188)), (0.55, (216, 220, 226)), (1.0, (240, 242, 246))],
            (126, 130, 138, 240),
            gloss_alpha=0,
        ),
        20, 6,
    )
    for state, fname in (("normal", "slider-thumb.png"), ("pressed", "slider-thumb-pressed.png"), ("disabled", "slider-thumb-disabled.png")):
        save_pair(cdir / fname, draw_slider_thumb(state, accent_top, accent_bot, aqua_slider_thumb), 16, 16)

    # Checkbox & radio: 16x16
    cb_r = 3.2
    for mode in ("off", "on"):
        for state in ("normal", "pressed", "disabled"):
            suffix = "" if state == "normal" else f"-{state}"
            save_pair(
                cdir / f"checkbox-{mode}{suffix}.png",
                draw_checkbox(state, mode, accent_top, accent_bot, cb_r),
                16, 16,
            )
            save_pair(
                cdir / f"radio-{mode}{suffix}.png",
                draw_radio(state, mode, accent_top, accent_bot),
                16, 16,
            )
    save_pair(
        cdir / "checkbox-mixed.png",
        draw_checkbox("normal", "mixed", accent_top, accent_bot, cb_r),
        16, 16,
    )


def generate_buttons(
    out_dir: Path,
    size1: int,
    matte_factor: float,
) -> None:
    bdir = out_dir / "images" / "buttons"
    bdir.mkdir(parents=True, exist_ok=True)
    specs = {
        "close": ((255, 114, 102), (186, 36, 26), (255, 188, 172), (146, 28, 22, 235), "x"),
        "minimize": ((255, 208, 72), (192, 118, 14), (255, 242, 166), (154, 96, 12, 235), "-"),
        "maximize": ((98, 224, 92), (34, 134, 28), (188, 255, 174), (28, 106, 24, 235), "+"),
    }
    for name, (base, dark, glow, border, glyph) in specs.items():
        states = ("normal", "hover", "pressed", "inactive")
        if name == "maximize":
            states = ("normal", "hover", "pressed", "inactive", "disabled")
        for st in states:
            save_pair(
                bdir / f"{name}-{st}.png",
                draw_traffic_light(size1, base, dark, glow, border, st, glyph, matte_factor),
                size1, size1,
            )


def generate_menu_highlight(out_dir: Path, top_rgb: tuple[int, int, int], mid_rgb: tuple[int, int, int], bot_rgb: tuple[int, int, int], gloss: int) -> None:
    img = make_vertical_gradient(
        16 * SUPERSAMPLE,
        22 * SUPERSAMPLE,
        [(0.0, top_rgb), (0.48, mid_rgb), (1.0, bot_rgb)],
    )
    if gloss > 0:
        sh = make_vertical_gradient(
            16 * SUPERSAMPLE,
            10 * SUPERSAMPLE,
            [(0.0, (255, 255, 255, gloss)), (1.0, (255, 255, 255, 0))],
        )
        img.alpha_composite(sh, (0, 0))
    save_pair(out_dir / "images" / "menu-highlight.png", img, 16, 22)


def write_svg(path: Path, content: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(content.strip() + "\n", encoding="utf-8")


def starfield_svg(seed: int, count: int, opacity_max: float = 0.85) -> str:
    rng = random.Random(seed)
    stars = []
    for _ in range(count):
        x = rng.randint(10, 1910)
        y = rng.randint(10, 1070)
        r = round(rng.uniform(0.55, 1.85), 2)
        op = round(rng.uniform(0.18, opacity_max), 2)
        c = rng.choice(["#ffffff", "#dce8ff", "#ffe9d6", "#d8f4ff"])
        stars.append(f'<circle cx="{x}" cy="{y}" r="{r}" fill="{c}" opacity="{op}"/>')
    return "\n    ".join(stars)


def load_bold_font(px_size: int) -> ImageFont.FreeTypeFont | ImageFont.ImageFont:
    for candidate in (
        "/usr/share/fonts/noto/NotoSans-Bold.ttf",
        "/usr/share/fonts/liberation/LiberationSans-Bold.ttf",
        "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf",
    ):
        if Path(candidate).is_file():
            return ImageFont.truetype(candidate, px_size)
    return ImageFont.load_default()


def draw_about_emblem(style: str) -> Image.Image:
    """Render a 214x118 (4x supersampled) clean-room 3D crest + 'Mavernix X' wordmark."""
    s = SUPERSAMPLE
    w1, h1 = 214, 118
    w, h = w1 * s, h1 * s
    out = Image.new("RGBA", (w, h), (0, 0, 0, 0))

    palettes = {
        "cheetah": {
            "stops": [(0.0, (148, 224, 255)), (0.35, (38, 134, 242)), (0.78, (12, 74, 182)), (1.0, (34, 128, 232))],
            "rim": (14, 62, 148, 235),
            "caustic": (152, 232, 255, 195),
            "spec_alpha": 225,
            "shadow": (6, 36, 98, 92),
        },
        "tiger": {
            "stops": [(0.0, (248, 251, 255)), (0.32, (192, 210, 230)), (0.72, (112, 132, 158)), (1.0, (176, 196, 218))],
            "rim": (78, 96, 118, 225),
            "caustic": (218, 236, 255, 185),
            "spec_alpha": 215,
            "shadow": (0, 0, 0, 72),
        },
        "snow-leopard": {
            "stops": [(0.0, (255, 255, 255)), (0.28, (226, 230, 236)), (0.68, (132, 138, 148)), (1.0, (216, 220, 228))],
            "rim": (110, 116, 126, 220),
            "caustic": (255, 255, 255, 190),
            "spec_alpha": 238,
            "shadow": (0, 0, 0, 68),
        },
        "mountain-lion": {
            "stops": [(0.0, (248, 250, 252)), (0.34, (206, 212, 220)), (0.76, (124, 130, 140)), (1.0, (198, 204, 214))],
            "rim": (106, 112, 122, 215),
            "caustic": (244, 248, 252, 165),
            "spec_alpha": 195,
            "shadow": (0, 0, 0, 62),
        },
    }
    pal = palettes[style]

    cx = w * 0.5
    crest_cy = 39 * s
    crest_r = 28 * s

    def crest_mask(dy_off: float = 0.0) -> Image.Image:
        m = Image.new("L", (w, h), 0)
        md = ImageDraw.Draw(m)
        cy = crest_cy + dy_off
        outer = [
            (cx, cy - crest_r),
            (cx + crest_r * 0.94, cy - crest_r * 0.14),
            (cx + crest_r * 0.62, cy + crest_r * 0.92),
            (cx, cy + crest_r * 0.72),
            (cx - crest_r * 0.62, cy + crest_r * 0.92),
            (cx - crest_r * 0.94, cy - crest_r * 0.14),
        ]
        md.polygon(outer, fill=255)
        m = m.filter(ImageFilter.GaussianBlur(radius=3.2 * s))
        return m.point(lambda p: 255 if p > 128 else 0)

    shadow_m = crest_mask(dy_off=2.6 * s).filter(ImageFilter.GaussianBlur(radius=3.8 * s))
    shadow_layer = Image.new("RGBA", (w, h), pal["shadow"])
    out.paste(shadow_layer, (0, 0), shadow_m)

    mask = crest_mask()
    body = make_vertical_gradient(w, h, pal["stops"])

    caustic = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    cd = ImageDraw.Draw(caustic)
    cd.ellipse([cx - crest_r * 0.72, crest_cy + crest_r * 0.18, cx + crest_r * 0.72, crest_cy + crest_r * 1.15], fill=pal["caustic"])
    caustic = caustic.filter(ImageFilter.GaussianBlur(radius=4.5 * s))
    body = Image.alpha_composite(body, caustic)

    spec = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    sd = ImageDraw.Draw(spec)
    sd.ellipse([cx - crest_r * 1.15, crest_cy - crest_r * 1.25, cx + crest_r * 0.55, crest_cy + crest_r * 0.08], fill=(255, 255, 255, pal["spec_alpha"]))
    spec = spec.filter(ImageFilter.GaussianBlur(radius=2.2 * s))
    body = Image.alpha_composite(body, spec)

    facet = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    fd = ImageDraw.Draw(facet)
    fd.polygon(
        [
            (cx, crest_cy - crest_r * 0.58),
            (cx + crest_r * 0.42, crest_cy - crest_r * 0.02),
            (cx, crest_cy + crest_r * 0.42),
            (cx - crest_r * 0.42, crest_cy - crest_r * 0.02),
        ],
        fill=(255, 255, 255, 92 if style == "cheetah" else 76),
    )
    facet = facet.filter(ImageFilter.GaussianBlur(radius=1.0 * s))
    body = Image.alpha_composite(body, facet)

    out.paste(body, (0, 0), mask)

    edge_outer = mask.filter(ImageFilter.MaxFilter(3))
    edge_inner = mask.filter(ImageFilter.MinFilter(3))
    ring_mask = Image.new("L", (w, h), 0)
    op, ip, rp = edge_outer.load(), edge_inner.load(), ring_mask.load()
    for y in range(h):
        for x in range(w):
            v = op[x, y] - ip[x, y]
            if v > 0:
                rp[x, y] = min(255, v)
    rim_layer = Image.new("RGBA", (w, h), pal["rim"])
    out.paste(rim_layer, (0, 0), ring_mask)

    font = load_bold_font(23 * s)
    text = "Mavernix X"
    td = ImageDraw.Draw(out)
    bbox = td.textbbox((0, 0), text, font=font)
    tw = bbox[2] - bbox[0]
    tx = (w - tw) / 2.0 - bbox[0]
    ty = 81 * s - bbox[1]
    td.text((tx, ty + 1.0 * s), text, font=font, fill=(255, 255, 255, 190))
    td.text((tx, ty), text, font=font, fill=(22, 24, 28, 255))
    return out


def build_cheetah() -> None:
    d = THEMES_DIR / "cheetah"
    generate_controls(
        d,
        btn_radius=10.5,
        accent_top=(118, 186, 255),
        accent_mid=(42, 126, 240),
        accent_bot=(26, 98, 212),
        cap_blue=True,
        candy_stripe=True,
        aqua_slider_thumb=True,
        gloss_scale=1.0,
    )
    generate_buttons(d, size1=14, matte_factor=0.0)
    generate_menu_highlight(d, (108, 176, 255), (42, 122, 238), (24, 92, 206), gloss=115)
    save_pair(d / "images" / "pinstripe.png", draw_pinstripe(8, 4, (192, 204, 224), 92, 2), 8, 4)
    save_pair(d / "images" / "panel-pinstripe.png", draw_pinstripe(8, 4, (196, 206, 222), 72, 2), 8, 4)
    save_pair(d / "images" / "panel-logo.png", draw_panel_logo((28, 114, 232, 255), (156, 214, 255, 185)), 18, 18)
    save_pair(d / "images" / "panel-logo-highlighted.png", draw_panel_logo((255, 255, 255, 245)), 18, 18)
    save_pair(d / "images" / "dock-indicator.png", draw_triangle_indicator(), 10, 6)
    save_pair(d / "images" / "about.png", draw_about_emblem("cheetah"), 214, 118)
    write_svg(
        d / "images" / "wallpaper.svg",
        """<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1920 1080" width="1920" height="1080">
  <defs>
    <linearGradient id="bg" x1="0" y1="0" x2="1" y2="1">
      <stop offset="0%" stop-color="#093b88"/>
      <stop offset="48%" stop-color="#1472d4"/>
      <stop offset="100%" stop-color="#072e72"/>
    </linearGradient>
    <radialGradient id="glow1" cx="0.28" cy="0.32" r="0.62">
      <stop offset="0%" stop-color="#76d4ff" stop-opacity="0.72"/>
      <stop offset="55%" stop-color="#1c86ee" stop-opacity="0.28"/>
      <stop offset="100%" stop-color="#093b88" stop-opacity="0"/>
    </radialGradient>
    <radialGradient id="glow2" cx="0.78" cy="0.68" r="0.55">
      <stop offset="0%" stop-color="#9fe8ff" stop-opacity="0.58"/>
      <stop offset="60%" stop-color="#1565cc" stop-opacity="0.20"/>
      <stop offset="100%" stop-color="#072e72" stop-opacity="0"/>
    </radialGradient>
    <linearGradient id="silk1" x1="0" y1="0.2" x2="1" y2="0.8">
      <stop offset="0%" stop-color="#c4f1ff" stop-opacity="0.34"/>
      <stop offset="50%" stop-color="#3da2ff" stop-opacity="0.18"/>
      <stop offset="100%" stop-color="#084094" stop-opacity="0"/>
    </linearGradient>
    <linearGradient id="silk2" x1="0" y1="0.8" x2="1" y2="0.1">
      <stop offset="0%" stop-color="#093d8a" stop-opacity="0.25"/>
      <stop offset="45%" stop-color="#84e2ff" stop-opacity="0.30"/>
      <stop offset="100%" stop-color="#e2f8ff" stop-opacity="0.08"/>
    </linearGradient>
  </defs>
  <rect width="1920" height="1080" fill="url(#bg)"/>
  <rect width="1920" height="1080" fill="url(#glow1)"/>
  <rect width="1920" height="1080" fill="url(#glow2)"/>
  <path d="M-120,760 C340,420 760,960 1240,560 C1560,290 1760,360 2060,180 L2060,1180 L-120,1180 Z" fill="url(#silk1)"/>
  <path d="M-100,480 C380,180 860,640 1320,310 C1580,120 1820,160 2040,40 L2040,520 C1620,680 1240,940 780,720 C360,520 120,820 -100,900 Z" fill="url(#silk2)"/>
  <path d="M-80,920 C420,610 920,1040 1440,680 C1680,515 1840,540 2020,440" fill="none" stroke="#b8eeff" stroke-opacity="0.36" stroke-width="6"/>
  <path d="M-80,260 C340,460 720,110 1220,320 C1560,465 1760,260 2040,210" fill="none" stroke="#d8f6ff" stroke-opacity="0.28" stroke-width="4"/>
</svg>""",
    )


def build_tiger() -> None:
    d = THEMES_DIR / "tiger"
    generate_controls(
        d,
        btn_radius=10.5,
        accent_top=(112, 180, 255),
        accent_mid=(38, 118, 232),
        accent_bot=(24, 92, 204),
        cap_blue=True,
        candy_stripe=True,
        aqua_slider_thumb=True,
        gloss_scale=0.92,
    )
    generate_buttons(d, size1=14, matte_factor=0.14)
    generate_menu_highlight(d, (96, 166, 250), (34, 112, 228), (22, 86, 198), gloss=95)
    b1, b2 = draw_brushed(128, 16, seed=104)
    (d / "images").mkdir(parents=True, exist_ok=True)
    b1.save(d / "images" / "brushed.png", optimize=True)
    b2.save(d / "images" / "brushed@2x.png", optimize=True)
    save_pair(d / "images" / "panel-logo.png", draw_panel_logo((28, 30, 34, 240)), 18, 18)
    save_pair(d / "images" / "panel-logo-highlighted.png", draw_panel_logo((255, 255, 255, 245)), 18, 18)
    save_pair(d / "images" / "dock-indicator.png", draw_triangle_indicator(), 10, 6)
    save_pair(d / "images" / "about.png", draw_about_emblem("tiger"), 214, 118)
    write_svg(
        d / "images" / "wallpaper.svg",
        """<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1920 1080" width="1920" height="1080">
  <defs>
    <linearGradient id="bg" x1="0" y1="0" x2="1" y2="1">
      <stop offset="0%" stop-color="#04194a"/>
      <stop offset="50%" stop-color="#0b469c"/>
      <stop offset="100%" stop-color="#052159"/>
    </linearGradient>
    <radialGradient id="core" cx="0.62" cy="0.46" r="0.68">
      <stop offset="0%" stop-color="#8ee6ff" stop-opacity="0.72"/>
      <stop offset="28%" stop-color="#1f8cf0" stop-opacity="0.52"/>
      <stop offset="68%" stop-color="#0a3b8c" stop-opacity="0.22"/>
      <stop offset="100%" stop-color="#04194a" stop-opacity="0"/>
    </radialGradient>
    <linearGradient id="swirlA" x1="0" y1="1" x2="1" y2="0">
      <stop offset="0%" stop-color="#0a3880" stop-opacity="0.0"/>
      <stop offset="48%" stop-color="#48c4ff" stop-opacity="0.44"/>
      <stop offset="76%" stop-color="#dff8ff" stop-opacity="0.32"/>
      <stop offset="100%" stop-color="#105bc0" stop-opacity="0.05"/>
    </linearGradient>
    <linearGradient id="swirlB" x1="0" y1="0" x2="1" y2="1">
      <stop offset="0%" stop-color="#083072" stop-opacity="0.1"/>
      <stop offset="52%" stop-color="#2296f5" stop-opacity="0.42"/>
      <stop offset="100%" stop-color="#06225a" stop-opacity="0.0"/>
    </linearGradient>
  </defs>
  <rect width="1920" height="1080" fill="url(#bg)"/>
  <rect width="1920" height="1080" fill="url(#core)"/>
  <path d="M-160,960 C240,340 820,60 1560,240 C1780,295 1960,410 2080,540 C1720,450 1320,390 880,520 C420,655 120,960 -160,1180 Z" fill="url(#swirlA)"/>
  <path d="M-120,360 C420,-40 1120,40 1740,460 C1900,570 2020,720 2080,920 C1680,680 1240,560 760,640 C360,706 100,900 -120,1040 Z" fill="url(#swirlB)"/>
  <ellipse cx="1180" cy="500" rx="680" ry="300" transform="rotate(-14 1180 500)" fill="none" stroke="#9beaff" stroke-opacity="0.22" stroke-width="26"/>
  <ellipse cx="1180" cy="500" rx="520" ry="220" transform="rotate(-14 1180 500)" fill="none" stroke="#d4f6ff" stroke-opacity="0.26" stroke-width="10"/>
  <ellipse cx="1180" cy="500" rx="340" ry="145" transform="rotate(-14 1180 500)" fill="none" stroke="#ffffff" stroke-opacity="0.20" stroke-width="5"/>
</svg>""",
    )


def build_snow_leopard() -> None:
    d = THEMES_DIR / "snow-leopard"
    generate_controls(
        d,
        btn_radius=5.0,
        accent_top=(118, 180, 250),
        accent_mid=(54, 126, 224),
        accent_bot=(34, 100, 198),
        cap_blue=True,
        candy_stripe=False,
        aqua_slider_thumb=False,
        gloss_scale=0.80,
    )
    generate_buttons(d, size1=14, matte_factor=0.28)
    generate_menu_highlight(d, (92, 152, 240), (42, 108, 220), (26, 84, 194), gloss=68)
    save_pair(d / "images" / "panel-logo.png", draw_panel_logo((26, 28, 32, 240)), 18, 18)
    save_pair(d / "images" / "panel-logo-highlighted.png", draw_panel_logo((255, 255, 255, 245)), 18, 18)
    save_pair(d / "images" / "dock-indicator.png", draw_orb_indicator(54, 12, (255, 255, 255), (156, 226, 255)), 54, 12)
    save_pair(d / "images" / "dock-indicator-small.png", draw_orb_indicator(28, 8, (255, 255, 255), (156, 226, 255)), 28, 8)
    save_pair(d / "images" / "dock-separator.png", draw_slab_separator((255, 255, 255, 195)), 16, 48)
    save_pair(d / "images" / "about.png", draw_about_emblem("snow-leopard"), 214, 118)
    stars = starfield_svg(seed=106, count=140)
    write_svg(
        d / "images" / "wallpaper.svg",
        f"""<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1920 1080" width="1920" height="1080">
  <defs>
    <linearGradient id="space" x1="0" y1="0" x2="1" y2="1">
      <stop offset="0%" stop-color="#09081e"/>
      <stop offset="50%" stop-color="#171444"/>
      <stop offset="100%" stop-color="#0a1638"/>
    </linearGradient>
    <radialGradient id="neb1" cx="0.64" cy="0.34" r="0.58">
      <stop offset="0%" stop-color="#f266d8" stop-opacity="0.58"/>
      <stop offset="35%" stop-color="#7c3aed" stop-opacity="0.40"/>
      <stop offset="72%" stop-color="#1d4ed8" stop-opacity="0.18"/>
      <stop offset="100%" stop-color="#09081e" stop-opacity="0"/>
    </radialGradient>
    <radialGradient id="neb2" cx="0.30" cy="0.62" r="0.52">
      <stop offset="0%" stop-color="#38bdf8" stop-opacity="0.42"/>
      <stop offset="48%" stop-color="#4338ca" stop-opacity="0.26"/>
      <stop offset="100%" stop-color="#09081e" stop-opacity="0"/>
    </radialGradient>
    <linearGradient id="aurora" x1="0" y1="0.8" x2="1" y2="0.15">
      <stop offset="0%" stop-color="#22d3ee" stop-opacity="0.0"/>
      <stop offset="28%" stop-color="#60a5fa" stop-opacity="0.46"/>
      <stop offset="56%" stop-color="#d946ef" stop-opacity="0.54"/>
      <stop offset="82%" stop-color="#fda4af" stop-opacity="0.28"/>
      <stop offset="100%" stop-color="#7e22ce" stop-opacity="0.0"/>
    </linearGradient>
    <linearGradient id="aurora2" x1="0" y1="0.2" x2="1" y2="0.9">
      <stop offset="0%" stop-color="#818cf8" stop-opacity="0.0"/>
      <stop offset="45%" stop-color="#e879f9" stop-opacity="0.36"/>
      <stop offset="100%" stop-color="#38bdf8" stop-opacity="0.0"/>
    </linearGradient>
  </defs>
  <rect width="1920" height="1080" fill="url(#space)"/>
  <rect width="1920" height="1080" fill="url(#neb1)"/>
  <rect width="1920" height="1080" fill="url(#neb2)"/>
  <g>
    {stars}
  </g>
  <path d="M-140,860 C260,460 720,760 1160,340 C1440,70 1740,180 2060,-40 L2060,420 C1660,480 1320,820 840,760 C400,706 100,980 -140,1120 Z" fill="url(#aurora)"/>
  <path d="M-100,260 C380,620 860,180 1360,520 C1620,695 1840,560 2040,420 L2040,760 C1600,920 1140,680 680,820 C320,930 60,720 -100,640 Z" fill="url(#aurora2)"/>
  <path d="M-120,760 C280,440 740,720 1180,310 C1480,35 1780,140 2060,-10" fill="none" stroke="#f5d0fe" stroke-opacity="0.32" stroke-width="5"/>
</svg>""",
    )


def build_mountain_lion() -> None:
    d = THEMES_DIR / "mountain-lion"
    generate_controls(
        d,
        btn_radius=4.0,
        accent_top=(112, 168, 240),
        accent_mid=(56, 120, 212),
        accent_bot=(38, 96, 186),
        cap_blue=False,
        candy_stripe=False,
        aqua_slider_thumb=False,
        gloss_scale=0.58,
    )
    generate_buttons(d, size1=13, matte_factor=0.40)
    generate_menu_highlight(d, (88, 146, 236), (40, 102, 212), (24, 78, 186), gloss=46)
    l1, l2 = draw_linen(64, 64, seed=108)
    (d / "images").mkdir(parents=True, exist_ok=True)
    l1.save(d / "images" / "linen.png", optimize=True)
    l2.save(d / "images" / "linen@2x.png", optimize=True)
    save_pair(d / "images" / "panel-logo.png", draw_panel_logo((30, 32, 36, 235)), 18, 18)
    save_pair(d / "images" / "panel-logo-highlighted.png", draw_panel_logo((255, 255, 255, 245)), 18, 18)
    save_pair(d / "images" / "dock-indicator.png", draw_orb_indicator(54, 12, (242, 250, 255), (124, 198, 255)), 54, 12)
    save_pair(d / "images" / "dock-indicator-small.png", draw_orb_indicator(28, 8, (242, 250, 255), (124, 198, 255)), 28, 8)
    save_pair(d / "images" / "dock-separator.png", draw_slab_separator((248, 252, 255, 185)), 16, 48)
    save_pair(d / "images" / "about.png", draw_about_emblem("mountain-lion"), 214, 118)
    stars = starfield_svg(seed=108, count=190)
    write_svg(
        d / "images" / "wallpaper.svg",
        f"""<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1920 1080" width="1920" height="1080">
  <defs>
    <linearGradient id="cosmos" x1="0" y1="0" x2="1" y2="1">
      <stop offset="0%" stop-color="#050716"/>
      <stop offset="52%" stop-color="#111638"/>
      <stop offset="100%" stop-color="#07122a"/>
    </linearGradient>
    <radialGradient id="core" cx="0.50" cy="0.50" r="0.34">
      <stop offset="0%" stop-color="#fff4d6" stop-opacity="0.88"/>
      <stop offset="22%" stop-color="#f5b878" stop-opacity="0.48"/>
      <stop offset="52%" stop-color="#7c56b8" stop-opacity="0.34"/>
      <stop offset="82%" stop-color="#2858a8" stop-opacity="0.16"/>
      <stop offset="100%" stop-color="#050716" stop-opacity="0"/>
    </radialGradient>
    <radialGradient id="arm" cx="0.50" cy="0.50" r="0.50">
      <stop offset="0%" stop-color="#a5b4fc" stop-opacity="0.30"/>
      <stop offset="52%" stop-color="#4338ca" stop-opacity="0.22"/>
      <stop offset="100%" stop-color="#050716" stop-opacity="0"/>
    </radialGradient>
    <linearGradient id="dust" x1="0" y1="0" x2="1" y2="1">
      <stop offset="0%" stop-color="#38bdf8" stop-opacity="0.0"/>
      <stop offset="48%" stop-color="#c084fc" stop-opacity="0.34"/>
      <stop offset="100%" stop-color="#fbbf24" stop-opacity="0.0"/>
    </linearGradient>
  </defs>
  <rect width="1920" height="1080" fill="url(#cosmos)"/>
  <g>
    {stars}
  </g>
  <g transform="rotate(-24 960 540)">
    <ellipse cx="960" cy="540" rx="920" ry="260" fill="url(#arm)"/>
    <ellipse cx="960" cy="540" rx="760" ry="185" fill="none" stroke="#818cf8" stroke-opacity="0.22" stroke-width="46"/>
    <ellipse cx="960" cy="540" rx="540" ry="125" fill="none" stroke="#c084fc" stroke-opacity="0.28" stroke-width="24"/>
    <ellipse cx="960" cy="540" rx="340" ry="82" fill="none" stroke="#fde68a" stroke-opacity="0.30" stroke-width="12"/>
    <rect x="120" y="470" width="1680" height="140" rx="70" fill="url(#dust)" opacity="0.55"/>
    <ellipse cx="960" cy="540" rx="460" ry="210" fill="url(#core)"/>
  </g>
</svg>""",
    )


def _periodic_gaussian_blur(arr, sigma_x: float, sigma_y: float = 0.0):
    """Circular (wrap-around) Gaussian blur along X and optionally Y using numpy FFT."""
    import numpy as np

    h, w = arr.shape
    out = arr
    if sigma_x > 0.0:
        fx = np.fft.rfftfreq(w)
        kx = np.exp(-0.5 * (2.0 * math.pi * fx * sigma_x) ** 2)
        out = np.fft.irfft(np.fft.rfft(out, axis=1) * kx[None, :], n=w, axis=1)
    if sigma_y > 0.0:
        fy = np.fft.rfftfreq(h)
        ky = np.exp(-0.5 * (2.0 * math.pi * fy * sigma_y) ** 2)
        out = np.fft.irfft(np.fft.rfft(out, axis=0) * ky[:, None], n=h, axis=0)
    return out


def _brushed_metal_delta(w: int, h: int, seed: int):
    """Zero-mean, doubly periodic horizontal brushed-aluminum luminance field."""
    import numpy as np

    rng = np.random.default_rng(seed)

    # Fine machined micro-grain along X, exact zero mean per row.
    fine = _periodic_gaussian_blur(rng.standard_normal((h, w)), sigma_x=16.0)
    fine -= fine.mean(axis=1, keepdims=True)
    fine *= 2.6 / (float(fine.std()) + 1e-8)

    # Soft elongated brushed filaments, exact zero mean per row and per column.
    soft = _periodic_gaussian_blur(rng.standard_normal((h, w)), sigma_x=56.0, sigma_y=1.2)
    soft -= soft.mean(axis=1, keepdims=True)
    soft -= soft.mean(axis=0, keepdims=True)
    soft *= 1.6 / (float(soft.std()) + 1e-8)

    # Crisp 1 px horizontal micro-row sheen.
    rows = rng.standard_normal((h, 1))
    rows -= rows.mean()
    rows *= 1.6 / (float(rows.std()) + 1e-8)
    rows = np.clip(rows, -3.0, 3.0)
    rows -= rows.mean()

    return fine + soft + rows


def draw_brushed_metal_sheet(w1: int = 256, h1: int = 256, seed: int = 1040) -> tuple[Image.Image, Image.Image]:
    """Generate a silky, doubly seamless OS X 10.4 Tiger horizontal brushed-aluminum tile."""
    import numpy as np

    w, h = w1 * 2, h1 * 2
    delta = _brushed_metal_delta(w, h, seed)
    val = np.clip(np.rint(204.0 + delta), 188.0, 222.0).astype(np.uint8)
    blue = np.minimum(255, val.astype(np.int16) + 1).astype(np.uint8)
    rgba = np.empty((h, w, 4), dtype=np.uint8)
    rgba[..., 0] = val
    rgba[..., 1] = val
    rgba[..., 2] = blue
    rgba[..., 3] = 255
    img_2x = Image.fromarray(rgba, mode="RGBA")
    img_1x = img_2x.resize((w1, h1), Image.Resampling.LANCZOS)
    return img_1x, img_2x


def draw_brushed_grain_overlay(w1: int = 256, h1: int = 64, seed: int = 1041) -> tuple[Image.Image, Image.Image]:
    """Generate a zero-mean doubly periodic transparent RGBA brushed-aluminum grain overlay."""
    import numpy as np

    w, h = w1 * 2, h1 * 2
    delta = _brushed_metal_delta(w, h, seed)
    rgba = np.zeros((h, w, 4), dtype=np.uint8)
    pos = delta >= 0.0
    neg = ~pos

    rgba[pos, 0] = 255
    rgba[pos, 1] = 255
    rgba[pos, 2] = 255
    rgba[pos, 3] = np.minimum(32, np.rint(delta[pos] * 3.0)).astype(np.uint8)

    rgba[neg, 0] = 28
    rgba[neg, 1] = 30
    rgba[neg, 2] = 34
    rgba[neg, 3] = np.minimum(30, np.rint((-delta[neg]) * 2.6)).astype(np.uint8)

    img_2x = Image.fromarray(rgba, mode="RGBA")
    img_1x = img_2x.resize((w1, h1), Image.Resampling.LANCZOS)
    return img_1x, img_2x


def build_tiger_metal() -> None:
    d = THEMES_DIR / "tiger-metal"
    img_dir = d / "images"
    ctrl_dir = img_dir / "controls"
    ctrl_dir.mkdir(parents=True, exist_ok=True)

    m1, m2 = draw_brushed_metal_sheet(256, 256, seed=1040)
    m1.save(img_dir / "brushed-metal.png", optimize=True)
    m2.save(img_dir / "brushed-metal@2x.png", optimize=True)

    g1, g2 = draw_brushed_grain_overlay(256, 64, seed=1041)
    g1.save(img_dir / "brushed-metal-grain.png", optimize=True)
    g2.save(img_dir / "brushed-metal-grain@2x.png", optimize=True)

    # Metallic recessed toolbar buttons tuned for brushed aluminum.
    save_pair(
        ctrl_dir / "tool-button.png",
        draw_aqua_pill(
            26, 22, 4.5,
            [(0.0, (226, 228, 232)), (0.48, (198, 200, 205)), (0.52, (182, 185, 190)), (1.0, (206, 208, 212))],
            border_rgba=(84, 88, 94, 210),
            gloss_alpha=95,
            inner_border_rgba=(255, 255, 255, 120),
        ),
        26, 22,
    )
    save_pair(
        ctrl_dir / "tool-button-pressed.png",
        draw_aqua_pill(
            26, 22, 4.5,
            [(0.0, (148, 152, 158)), (0.45, (164, 168, 174)), (1.0, (186, 190, 196))],
            border_rgba=(68, 72, 78, 235),
            gloss_alpha=32,
            inner_border_rgba=(40, 44, 50, 95),
        ),
        26, 22,
    )
    save_pair(
        ctrl_dir / "tool-button-disabled.png",
        draw_aqua_pill(
            26, 22, 4.5,
            [(0.0, (214, 216, 218)), (1.0, (198, 200, 204))],
            border_rgba=(128, 130, 134, 145),
            gloss_alpha=45,
        ),
        26, 22,
    )


def main() -> None:
    import sys

    only = None
    if len(sys.argv) >= 3 and sys.argv[1] == "--only":
        only = set(sys.argv[2].split(","))

    builders = {
        "cheetah": build_cheetah,
        "tiger": build_tiger,
        "tiger-metal": build_tiger_metal,
        "snow-leopard": build_snow_leopard,
        "mountain-lion": build_mountain_lion,
    }
    ran = []
    for name, fn in builders.items():
        if only is None or name in only:
            fn()
            ran.append(name)
    print("Generated retro OS X theme assets for:", ", ".join(ran))


if __name__ == "__main__":
    main()
