"""Writes themes for application toolkits from a desktop theme.

    python make_app_theme.py THEME_DIRECTORY OUTPUT_DIRECTORY [--icon-theme NAME]

--icon-theme is the icon theme the user picked, in place of the theme's.

Translates the theme's [controls] table into a Kvantum theme for Qt and a
gtk.css for GTK 3 and 4, plus KDE and GTK settings, written to:

    OUTPUT/share/themes/DesktopTheme/Kvantum/DesktopTheme.svg, .kvconfig
    OUTPUT/share/themes/DesktopTheme/gtk-3.0/gtk.css
    OUTPUT/share/themes/DesktopTheme/gtk-4.0/gtk.css
    OUTPUT/xdg/Kvantum/kvantum.kvconfig      (names the Kvantum theme)
    OUTPUT/xdg/gtk-3.0/settings.ini          (names the icon theme, if any)
    OUTPUT/xdg/kdeglobals                    (the same, and the colours, for KDE's programs)
    OUTPUT/share/color-schemes/DesktopTheme.colors   (the colours as a KDE colour scheme)
    OUTPUT/share/color-schemes/BreezeLight.colors, BreezeDark.colors   (the same, for KDE's "Default")

Each starts from a stock theme (Kvantum's `kvantum_base`, GTK's Adwaita) and
replaces only what the desktop theme describes.
"""

import argparse
import base64
import configparser
import hashlib
import io
import re
import shutil
import sys
import tomllib
import xml.etree.ElementTree as ElementTree
from pathlib import Path

import themes as theme_paths
from themes import apply_accent_color, apply_font_family, usable_icon_theme
from write_interface_settings import POINTS_PER_PIXEL, wanted_interface_values

try:
    from PIL import Image, ImageDraw
except ImportError:
    sys.exit("make_app_theme: Python's Pillow is needed to cut and embed the theme's pictures. "
             "On Arch: sudo pacman -S --needed python-pillow")

# Fixed, so the session's environment never has to change.
APP_THEME_NAME = "DesktopTheme"
# The schemes a KDE program set to "Default" takes outside Plasma, light or
# dark as Qt reports the desktop (KColorSchemeManager). Qt cannot tell here,
# so it is always the light one; both are covered.
KDE_DEFAULT_SCHEMES = {"BreezeLight": "Breeze Light", "BreezeDark": "Breeze Dark"}

KVANTUM_STOCK_DIRECTORY = Path("/usr/share/Kvantum")

SVG_NAMESPACE = "http://www.w3.org/2000/svg"
XLINK_NAMESPACE = "http://www.w3.org/1999/xlink"

# A stretching Kvantum element is nine pictures: (name ending, column, row).
KVANTUM_FRAME_PARTS = [
    ("-topleft", 0, 0), ("-top", 1, 0), ("-topright", 2, 0),
    ("-left", 0, 1), ("", 1, 1), ("-right", 2, 1),
    ("-bottomleft", 0, 2), ("-bottom", 1, 2), ("-bottomright", 2, 2),
]

# Our own element names: the stock theme's are shared with other controls
# that keep the stock look.
KVANTUM_TOOL_BAR_ELEMENT = "desktoptoolbar"
KVANTUM_TEXT_FIELD_ELEMENT = "desktopfield"
KVANTUM_POPUP_ELEMENT = "desktoppopup"
KVANTUM_TAB_ELEMENT = "desktoptab"
KVANTUM_TOOL_BUTTON_ELEMENT = "desktoptoolbutton"
KVANTUM_DOCK_ELEMENT = "desktopdock"
KVANTUM_HEADER_ELEMENT = "desktopheader"
KVANTUM_SCROLL_ELEMENT = "desktopscroll"
KVANTUM_NO_GRIP_ELEMENT = "desktopnogrip"
KVANTUM_WINDOW_ELEMENT = "desktopwindow"

# Kvantum's button states -> the theme's [controls.button] picture. Kvantum
# has no state for the default button.
KVANTUM_BUTTON_STATES = {
    "normal": "normal",
    "focused": "normal",      # pointer over the button: no change
    "pressed": "pressed",
    "toggled": "pressed",     # a button that stays down
    "disabled": "disabled",
}

# The same for checkboxes and radio buttons.
KVANTUM_INDICATOR_STATES = {
    "normal": "normal",
    "focused": "normal",
    "pressed": "pressed",
    "disabled": "disabled",
}


def fail(message):
    sys.exit(f"make_app_theme: {message}")


def double_density(path):
    """The "@2x" version of a picture if the theme has one, else the picture."""
    candidate = path.with_name(f"{path.stem}@2x{path.suffix}")
    return candidate if candidate.is_file() else path


def picture_as_data(image):
    """A picture as the text an SVG file can carry inside itself."""
    buffer = io.BytesIO()
    image.save(buffer, format="PNG")
    return "data:image/png;base64," + base64.b64encode(buffer.getvalue()).decode("ascii")


# --- Kvantum -------------------------------------------------------------------

class KvantumPicture:
    """Kvantum's SVG file: a flat collection of pictures found by their names."""

    def __init__(self, path):
        ElementTree.register_namespace("", SVG_NAMESPACE)
        ElementTree.register_namespace("xlink", XLINK_NAMESPACE)
        self.tree = ElementTree.parse(path)
        self.root = self.tree.getroot()
        # New pictures go in a row below the stock ones.
        self.next_x = 0
        self.new_pictures_y = 5000

    def remove(self, name_pattern):
        """Removes every element whose name matches the pattern, wherever it is."""
        wanted = re.compile(name_pattern)
        for parent in list(self.root.iter()):
            for child in list(parent):
                if wanted.fullmatch(child.get("id", "")):
                    parent.remove(child)

    def add(self, name, image, logical_width, logical_height):
        """Adds a picture under a name, shown at the given size."""
        element = ElementTree.SubElement(self.root, f"{{{SVG_NAMESPACE}}}image")
        element.set("id", name)
        element.set("x", str(self.next_x))
        element.set("y", str(self.new_pictures_y))
        element.set("width", str(logical_width))
        element.set("height", str(logical_height))
        element.set("preserveAspectRatio", "none")
        element.set(f"{{{XLINK_NAMESPACE}}}href", picture_as_data(image))
        self.next_x += logical_width + 4

    def add_nine_parts(self, name, picture_path, slice_edges):
        """Adds a stretching element cut from one picture.

        `slice_edges` is top, right, bottom, left in logical pixels: the
        strips that keep their size.
        """
        image = Image.open(double_density(picture_path)).convert("RGBA")
        logical = Image.open(picture_path).size
        self.add_nine_parts_of(name, image, logical, slice_edges)

    def add_nine_parts_of(self, name, image, logical, slice_edges):
        """The same from an image in memory, shown at the size `logical`."""
        top, right, bottom, left = slice_edges
        density = image.size[0] // logical[0]

        column_edges = [0, left, logical[0] - right, logical[0]]
        row_edges = [0, top, logical[1] - bottom, logical[1]]
        for ending, column, row in KVANTUM_FRAME_PARTS:
            box = (column_edges[column], row_edges[row], column_edges[column + 1], row_edges[row + 1])
            if box[2] == box[0] or box[3] == box[1]:
                continue
            part = image.crop(tuple(edge * density for edge in box))
            self.add(name + ending, part, box[2] - box[0], box[3] - box[1])

    def add_whole(self, name, picture_path):
        """Adds a fixed-size element: one picture, shown at its own size."""
        image = Image.open(double_density(picture_path)).convert("RGBA")
        logical = Image.open(picture_path).size
        self.add(name, image, logical[0], logical[1])

    def write(self, path):
        self.tree.write(path, encoding="utf-8", xml_declaration=True)


# Highlighted items are drawn here from the theme's colours, then stretched
# with one-pixel edges kept.
ITEM_PICTURE_WIDTH = 4
ITEM_PICTURE_HEIGHT = 24
ITEM_PICTURE_EDGES = [1, 1, 1, 1]   # top, right, bottom, left


def color_tuple(text):
    """ "#rrggbb" or "#rrggbbaa" as (red, green, blue, alpha)."""
    digits = text.lstrip("#")
    if len(digits) == 6:
        digits += "ff"
    return tuple(int(digits[index:index + 2], 16) for index in (0, 2, 4, 6))


def kvantum_color(text):
    """A theme colour ("#rrggbb" or "#rrggbbaa") as Qt/Kvantum reads it."""
    red, green, blue, alpha = color_tuple(text)
    if alpha == 255:
        return f"#{red:02x}{green:02x}{blue:02x}"
    return f"#{alpha:02x}{red:02x}{green:02x}{blue:02x}"


def blend_rgba(first, second, t):
    """Linearly blends two (r, g, b, a) tuples by t in [0, 1]."""
    return tuple(round(first[i] + (second[i] - first[i]) * t) for i in range(4))


def rgba_hex(rgba):
    """Formats an (r, g, b, a) tuple as "#rrggbb" or "#rrggbbaa"."""
    r, g, b, a = (max(0, min(255, int(round(c)))) for c in rgba)
    if a == 255:
        return f"#{r:02x}{g:02x}{b:02x}"
    return f"#{r:02x}{g:02x}{b:02x}{a:02x}"


def is_dark_controls(controls):
    """True if the theme's [controls] palette is dark."""
    if "dark" in controls:
        return bool(controls["dark"])
    win = controls.get("window_color", "#ececec")
    r, g, b, _ = color_tuple(win)
    return (0.299 * r + 0.587 * g + 0.114 * b) < 128


def scrollbar_era(theme, theme_directory):
    """Returns 'aqua', 'mountain-lion', or 'modern' for scrollbar styling."""
    for raw in (theme_directory.name, theme.get("theme", {}).get("name", "")):
        key = raw.strip().lower().replace(" ", "-")
        if key.startswith(("cheetah", "tiger", "snow-leopard")):
            return "aqua"
        if key.startswith(("mountain-lion", "mavericks", "sea-lion")):
            return "mountain-lion"
    return "modern"


def _mix_rgb(a, b, t):
    return tuple(round(a[i] + (b[i] - a[i]) * t) for i in range(3))


def aqua_scroll_pill_picture(width, height, radius, base_rgba, state="normal", inset_x=1, inset_y=1, scale=2):
    """Draws a glossy Aqua gel scrollbar capsule tinted from base_rgba."""
    w, h = width * scale, height * scale
    x0, y0 = inset_x * scale, inset_y * scale
    x1, y1 = w - inset_x * scale - 1, h - inset_y * scale - 1
    base = base_rgba[:3]
    if state == "focused":
        c0 = _mix_rgb(base, (255, 255, 255), 0.42)
        c1 = _mix_rgb(base, (255, 255, 255), 0.16)
        c2 = _mix_rgb(base, (255, 255, 255), 0.08)
        c3 = _mix_rgb(base, (255, 255, 255), 0.28)
    elif state == "pressed":
        c0 = _mix_rgb(base, (255, 255, 255), 0.18)
        c1 = _mix_rgb(base, (0, 0, 0), 0.08)
        c2 = _mix_rgb(base, (0, 0, 0), 0.18)
        c3 = base
    else:
        c0 = _mix_rgb(base, (255, 255, 255), 0.34)
        c1 = _mix_rgb(base, (255, 255, 255), 0.10)
        c2 = base
        c3 = _mix_rgb(base, (255, 255, 255), 0.18)
    border = (*_mix_rgb(base, (0, 0, 0), 0.24), 255)

    grad = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    span = max(1, x1 - x0)
    for x in range(x0, x1 + 1):
        t = (x - x0) / span
        if t < 0.42:
            rgb = _mix_rgb(c0, c1, t / 0.42)
        elif t < 0.55:
            rgb = _mix_rgb(c1, c2, (t - 0.42) / 0.13)
        else:
            rgb = _mix_rgb(c2, c3, (t - 0.55) / 0.45)
        for y in range(y0, y1 + 1):
            grad.putpixel((x, y), (*rgb, 255))

    mask = Image.new("L", (w, h), 0)
    ImageDraw.Draw(mask).rounded_rectangle([x0, y0, x1, y1], radius=radius * scale, fill=255)
    out = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    out.paste(grad, (0, 0), mask)
    ImageDraw.Draw(out).rounded_rectangle(
        [x0, y0, x1, y1], radius=radius * scale, outline=border, width=scale
    )
    return out


def rounded_pill_picture(width, height, radius, fill_rgba, border_rgba=None, inset_x=0, inset_y=0, scale=2):
    """Draws an anti-aliased rounded rectangle on a transparent RGBA canvas."""
    image = Image.new("RGBA", (width * scale, height * scale), (0, 0, 0, 0))
    draw = ImageDraw.Draw(image)
    x0 = inset_x * scale
    y0 = inset_y * scale
    x1 = (width - inset_x) * scale - 1
    y1 = (height - inset_y) * scale - 1
    draw.rounded_rectangle(
        [x0, y0, x1, y1],
        radius=radius * scale,
        fill=fill_rgba,
        outline=border_rgba,
        width=scale if border_rgba is not None else 0,
    )
    return image


def dock_surface_picture(width, height, fill_rgba, border_rgba, scale=2):
    """Draws a solid sidebar surface with a 1px hairline border."""
    image = Image.new("RGBA", (width * scale, height * scale), fill_rgba)
    draw = ImageDraw.Draw(image)
    draw.rectangle([0, 0, width * scale - 1, height * scale - 1], outline=border_rgba, width=scale)
    return image


def header_section_picture(width, height, fill_rgba, border_rgba, scale=2):
    """Draws a flat Finder column header with bottom and right 1px hairlines."""
    image = Image.new("RGBA", (width * scale, height * scale), fill_rgba)
    draw = ImageDraw.Draw(image)
    w, h = width * scale, height * scale
    # Bottom hairline
    draw.rectangle([0, h - scale, w - 1, h - 1], fill=border_rgba)
    # Right hairline
    draw.rectangle([w - scale, 0, w - 1, h - 1], fill=border_rgba)
    return image


def ensure_section(settings, name):
    if not settings.has_section(name):
        settings.add_section(name)
    return settings[name]


BAR_PICTURE_WIDTH = 4
BAR_PICTURE_HEIGHT = 32


def filled_picture(width, height, fill, top_line=None, bottom_line=None):
    """Draws a fill, optionally with a one-pixel line along top and bottom.

    `fill` is one colour, or two for a run from the top to the bottom.
    """
    colors = [color_tuple(color) for color in fill]
    first, last = colors[0], colors[-1]
    image = Image.new("RGBA", (width, height))
    for row in range(height):
        share = row / (height - 1)
        color = tuple(round(first[part] + (last[part] - first[part]) * share) for part in range(4))
        if row == 0 and top_line is not None:
            color = color_tuple(top_line)
        if row == height - 1 and bottom_line is not None:
            color = color_tuple(bottom_line)
        for column in range(width):
            image.putpixel((column, row), color)
    return image


def item_picture(fill, top_line=None, bottom_line=None):
    return filled_picture(ITEM_PICTURE_WIDTH, ITEM_PICTURE_HEIGHT, fill, top_line, bottom_line)


def read_kvantum_settings(path):
    """Kvantum's settings file: sections of key=value lines, case kept."""
    settings = configparser.RawConfigParser(strict=False)
    settings.optionxform = str  # keep the keys' capital letters
    settings.read(path)
    return settings


def use_stretching_picture(section, element, slice_edges):
    """Makes a section of Kvantum's settings draw a stretching element.

    `slice_edges` is top, right, bottom, left: the strips that keep their
    size, as given to KvantumPicture.add_nine_parts for the same element.
    """
    top, right, bottom, left = slice_edges
    section["frame"] = "true"
    section["frame.element"] = element
    section["interior.element"] = element
    section["frame.top"] = str(top)
    section["frame.right"] = str(right)
    section["frame.bottom"] = str(bottom)
    section["frame.left"] = str(left)
    # Our frames have fixed edges; stock themes may let them grow.
    section["frame.expansion"] = "0"


def safe_theme_asset(theme_directory, rel_path):
    """Resolves a relative asset path inside `theme_directory` or a trusted
    theme root (so joined-theme symlinks work), or returns None."""
    if not isinstance(rel_path, str) or not rel_path or "\0" in rel_path:
        return None
    rel = Path(rel_path)
    if rel.is_absolute() or ".." in rel.parts:
        return None
    base = theme_directory.resolve()
    candidate = (base / rel).resolve()
    trusted_roots = (
        base,
        theme_paths.THEMES_DIR.resolve(),
        theme_paths.user_themes_dir().resolve(),
        theme_paths.user_theme_overrides_dir().resolve(),
    )
    if any(candidate.is_relative_to(root) for root in trusted_roots):
        return candidate
    return None


def write_kvantum_theme(theme, theme_directory, output_directory):
    """Writes the theme for Qt applications; returns whether it could."""
    controls = theme["controls"]
    base_name = controls.get("kvantum_base")
    if base_name is None:
        fail("the theme's [controls] table needs kvantum_base, the stock Kvantum theme to start from")
    if (not isinstance(base_name, str) or not re.fullmatch(r"[A-Za-z0-9._-]+", base_name)
            or base_name in (".", "..")):
        fail(f"invalid kvantum_base {base_name!r} in the theme's [controls] table")
    if not KVANTUM_STOCK_DIRECTORY.is_dir():
        # Skip Qt alone; GTK can still be themed.
        print(f"make_app_theme: Kvantum is not installed ({KVANTUM_STOCK_DIRECTORY} is missing), "
              "so Qt applications keep their own look. To theme them, install Kvantum "
              "(on Arch: sudo pacman -S --needed kvantum).", file=sys.stderr)
        return False
    base_directory = KVANTUM_STOCK_DIRECTORY / base_name
    if not (base_directory / f"{base_name}.svg").is_file():
        fail(f"Kvantum has no stock theme {base_name} in {KVANTUM_STOCK_DIRECTORY}; "
             "check kvantum_base in the theme's [controls] table")

    picture = KvantumPicture(base_directory / f"{base_name}.svg")
    settings = read_kvantum_settings(base_directory / f"{base_name}.kvconfig")

    # Translucent, blurred windows are not inherited from the stock theme.
    general = settings["%General"]
    general["translucent_windows"] = "false"
    general["blurring"] = "false"
    general["popup_blurring"] = "false"
    general["tree_branch_line"] = "false"
    general["remove_extra_frames"] = "true"
    general["group_toolbar_buttons"] = "true"
    general["toolbar_interior_spacing"] = "4"
    general["toolbar_icon_size"] = "16"
    sb_era = scrollbar_era(theme, theme_directory)
    general["scroll_width"] = "12" if sb_era == "aqua" else "10"
    general["scroll_arrows"] = "false"
    general["transient_scrollbar"] = "false" if sb_era == "aqua" else "true"
    general["transient_groove"] = "false"
    general["scroll_min_extent"] = "36"

    dark = is_dark_controls(controls)
    win_rgba = color_tuple(controls.get("window_color", "#2b2b2b" if dark else "#ececec"))
    base_rgba = color_tuple(controls.get("base_color", "#1e1e1e" if dark else "#ffffff"))
    text_rgba = color_tuple(controls.get("text_color", "#f2f2f7" if dark else "#242424"))
    hi_rgba = color_tuple(controls.get("highlight_color", "#0a84ff" if dark else "#007aff"))
    hi_text_rgba = color_tuple(controls.get("highlight_text_color", "#ffffff"))
    sidebar_rgba = (
        blend_rgba(win_rgba, (255, 255, 255, 255), 0.03)
        if dark
        else blend_rgba(win_rgba, base_rgba, 0.25)
    )
    divider_rgba = (255, 255, 255, 26) if dark else (0, 0, 0, 26)
    muted_text_rgba = blend_rgba(text_rgba, base_rgba, 0.38)
    alt_base_rgba = blend_rgba(base_rgba, text_rgba, 0.025)

    colors = settings["GeneralColors"]
    colors["alt.base.color"] = kvantum_color(rgba_hex(alt_base_rgba))
    colors["inactive.alt.base.color"] = kvantum_color(rgba_hex(alt_base_rgba))
    if "window_color" in controls:
        settings["Window"]["interior"] = "false"
        window_color = kvantum_color(controls["window_color"])
        colors["window.color"] = window_color
        colors["inactive.window.color"] = window_color
        colors["button.color"] = window_color
    if "window_texture" in controls:
        tex_path = theme_directory / controls["window_texture"]
        if tex_path.is_file():
            tex_w, tex_h = Image.open(tex_path).size
            picture.remove(rf"{KVANTUM_WINDOW_ELEMENT}-normal(-.*)?")
            picture.add_whole(f"{KVANTUM_WINDOW_ELEMENT}-normal", tex_path)
            general["no_window_pattern"] = "false"
            for sec_name in ("Window", "Dialog"):
                if sec_name not in settings:
                    settings.add_section(sec_name)
                sec = settings[sec_name]
                sec["interior"] = "true"
                sec["interior.element"] = KVANTUM_WINDOW_ELEMENT
                sec["interior.x.patternsize"] = str(tex_w)
                sec["interior.y.patternsize"] = str(tex_h)
    if "text_color" in controls:
        # Inactive colours too: left out, Kvantum defaults them to dark.
        text_color = kvantum_color(controls["text_color"])
        for key in ("text.color", "window.text.color", "button.text.color",
                    "inactive.text.color", "inactive.window.text.color"):
            colors[key] = text_color
    if "base_color" in controls:
        base_color = kvantum_color(controls["base_color"])
        colors["base.color"] = base_color
        colors["inactive.base.color"] = base_color
        # Stock themes may make file managers' views see-through.
        for hack in ("transparent_dolphin_view", "transparent_pcmanfm_view",
                     "transparent_pcmanfm_sidepane"):
            settings["Hacks"][hack] = "false"
    if "highlight_color" in controls:
        highlight_color = kvantum_color(controls["highlight_color"])
        colors["highlight.color"] = highlight_color
        colors["inactive.highlight.color"] = highlight_color
    if "highlight_text_color" in controls:
        colors["highlight.text.color"] = kvantum_color(controls["highlight_text_color"])

    button = controls.get("button")
    if button is not None:
        picture.remove(r"button-(normal|focused|pressed|toggled|disabled)(-.*)?")
        for kvantum_state, our_state in KVANTUM_BUTTON_STATES.items():
            picture.add_nine_parts(f"button-{kvantum_state}", theme_directory / button[our_state], button["slice"])

        top, right, bottom, left = button["slice"]
        section = settings["PanelButtonCommand"]
        section["frame"] = "true"
        section["frame.element"] = "button"
        section["interior.element"] = "button"
        section["frame.top"] = str(top)
        section["frame.right"] = str(right)
        section["frame.bottom"] = str(bottom)
        section["frame.left"] = str(left)
        # The pictures' fixed strips already are the space around the text.
        for side in ("top", "bottom", "left", "right"):
            section[f"text.margin.{side}"] = "0"
        for state in ("normal", "focus", "press", "toggle"):
            section[f"text.{state}.color"] = kvantum_color(controls.get("text_color", "#000000"))
        section["frame.expansion"] = "0"

        # Kvantum marks the default button with bold text (the hack turns it
        # off) and a corner triangle (replaced by an empty picture).
        settings["Hacks"]["normal_default_pushbutton"] = "true"
        picture.remove("button-default-indicator")
        picture.add("button-default-indicator", Image.new("RGBA", (1, 1), (0, 0, 0, 0)), 1, 1)

        # Tool buttons inherit push buttons' pictures, which are wrong for
        # them; make them plain unless the theme brings their own (below).
        tool_button = settings["PanelButtonTool"]
        tool_button["frame"] = "false"
        tool_button["interior"] = "false"

    tool_button_pictures = controls.get("tool_button")
    if tool_button_pictures is not None:
        for kvantum_state, our_state in KVANTUM_BUTTON_STATES.items():
            file_name = tool_button_pictures.get(our_state, tool_button_pictures["normal"])
            picture.add_nine_parts(f"{KVANTUM_TOOL_BUTTON_ELEMENT}-{kvantum_state}",
                                   theme_directory / file_name, tool_button_pictures["slice"])
        # Buttons inside a tool bar use "ToolbarButton", others
        # "PanelButtonTool"; stock themes give the first its own picture.
        for section_name in ("PanelButtonTool", "ToolbarButton"):
            section = settings[section_name]
            use_stretching_picture(section, KVANTUM_TOOL_BUTTON_ELEMENT, tool_button_pictures["slice"])
            section.pop("frame.expandedElement", None)
            section.pop("interior.expandedElement", None)
            section["interior"] = "true"
            for side in ("top", "bottom", "left", "right"):
                section[f"text.margin.{side}"] = "0"
            for state in ("normal", "focus", "press", "toggle"):
                section[f"text.{state}.color"] = kvantum_color(controls.get("text_color", "#000000"))
    else:
        tb_edges = [6, 6, 6, 6]
        tb_hover = (255, 255, 255, 22) if dark else (0, 0, 0, 14)
        tb_press = (255, 255, 255, 38) if dark else (0, 0, 0, 26)
        tb_fills = {
            "normal": (0, 0, 0, 0),
            "focused": tb_hover,
            "pressed": tb_press,
            "toggled": tb_press,
            "disabled": (0, 0, 0, 0),
        }
        for kvantum_state, fill in tb_fills.items():
            img = rounded_pill_picture(24, 24, 6, fill, inset_x=1, inset_y=1, scale=2)
            picture.add_nine_parts_of(f"{KVANTUM_TOOL_BUTTON_ELEMENT}-{kvantum_state}", img, (24, 24), tb_edges)
        for section_name in ("PanelButtonTool", "ToolbarButton"):
            section = ensure_section(settings, section_name)
            use_stretching_picture(section, KVANTUM_TOOL_BUTTON_ELEMENT, tb_edges)
            section.pop("frame.expandedElement", None)
            section.pop("interior.expandedElement", None)
            section["interior"] = "true"
            for side in ("top", "bottom", "left", "right"):
                section[f"text.margin.{side}"] = "0"
            text_kv = kvantum_color(rgba_hex(text_rgba))
            for state in ("normal", "focus", "press", "toggle"):
                section[f"text.{state}.color"] = text_kv

    for kind, kvantum_name in (("checkbox", "checkbox"), ("radio", "radio")):
        indicator = controls.get(kind)
        if indicator is None:
            continue
        picture.remove(rf"{kvantum_name}-.*")
        # Kvantum: "normal" is unchecked, "checked-normal" etc. the others.
        for our_value, kvantum_value in (("off", ""), ("on", "checked-"), ("mixed", "tristate-")):
            states = indicator.get(our_value)
            if states is None:
                continue
            for kvantum_state, our_state in KVANTUM_INDICATOR_STATES.items():
                file_name = states.get(our_state, states["normal"])
                picture.add_whole(f"{kvantum_name}-{kvantum_value}{kvantum_state}", theme_directory / file_name)

    text_field = controls.get("text_field")
    if text_field is not None:
        # "focused" is the field being typed in; it looks as usual.
        states = {"normal": "normal", "focused": "normal", "disabled": "disabled"}
        for kvantum_state, our_state in states.items():
            file_name = text_field.get(our_state, text_field["normal"])
            picture.add_nine_parts(f"{KVANTUM_TEXT_FIELD_ELEMENT}-{kvantum_state}",
                                   theme_directory / file_name, text_field["slice"])
        section = settings["LineEdit"]
        use_stretching_picture(section, KVANTUM_TEXT_FIELD_ELEMENT, text_field["slice"])
        # Stock themes may switch pictures for large fields.
        section.pop("frame.expandedElement", None)
        section.pop("interior.expandedElement", None)

    tabs = controls.get("tabs")
    if tabs is not None:
        # Kvantum's states of a tab: "toggled" is the selected one.
        states = {"normal": "normal", "focused": "normal", "pressed": "pressed",
                  "toggled": "selected", "disabled": "disabled"}
        for kvantum_state, our_state in states.items():
            file_name = tabs.get(our_state, tabs["normal"])
            picture.add_nine_parts(f"{KVANTUM_TAB_ELEMENT}-{kvantum_state}",
                                   theme_directory / file_name, tabs["slice"])
        section = settings["Tab"]
        use_stretching_picture(section, KVANTUM_TAB_ELEMENT, tabs["slice"])
        for side in ("top", "bottom"):
            section[f"text.margin.{side}"] = "0"
        text_color = kvantum_color(controls.get("text_color", "#000000"))
        for state in ("normal", "focus", "press"):
            section[f"text.{state}.color"] = text_color
        section["text.toggle.color"] = kvantum_color(tabs.get("selected_text_color", controls.get("text_color", "#000000")))
        section["text.bold"] = "false"

        general = settings["%General"]
        general["joined_inactive_tabs"] = str(tabs.get("joined", False)).lower()
        general["center_normal_tabs"] = str(tabs.get("centered", False)).lower()
        general["embedded_tabs"] = str(tabs.get("on_pane_edge", False)).lower()
        # The selected tab is a picture like the others, not a piece of the pane.
        general["attach_active_tab"] = "false"

        if "pane" in tabs:
            picture.add_nine_parts(f"{KVANTUM_TAB_ELEMENT}pane-normal",
                                   theme_directory / tabs["pane"], tabs["pane_slice"])
            use_stretching_picture(settings["TabFrame"], f"{KVANTUM_TAB_ELEMENT}pane", tabs["pane_slice"])
            settings["TabFrame"]["interior"] = "true"

    popup_button = controls.get("popup_button")
    if popup_button is not None:
        states = {"normal": "normal", "focused": "normal", "pressed": "pressed",
                  "toggled": "pressed", "disabled": "disabled"}
        for kvantum_state, our_state in states.items():
            file_name = popup_button.get(our_state, popup_button["normal"])
            picture.add_nine_parts(f"{KVANTUM_POPUP_ELEMENT}-{kvantum_state}",
                                   theme_directory / file_name, popup_button["slice"])
        section = settings["ComboBox"]
        use_stretching_picture(section, KVANTUM_POPUP_ELEMENT, popup_button["slice"])
        section.pop("frame.expandedElement", None)
        section.pop("interior.expandedElement", None)
        # The fixed strips are the text margin unless text_inset says otherwise.
        for side in ("top", "bottom", "left", "right"):
            section[f"text.margin.{side}"] = "0"
        left_strip = popup_button["slice"][3]
        if "text_inset" in popup_button:
            section["text.margin.left"] = str(max(0, popup_button["text_inset"] - left_strip))
        for state in ("normal", "focus", "press", "toggle"):
            section[f"text.{state}.color"] = kvantum_color(controls.get("text_color", "#000000"))

        if popup_button.get("includes_arrows", False):
            # The picture has the arrows; hide Kvantum's with an empty picture
            # (naming a missing one makes Kvantum draw its stock arrow).
            nothing = Image.new("RGBA", (1, 1), (0, 0, 0, 0))
            for state in ("normal", "focused", "pressed", "toggled", "disabled"):
                picture.add(f"{KVANTUM_POPUP_ELEMENT}nomark-{state}", nothing, 1, 1)
            section["indicator.element"] = f"{KVANTUM_POPUP_ELEMENT}nomark"
            section["indicator.size"] = "1"

    progress_bar = controls.get("progress_bar")
    if progress_bar is not None:
        picture.remove(r"progress-(normal|pattern-.*)(-.*)?")
        track_file = theme_directory / progress_bar["track"]
        picture.add_nine_parts("progress-normal", track_file, progress_bar["track_slice"])
        use_stretching_picture(settings["Progressbar"], "progress", progress_bar["track_slice"])
        for state in ("normal", "disabled", "normal-inactive"):
            picture.add_whole(f"progress-pattern-{state}", theme_directory / progress_bar["fill"])
        contents = settings["ProgressbarContents"]
        contents["frame"] = "false"
        contents["interior.element"] = "progress-pattern"
        general = settings["%General"]
        # Bar thickness from the track picture; fill inside its edge strips.
        general["progressbar_thickness"] = str(Image.open(track_file).size[1])
        general["spread_progressbar"] = "false"
        # Kvantum always writes the percentage on a bar whose program asks
        # for it; `shows_percentage` can only be honoured for GTK.

    slider = controls.get("slider")
    if slider is not None:
        picture.remove(r"slider-(normal|toggled|disabled)(-.*)?")
        picture.remove(r"slidercursor-.*")
        track_file = theme_directory / slider["track"]
        # "toggled" is the part of the groove before the knob; the theme
        # has one look for the whole groove.
        for state in ("normal", "toggled", "disabled"):
            picture.add_nine_parts(f"slider-{state}", track_file, slider["track_slice"])
        use_stretching_picture(settings["Slider"], "slider", slider["track_slice"])
        thumb_states = {"normal": "thumb", "focused": "thumb", "pressed": "thumb_pressed",
                        "disabled": "thumb_disabled"}
        for kvantum_state, our_key in thumb_states.items():
            picture.add_whole(f"slidercursor-{kvantum_state}",
                              theme_directory / slider.get(our_key, slider["thumb"]))
        thumb_size = Image.open(theme_directory / slider["thumb"]).size
        general = settings["%General"]
        general["slider_width"] = str(Image.open(track_file).size[1])
        general["slider_handle_width"] = str(thumb_size[0])
        general["slider_handle_length"] = str(thumb_size[1])

    tool_bar = controls.get("tool_bar")
    if tool_bar is not None:
        # Own name: the stock menu bar shares the tool bar's picture.
        top = 1 if "top_line" in tool_bar else 0
        bottom = 1 if "bottom_line" in tool_bar else 0
        tex_rel = controls.get("window_texture")
        tex_path = (theme_directory / tex_rel) if tex_rel else None
        bar_pattern_w = None
        if tex_path is not None and tex_path.is_file():
            src_img = Image.open(double_density(tex_path)).convert("RGBA")
            logical_w, _logical_h = Image.open(tex_path).size
            density = max(1, src_img.width // max(1, logical_w))
            crop_h = min(src_img.height, BAR_PICTURE_HEIGHT * density)
            bar_w = logical_w
            bar_pattern_w = bar_w
            bar = src_img.crop((0, 0, src_img.width, crop_h)).resize(
                (bar_w * density, BAR_PICTURE_HEIGHT * density), Image.Resampling.LANCZOS)
            # Subtle vertical bevel (top +4, bottom -6) and hairlines matching the window frame.
            px = bar.load()
            bh = bar.height
            for y in range(bh):
                t = y / max(1, bh - 1)
                shift = int(round((1.0 - t) * 4.0 - t * 6.0))
                if shift == 0:
                    continue
                for x in range(bar.width):
                    r, g, b, a = px[x, y]
                    px[x, y] = (
                        max(0, min(255, r + shift)),
                        max(0, min(255, g + shift)),
                        max(0, min(255, b + shift)),
                        a,
                    )
            bar_draw = ImageDraw.Draw(bar)
            if "top_line" in tool_bar:
                bar_draw.rectangle([0, 0, bar.width - 1, density - 1], fill=color_tuple(tool_bar["top_line"]))
            if "bottom_line" in tool_bar:
                bar_draw.rectangle(
                    [0, bar.height - density, bar.width - 1, bar.height - 1], fill=color_tuple(tool_bar["bottom_line"]))
            picture.add_nine_parts_of(f"{KVANTUM_TOOL_BAR_ELEMENT}-normal", bar,
                                      (bar_w, BAR_PICTURE_HEIGHT), [top, 0, bottom, 0])
            if "fill_inactive" in tool_bar:
                inactive_bar = Image.alpha_composite(bar, Image.new("RGBA", bar.size, (255, 255, 255, 72)))
                in_draw = ImageDraw.Draw(inactive_bar)
                if "top_line" in tool_bar:
                    in_draw.rectangle(
                        [0, 0, inactive_bar.width - 1, density - 1],
                        fill=color_tuple(tool_bar.get("top_line_inactive", tool_bar["top_line"])))
                if "bottom_line" in tool_bar:
                    in_draw.rectangle(
                        [0, inactive_bar.height - density, inactive_bar.width - 1, inactive_bar.height - 1],
                        fill=color_tuple(tool_bar.get("bottom_line_inactive", tool_bar["bottom_line"])))
                picture.add_nine_parts_of(f"{KVANTUM_TOOL_BAR_ELEMENT}-normal-inactive", inactive_bar,
                                          (bar_w, BAR_PICTURE_HEIGHT), [top, 0, bottom, 0])
        else:
            bar = filled_picture(BAR_PICTURE_WIDTH, BAR_PICTURE_HEIGHT, tool_bar["fill"],
                                 tool_bar.get("top_line"), tool_bar.get("bottom_line"))
            picture.add_nine_parts_of(f"{KVANTUM_TOOL_BAR_ELEMENT}-normal", bar,
                                      (BAR_PICTURE_WIDTH, BAR_PICTURE_HEIGHT), [top, 0, bottom, 0])
            # Kvantum uses "NAME-inactive" in inactive windows.
            if "fill_inactive" in tool_bar:
                inactive_bar = filled_picture(BAR_PICTURE_WIDTH, BAR_PICTURE_HEIGHT, tool_bar["fill_inactive"],
                                              tool_bar.get("top_line_inactive", tool_bar.get("top_line")),
                                              tool_bar.get("bottom_line_inactive", tool_bar.get("bottom_line")))
                picture.add_nine_parts_of(f"{KVANTUM_TOOL_BAR_ELEMENT}-normal-inactive", inactive_bar,
                                          (BAR_PICTURE_WIDTH, BAR_PICTURE_HEIGHT), [top, 0, bottom, 0])
        section = settings["Toolbar"]
        section["interior.element"] = KVANTUM_TOOL_BAR_ELEMENT
        section["frame.element"] = KVANTUM_TOOL_BAR_ELEMENT
        section["frame"] = "true"
        section["frame.top"] = str(top)
        section["frame.bottom"] = str(bottom)
        section["frame.left"] = "0"
        section["frame.right"] = "0"
        if bar_pattern_w is not None:
            section["interior.x.patternsize"] = str(bar_pattern_w)
            section["interior.y.patternsize"] = "0"
        # A stock theme with a dark bar has light text and icons on it.
        if "text_color" in controls:
            text_color = kvantum_color(controls["text_color"])
            for state in ("normal", "focus", "press", "toggle"):
                section[f"text.{state}.color"] = text_color
        # A menu bar inside the window is not part of the tool bar's fill.
        settings["%General"]["merge_menubar_with_toolbar"] = "false"

    selected_item = controls.get("selected_item")
    if selected_item is not None or "highlight_color" in controls:
        # "toggled" is selected, "pressed" clicked, "focused" hovered.
        picture.remove(r"itemview-(pressed|toggled|focused)(-.*)?")
        picture.remove(r"itemview-toggled-inactive(-.*)?")
        sel_fill_hex = (
            selected_item["fill"][0]
            if selected_item is not None and selected_item.get("fill")
            else rgba_hex(hi_rgba)
        )
        sel_fill_rgba = color_tuple(sel_fill_hex)
        hover_fill_rgba = (
            color_tuple(selected_item["hover_fill"][0])
            if selected_item is not None and selected_item.get("hover_fill")
            else ((255, 255, 255, 20) if dark else (0, 0, 0, 12))
        )
        inactive_sel_rgba = blend_rgba(sel_fill_rgba, win_rgba, 0.32)
        pill_logical = (24, 24)
        pill_edges = [7, 7, 7, 7]
        selected_pill = rounded_pill_picture(24, 24, 6, sel_fill_rgba, inset_x=2, inset_y=1, scale=2)
        inactive_pill = rounded_pill_picture(24, 24, 6, inactive_sel_rgba, inset_x=2, inset_y=1, scale=2)
        hover_pill = rounded_pill_picture(24, 24, 6, hover_fill_rgba, inset_x=2, inset_y=1, scale=2)
        for state in ("toggled", "pressed"):
            picture.add_nine_parts_of(f"itemview-{state}", selected_pill, pill_logical, pill_edges)
        picture.add_nine_parts_of("itemview-toggled-inactive", inactive_pill, pill_logical, pill_edges)
        picture.add_nine_parts_of("itemview-focused", hover_pill, pill_logical, pill_edges)

        section = ensure_section(settings, "ItemView")
        top, right, bottom, left = pill_edges
        section["frame"] = "true"
        section["frame.element"] = "itemview"
        section["interior.element"] = "itemview"
        section["frame.top"] = str(top)
        section["frame.right"] = str(right)
        section["frame.bottom"] = str(bottom)
        section["frame.left"] = str(left)
        section["frame.expansion"] = "0"
        section["text.margin"] = "true"
        section["text.margin.top"] = "2"
        section["text.margin.bottom"] = "2"
        section["text.margin.left"] = "6"
        section["text.margin.right"] = "6"
        normal_text_kv = kvantum_color(rgba_hex(text_rgba))
        muted_text_kv = kvantum_color(rgba_hex(muted_text_rgba))
        sel_text_kv = kvantum_color(
            selected_item["text_color"]
            if selected_item is not None and "text_color" in selected_item
            else rgba_hex(hi_text_rgba)
        )
        section["text.normal.color"] = normal_text_kv
        section["text.focus.color"] = normal_text_kv
        section["text.normal.inactive.color"] = muted_text_kv
        section["text.toggle.color"] = sel_text_kv
        section["text.press.color"] = sel_text_kv
        section["text.toggle.inactive.color"] = sel_text_kv

    # Finder-style sidebar surface (Dock & DockTitle).
    dock_img = dock_surface_picture(16, 16, sidebar_rgba, divider_rgba, scale=2)
    picture.add_nine_parts_of(f"{KVANTUM_DOCK_ELEMENT}-normal", dock_img, (16, 16), [1, 1, 1, 1])
    dock_sec = ensure_section(settings, "Dock")
    dock_sec["frame"] = "true"
    dock_sec["interior"] = "true"
    dock_sec["frame.element"] = KVANTUM_DOCK_ELEMENT
    dock_sec["interior.element"] = KVANTUM_DOCK_ELEMENT
    for side in ("top", "right", "bottom", "left"):
        dock_sec[f"frame.{side}"] = "1"
    dock_sec["frame.expansion"] = "0"

    dock_title_sec = ensure_section(settings, "DockTitle")
    dock_title_sec["frame"] = "false"
    dock_title_sec["interior"] = "false"
    dock_title_sec["text.bold"] = "true"
    muted_kv = kvantum_color(rgba_hex(muted_text_rgba))
    text_kv = kvantum_color(rgba_hex(text_rgba))
    dock_title_sec["text.normal.color"] = muted_kv
    dock_title_sec["text.focus.color"] = text_kv
    dock_title_sec["text.normal.inactive.color"] = muted_kv

    # Flat Finder-style column headers (HeaderSection).
    hdr_edges = [2, 2, 2, 2]
    hdr_states = {
        "normal": base_rgba,
        "focused": blend_rgba(base_rgba, text_rgba, 0.04),
        "pressed": blend_rgba(base_rgba, text_rgba, 0.08),
    }
    for state, fill in hdr_states.items():
        hdr_img = header_section_picture(16, 24, fill, divider_rgba, scale=2)
        picture.add_nine_parts_of(f"{KVANTUM_HEADER_ELEMENT}-{state}", hdr_img, (16, 24), hdr_edges)
    hdr_sec = ensure_section(settings, "HeaderSection")
    hdr_sec["frame"] = "true"
    hdr_sec["interior"] = "true"
    hdr_sec["frame.element"] = KVANTUM_HEADER_ELEMENT
    hdr_sec["interior.element"] = KVANTUM_HEADER_ELEMENT
    for side in ("top", "right", "bottom", "left"):
        hdr_sec[f"frame.{side}"] = "2"
    hdr_sec["frame.expansion"] = "0"
    hdr_sec["text.margin.top"] = "4"
    hdr_sec["text.margin.bottom"] = "4"
    hdr_sec["text.margin.left"] = "8"
    hdr_sec["text.margin.right"] = "8"
    hdr_sec["text.normal.color"] = muted_kv
    hdr_sec["text.focus.color"] = text_kv
    hdr_sec["text.press.color"] = text_kv
    hdr_sec["text.bold"] = "false"

    # Hairline Splitter without dotted KDE grip.
    splitter_sec = ensure_section(settings, "Splitter")
    splitter_sec["indicator.size"] = "0"
    splitter_sec["frame"] = "false"
    splitter_sec["interior"] = "false"

    # Clean overlay ScrollbarSlider without middle grip dots.
    nothing = Image.new("RGBA", (1, 1), (0, 0, 0, 0))
    for state in ("normal", "focused", "pressed"):
        picture.add(f"{KVANTUM_NO_GRIP_ELEMENT}-{state}", nothing, 1, 1)
    if sb_era == "aqua":
        scroll_edges = [5, 3, 5, 3]
        for state in ("normal", "focused", "pressed"):
            s_img = aqua_scroll_pill_picture(12, 24, 5, hi_rgba, state=state, inset_x=1, inset_y=1, scale=2)
            picture.add_nine_parts_of(f"{KVANTUM_SCROLL_ELEMENT}-{state}", s_img, (12, 24), scroll_edges)
    elif sb_era == "mountain-lion":
        scroll_edges = [5, 3, 5, 3]
        scroll_fills = {
            "normal": (0, 0, 0, 86),
            "focused": (0, 0, 0, 128),
            "pressed": (0, 0, 0, 168),
        }
        for state, fill in scroll_fills.items():
            s_img = rounded_pill_picture(12, 24, 4, fill, inset_x=2, inset_y=1, scale=2)
            picture.add_nine_parts_of(f"{KVANTUM_SCROLL_ELEMENT}-{state}", s_img, (12, 24), scroll_edges)
    else:
        scroll_edges = [5, 3, 5, 3]
        scroll_fills = {
            "normal": (255, 255, 255, 72) if dark else (0, 0, 0, 56),
            "focused": (255, 255, 255, 118) if dark else (0, 0, 0, 96),
            "pressed": (255, 255, 255, 150) if dark else (0, 0, 0, 128),
        }
        for state, fill in scroll_fills.items():
            s_img = rounded_pill_picture(12, 24, 4, fill, inset_x=2, inset_y=1, scale=2)
            picture.add_nine_parts_of(f"{KVANTUM_SCROLL_ELEMENT}-{state}", s_img, (12, 24), scroll_edges)
    scroll_sec = ensure_section(settings, "ScrollbarSlider")
    scroll_sec["frame"] = "true"
    scroll_sec["interior"] = "true"
    scroll_sec["frame.element"] = KVANTUM_SCROLL_ELEMENT
    scroll_sec["interior.element"] = KVANTUM_SCROLL_ELEMENT
    scroll_sec["frame.top"] = "5"
    scroll_sec["frame.bottom"] = "5"
    scroll_sec["frame.left"] = "3"
    scroll_sec["frame.right"] = "3"
    scroll_sec["indicator.element"] = KVANTUM_NO_GRIP_ELEMENT
    scroll_sec["indicator.size"] = "0"
    scroll_sec["frame.expansion"] = "0"

    if "checkbox" in controls:
        # Checkboxes and radio buttons are drawn at this size.
        box = Image.open(theme_directory / controls["checkbox"]["off"]["normal"]).size
        settings["%General"]["check_size"] = str(box[0])

    kvantum_directory = output_directory / "share" / "themes" / APP_THEME_NAME / "Kvantum"
    kvantum_directory.mkdir(parents=True, exist_ok=True)
    picture.write(kvantum_directory / f"{APP_THEME_NAME}.svg")
    with open(kvantum_directory / f"{APP_THEME_NAME}.kvconfig", "w") as file:
        settings.write(file, space_around_delimiters=False)

    # The user's own ~/.config/Kvantum/ choice still wins over this.
    choice_directory = output_directory / "xdg" / "Kvantum"
    choice_directory.mkdir(parents=True, exist_ok=True)
    (choice_directory / "kvantum.kvconfig").write_text(f"[General]\ntheme={APP_THEME_NAME}\n")
    return True


# --- GTK -----------------------------------------------------------------------

# GTK's built-in theme, at different resource paths per major version.
GTK_BASE_IMPORT = {
    "gtk-3.0": '@import url("resource:///org/gtk/libgtk/theme/Adwaita/gtk-contained.css");',
    "gtk-4.0": '@import url("resource:///org/gtk/libgtk/theme/Default/Default-light.css");',
}
# Its dark variant, for themes with [controls] dark.
GTK_DARK_BASE_IMPORT = {
    "gtk-3.0": '@import url("resource:///org/gtk/libgtk/theme/Adwaita/gtk-contained-dark.css");',
    "gtk-4.0": '@import url("resource:///org/gtk/libgtk/theme/Default/Default-dark.css");',
}

# How each toolkit version writes "this picture, or that one on a dense screen".
# Both GTK 3 and GTK 4 parse `-gtk-scaled(...)` (GTK 4 does not support CSS `image-set`).
def gtk_picture(version, file_name):
    stem, dot, extension = file_name.rpartition(".")
    return f'-gtk-scaled(url("assets/{file_name}"), url("assets/{stem}@2x.{extension}"))'


def middle_name(file_name):
    """The name of the picture that holds another picture's middle part."""
    stem, dot, extension = file_name.rpartition(".")
    return f"{stem}-middle.{extension}"


def cut_middles(assets_directory, middles):
    """Cuts the middle out of stretching pictures, at both densities.

    `middles` is a list of (file name, [top, right, bottom, left]).
    """
    for file_name, (top, right, bottom, left) in middles:
        stem, dot, extension = file_name.rpartition(".")
        for density, suffix in ((1, ""), (2, "@2x")):
            source = assets_directory / f"{stem}{suffix}.{extension}"
            if not source.is_file():
                continue
            image = Image.open(source).convert("RGBA")
            box = (left * density, top * density,
                   image.width - right * density, image.height - bottom * density)
            middle_stem = middle_name(file_name).rpartition(".")[0]
            image.crop(box).save(assets_directory / f"{middle_stem}{suffix}.{extension}")


def gtk_css_color(value):
    """Converts #rrggbbaa hex colours to CSS rgba() for GTK 3/4 compatibility."""
    if not isinstance(value, str):
        return value
    s = value.strip()
    if s.startswith("#") and len(s) == 9:
        try:
            r = int(s[1:3], 16)
            g = int(s[3:5], 16)
            b = int(s[5:7], 16)
            a = int(s[7:9], 16) / 255.0
            return f"rgba({r}, {g}, {b}, {a:.3f})"
        except ValueError:
            return s
    return s


def _is_transparent_color(value):
    if not isinstance(value, str):
        return True
    s = value.strip().lower()
    return (s.startswith("#") and len(s) == 9 and s.endswith("00")) or s == "transparent"


def gtk_fill_css(fill_spec, fallback_color=None):
    """Returns CSS background declarations for a theme fill dict or fallback colour."""
    if isinstance(fill_spec, dict):
        if "color" in fill_spec:
            return [
                f"  background-color: {gtk_css_color(fill_spec['color'])};",
                "  background-image: none;",
            ]
        grad = fill_spec.get("gradient")
        if isinstance(grad, list) and len(grad) >= 2:
            positions = fill_spec.get("positions")
            stops = []
            for idx, col in enumerate(grad):
                css_col = gtk_css_color(col)
                if isinstance(positions, list) and idx < len(positions):
                    stops.append(f"{css_col} {positions[idx] * 100:g}%")
                else:
                    stops.append(css_col)
            return [
                f"  background-color: {gtk_css_color(grad[0])};",
                f"  background-image: linear-gradient(to bottom, {', '.join(stops)});",
            ]
    if fallback_color:
        return [
            f"  background-color: {gtk_css_color(fallback_color)};",
            "  background-image: none;",
        ]
    return []


def gtk_css(theme, theme_directory, version):
    """The CSS for one GTK version; returns (text, middles for cut_middles())."""
    controls = theme["controls"]
    middles = []
    lines = [
        "/* Written by make_app_theme.py from the desktop theme. Do not edit. */",
        (GTK_DARK_BASE_IMPORT if controls.get("dark", False) else GTK_BASE_IMPORT)[version],
        "",
    ]

    window_tex_rel = controls.get("window_texture")
    window_tex_path = (theme_directory / window_tex_rel) if window_tex_rel else None
    has_window_texture = window_tex_path is not None and window_tex_path.is_file()

    if "window_color" in controls:
        text_rule = f" color: {controls['text_color']};" if "text_color" in controls else ""
        if has_window_texture:
            tex_name = window_tex_path.name
            tex_w, tex_h = Image.open(window_tex_path).size
            lines += [
                "window, dialog, .background {",
                f"  background-color: {controls['window_color']};",
                f"  background-image: {gtk_picture(version, tex_name)};",
                f"  background-size: {tex_w}px {tex_h}px;",
                "  background-repeat: repeat;",
                *([f"  color: {controls['text_color']};"] if "text_color" in controls else []),
                "}",
                "headerbar, toolbar {",
                f"  background-image: {gtk_picture(version, tex_name)};",
                f"  background-size: {tex_w}px {tex_h}px;",
                "  background-repeat: repeat;",
                "}",
                *(
                    [f"treeview.view, textview, textview text, entry {{ background-color: {controls['base_color']}; background-image: none; }}"]
                    if "base_color" in controls
                    else []
                ),
                "",
            ]
        else:
            lines += [
                f"window, dialog, .background {{ background-color: {controls['window_color']};{text_rule} }}",
                "",
            ]

    if "highlight_color" in controls:
        selected_text = controls.get("highlight_text_color", "#ffffff")
        lines += [
            f"selection, *:selected {{ background-color: {controls['highlight_color']}; color: {selected_text}; }}",
            "",
        ]

    # Style GTK 3/4 CSD headerbars / titlebars from [window.titlebar] so apps
    # such as Chromium PWAs (under "Use GTK") get era-matched titlebar chrome.
    titlebar = theme.get("window", {}).get("titlebar", {})
    tool_bar = controls.get("tool_bar")
    fallback_tb_bg = (
        tool_bar["fill"][0]
        if isinstance(tool_bar, dict) and tool_bar.get("fill")
        else controls.get("window_color")
    )

    def headerbar_block(selectors, bg_spec, title_col, sep_list, hi_list):
        decls = []
        if not has_window_texture:
            decls += gtk_fill_css(bg_spec, fallback_color=fallback_tb_bg)
        if title_col:
            decls.append(f"  color: {gtk_css_color(title_col)};")
        sep_col = sep_list[-1] if isinstance(sep_list, list) and sep_list else None
        if sep_col and not _is_transparent_color(sep_col):
            decls.append(f"  border-bottom: 1px solid {gtk_css_color(sep_col)};")
        hi_col = hi_list[0] if isinstance(hi_list, list) and hi_list else None
        if hi_col and not _is_transparent_color(hi_col):
            decls.append(f"  box-shadow: inset 0 1px {gtk_css_color(hi_col)};")
        if not decls:
            return []
        block = [f"{', '.join(selectors)} {{"] + decls + ["}"]
        if title_col:
            title_sels = [f"{sel} .title" for sel in selectors]
            block.append(f"{', '.join(title_sels)} {{ color: {gtk_css_color(title_col)}; }}")
        return block

    active_hb_sels = ["headerbar", ".titlebar", "headerbar.titlebar", "headerbar.default-decoration"]
    backdrop_hb_sels = [f"{sel}:backdrop" for sel in active_hb_sels]
    active_title_col = titlebar.get("title_color") or controls.get("text_color")
    inactive_title_col = titlebar.get("title_color_inactive") or active_title_col
    active_sep = titlebar.get("separator", [])
    inactive_sep = titlebar.get("separator_inactive", active_sep)
    active_hi = titlebar.get("highlight", [])
    inactive_hi = titlebar.get("highlight_inactive", active_hi)
    hb_lines = headerbar_block(active_hb_sels, titlebar.get("background"), active_title_col, active_sep, active_hi)
    hb_lines += headerbar_block(
        backdrop_hb_sels,
        titlebar.get("background_inactive", titlebar.get("background")),
        inactive_title_col,
        inactive_sep,
        inactive_hi,
    )
    if hb_lines:
        lines += hb_lines + [""]

    # Libadwaita (GTK 4) reads named @define-color tokens rather than GTK 3's
    # theme_bg_color / theme_fg_color, so provide them from [controls].
    if version == "gtk-4.0":
        adw_colors = []
        if "window_color" in controls:
            tool_bar = controls.get("tool_bar")
            header_bg = tool_bar["fill"][0] if tool_bar and tool_bar.get("fill") else controls["window_color"]
            adw_colors.append(f"@define-color window_bg_color {controls['window_color']};")
            adw_colors.append(f"@define-color headerbar_bg_color {header_bg};")
            adw_colors.append(f"@define-color sidebar_bg_color {controls['window_color']};")
        if "text_color" in controls:
            adw_colors.append(f"@define-color window_fg_color {controls['text_color']};")
            adw_colors.append(f"@define-color view_fg_color {controls['text_color']};")
            adw_colors.append(f"@define-color headerbar_fg_color {controls['text_color']};")
            adw_colors.append(f"@define-color sidebar_fg_color {controls['text_color']};")
        if "base_color" in controls:
            adw_colors.append(f"@define-color view_bg_color {controls['base_color']};")
        if "highlight_color" in controls:
            selected_text = controls.get("highlight_text_color", "#ffffff")
            adw_colors.append(f"@define-color accent_bg_color {controls['highlight_color']};")
            adw_colors.append(f"@define-color accent_fg_color {selected_text};")
            adw_colors.append(f"@define-color accent_color {controls['highlight_color']};")
        if adw_colors:
            lines += adw_colors + [""]

    def stretching_rule(selector, file_name, slice_edges, more=()):
        """A rule that draws a node as a picture with fixed edge strips.

        GTK 3 ignores border-image's "fill", so the middle is cut out as a
        picture of its own and stretched as the background.
        """
        top, right, bottom, left = slice_edges
        edges = f"{top} {right} {bottom} {left}"
        widths = f"{top}px {right}px {bottom}px {left}px"
        name = Path(file_name).name
        middles.append((name, slice_edges))
        return [
            f"{selector} {{",
            f"  background: {gtk_picture(version, middle_name(name))} no-repeat;",
            "  background-size: 100% 100%;",
            "  background-origin: padding-box;",
            "  background-clip: padding-box;",
            "  box-shadow: none;",
            "  border-radius: 0;",
            "  border-style: solid;",
            f"  border-width: {widths};",
            f"  border-image: {gtk_picture(version, name)} {edges} fill / {widths} stretch;",
            *[f"  {line}" for line in more],
            "}",
            "",
        ]

    def picture_size(file_name):
        return Image.open(theme_directory / file_name).size

    text_field = controls.get("text_field")
    if text_field is not None:
        lines += stretching_rule("entry", text_field["normal"], text_field["slice"])
        if "disabled" in text_field:
            lines += stretching_rule("entry:disabled", text_field["disabled"], text_field["slice"])

    # [controls.tabs] is Kvantum-only: one border image per tab left gaps
    # and stray edges in GTK, so GTK keeps its stock tabs.

    popup_button = controls.get("popup_button")
    if popup_button is not None:
        more = ["padding: 0;", f"color: {controls.get('text_color', '#000000')};"]
        if "text_inset" in popup_button:
            left_strip = popup_button["slice"][3]
            more[0] = f"padding: 0 0 0 {max(0, popup_button['text_inset'] - left_strip)}px;"
        # No taller than the text: the arrows in the picture would stretch.
        more.append("min-height: 0;")
        box = "combobox button.combo"
        lines += stretching_rule(box, popup_button["normal"], popup_button["slice"], more)
        if "pressed" in popup_button:
            lines += stretching_rule(f"{box}:active, {box}:checked", popup_button["pressed"],
                                     popup_button["slice"], more)
        if "disabled" in popup_button:
            lines += stretching_rule(f"{box}:disabled", popup_button["disabled"],
                                     popup_button["slice"], more)
        if popup_button.get("includes_arrows", False):
            lines += [f"{box} arrow {{ -gtk-icon-source: none; min-width: 0; min-height: 0; }}", ""]

    progress_bar = controls.get("progress_bar")
    if progress_bar is not None:
        track_height = picture_size(progress_bar["track"])[1]
        fill_width, fill_height = picture_size(progress_bar["fill"])
        top, right, bottom, left = progress_bar["track_slice"]
        # Horizontal bars only: the pictures are not turned for upright ones.
        lines += stretching_rule("progressbar.horizontal trough", progress_bar["track"],
                                 progress_bar["track_slice"],
                                 [f"min-height: {track_height - top - bottom}px;", "padding: 0;"])
        if not progress_bar.get("shows_percentage", True):
            lines += ["progressbar text { opacity: 0; }", ""]
        lines += [
            "progressbar.horizontal progress {",
            f"  background: {gtk_picture(version, Path(progress_bar['fill']).name)} repeat-x;",
            f"  background-size: {fill_width}px {fill_height}px;",
            f"  min-height: {fill_height}px;",
            "  border: none;",
            "  border-radius: 0;",
            "  box-shadow: none;",
            "  margin: 0;",
            "}",
            "",
        ]

    slider = controls.get("slider")
    if slider is not None:
        track_height = picture_size(slider["track"])[1]
        top, right, bottom, left = slider["track_slice"]
        lines += stretching_rule("scale.horizontal trough", slider["track"], slider["track_slice"],
                                 [f"min-height: {track_height - top - bottom}px;", "margin: 0;"])
        # The part of the groove before the knob has no look of its own.
        lines += ["scale.horizontal highlight { background: none; border: none; }", ""]

        def thumb_rule(selector, key):
            width, height = picture_size(slider["thumb"])
            name = Path(slider.get(key, slider["thumb"])).name
            return [
                f"{selector} {{",
                f"  background: {gtk_picture(version, name)} center / {width}px {height}px no-repeat;",
                f"  min-width: {width}px;",
                f"  min-height: {height}px;",
                # Centre the knob on the groove.
                f"  margin: -{(height - track_height) // 2}px;",
                "  border: none;",
                "  box-shadow: none;",
                "}",
                "",
            ]

        lines += thumb_rule("scale slider", "thumb")
        lines += thumb_rule("scale slider:active", "thumb_pressed")
        lines += thumb_rule("scale slider:disabled", "thumb_disabled")

    tool_bar = controls.get("tool_bar")
    if tool_bar is not None:
        fill = tool_bar["fill"]
        lines += ["toolbar, .toolbar {"]
        if not has_window_texture:
            lines += [f"  background-image: linear-gradient(to bottom, {fill[0]}, {fill[-1]});"]
        if "top_line" in tool_bar:
            lines += [f"  border-top: 1px solid {tool_bar['top_line']};"]
        if "bottom_line" in tool_bar:
            lines += [f"  border-bottom: 1px solid {tool_bar['bottom_line']};"]
        lines += ["}", ""]
        # "backdrop" is GTK's inactive window state.
        if "fill_inactive" in tool_bar:
            inactive_fill = tool_bar["fill_inactive"]
            lines += ["toolbar:backdrop, .toolbar:backdrop {"]
            if not has_window_texture:
                lines += [f"  background-image: linear-gradient(to bottom, {inactive_fill[0]}, {inactive_fill[-1]});"]
            if "bottom_line_inactive" in tool_bar:
                lines += [f"  border-bottom: 1px solid {tool_bar['bottom_line_inactive']};"]
            lines += ["}", ""]

    selected_item = controls.get("selected_item")
    if selected_item is not None:
        items = "row:selected, treeview.view:selected, iconview:selected, flowboxchild:selected"
        fill = selected_item["fill"]
        lines += [f"{items} {{"]
        lines += [f"  background-image: linear-gradient(to bottom, {fill[0]}, {fill[-1]});"]
        edge_lines = []
        if "top_line" in selected_item:
            edge_lines.append(f"inset 0 1px {selected_item['top_line']}")
        if "bottom_line" in selected_item:
            edge_lines.append(f"inset 0 -1px {selected_item['bottom_line']}")
        if edge_lines:
            lines += [f"  box-shadow: {', '.join(edge_lines)};"]
        if "text_color" in selected_item:
            lines += [f"  color: {selected_item['text_color']};"]
        lines += ["}", ""]

    button = controls.get("button")
    if button is not None:
        def button_rule(selector, state):
            more = ["padding: 0;", f"color: {controls.get('text_color', '#000000')};"]
            return stretching_rule(selector, button[state], button["slice"], more)

        # Only plain text buttons; those inside other controls keep stock.
        lines += button_rule("button.text-button", "normal")
        lines += button_rule("button.text-button:active, button.text-button:checked", "pressed")
        lines += button_rule("button.text-button:disabled", "disabled")
        lines += button_rule("button.text-button.suggested-action, button.text-button.default", "default")
        lines += button_rule("button.text-button.suggested-action:active, button.text-button.default:active",
            "default_pressed")
        lines.append("")

    # GTK 3 calls the boxes "check" and "radio"; GTK 4 kept the names.
    for kind, node in (("checkbox", "check"), ("radio", "radio")):
        indicator = controls.get(kind)
        if indicator is None:
            continue
        width, height = indicator["size"]

        def indicator_rule(selector, states, state):
            name = Path(states.get(state, states["normal"])).name
            return [
                f"{selector} {{",
                "  background: none; border: none; box-shadow: none;",
                f"  min-width: {width}px; min-height: {height}px;",
                f"  -gtk-icon-source: {gtk_picture(version, name)};",
                "}",
            ]

        for value, pseudo_class in (("off", ""), ("on", ":checked"), ("mixed", ":indeterminate")):
            states = indicator.get(value)
            if states is None:
                continue
            lines += indicator_rule(f"{node}{pseudo_class}", states, "normal")
            lines += indicator_rule(f"{node}{pseudo_class}:active", states, "pressed")
            lines += indicator_rule(f"{node}{pseudo_class}:disabled", states, "disabled")
        lines.append("")

    # Client-side window controls (GTK 3 titlebuttons and GTK 4 / libadwaita
    # windowcontrols) styled with the theme's [window.buttons] traffic lights.
    window_buttons = theme.get("window", {}).get("buttons", {})
    if any(kind in window_buttons for kind in ("close", "minimize", "maximize")):
        btn_w, btn_h = window_buttons.get("size", [16, 16])
        spacing = window_buttons.get("spacing", 4)
        hover_together = window_buttons.get("hover_together", False)

        if version == "gtk-4.0":
            # Match libadwaita's 5-class selector specificity on windowcontrols > button
            # (...:not(.raised):not(.suggested-action):not(.destructive-action):not(.opaque).image-button)
            # without !important (unsupported in GTK CSS).
            wc_btn = (
                "windowcontrols > button.image-button"
                ":not(.raised):not(.suggested-action):not(.destructive-action):not(.opaque)"
            )
            hb_tb = "headerbar button.titlebutton:not(.appmenu)"
            lines += [
                f"headerbar windowcontrols, windowcontrols {{ border-spacing: {spacing}px; }}",
                f"headerbar.default-decoration windowcontrols > button, headerbar {wc_btn}, {wc_btn}, {hb_tb}, .titlebar button.titlebutton:not(.appmenu) {{",
                f"  min-width: {btn_w}px;",
                f"  min-height: {btn_h}px;",
                "  padding: 0;",
                "  margin: 0;",
                "  border: none;",
                "  border-image: none;",
                "  border-radius: 0;",
                "  box-shadow: none;",
                "  color: transparent;",
                "  text-shadow: none;",
                "}",
                "headerbar.default-decoration windowcontrols > button > image, headerbar windowcontrols > button > image, windowcontrols > button > image, headerbar button.titlebutton image, .titlebar button.titlebutton image {",
                "  opacity: 0;",
                "  min-width: 0;",
                "  min-height: 0;",
                "  padding: 0;",
                "  margin: 0;",
                "  background: none;",
                "  box-shadow: none;",
                "}",
                "",
            ]
        else:
            def margin_lr(left, right):
                if left == 0 and right == 0:
                    return "0"
                if left == right:
                    return f"0 {left}px"
                right_s = f"{right}px" if right else "0"
                left_s = f"{left}px" if left else "0"
                return f"0 {right_s} 0 {left_s}"

            # Real GTK 3 GtkHeaderBar has built-in spacing = 6px between buttons.
            btn_w_i = int(round(btn_w))
            spacing_i = int(round(spacing))
            gtk3_delta = max(0, spacing_i - 6)
            gtk3_ml = gtk3_delta // 2
            gtk3_mr = gtk3_delta - gtk3_ml
            lines += [
                "headerbar.default-decoration button.titlebutton, .titlebar.default-decoration button.titlebutton, headerbar button.titlebutton:not(.appmenu), .titlebar button.titlebutton:not(.appmenu) {",
                f"  min-width: {btn_w}px;",
                f"  min-height: {btn_h}px;",
                "  padding: 0;",
                f"  margin: {margin_lr(gtk3_ml, gtk3_mr)};",
                "  border: none;",
                "  border-image: none;",
                "  border-radius: 0;",
                "  box-shadow: none;",
                "  color: transparent;",
                "  text-shadow: none;",
                "  -gtk-icon-shadow: none;",
                "}",
                "headerbar button.titlebutton image, .titlebar button.titlebutton image {",
                "  opacity: 0;",
                "  min-width: 0;",
                "  min-height: 0;",
                "  padding: 0;",
                "  margin: 0;",
                "  background: none;",
                "}",
            ]
            # Chromium's NavButtonProviderGtk uses a synthetic `windowcontrols`
            # node on GTK 3, hardcodes kHeaderSpacing = 6, and measures 16px
            # symbolic icons inside the hidden `image` child.
            cr_delta = spacing_i - 6
            cr_ml = cr_delta // 2
            cr_mr = cr_delta - cr_ml
            lines += [
                "headerbar.default-decoration windowcontrols > button.titlebutton, headerbar.header-bar windowcontrols > button.titlebutton, headerbar windowcontrols > button.titlebutton:not(.appmenu) {",
                f"  margin: {margin_lr(cr_ml, cr_mr)};",
                "}",
            ]
            img_inset = max(0, (16 - btn_w_i + 1) // 2)
            if img_inset > 0:
                lines += [
                    "headerbar.default-decoration windowcontrols > button.titlebutton image, headerbar.header-bar windowcontrols > button.titlebutton image, headerbar windowcontrols > button.titlebutton image {",
                    f"  margin: 0 -{img_inset}px;",
                    "}",
                ]
            lines.append("")

        for kind in ("close", "minimize", "maximize"):
            kind_table = window_buttons.get(kind)
            if not isinstance(kind_table, dict):
                continue

            def btn_rule(selectors, state_key):
                spec = kind_table.get(state_key)
                if not isinstance(spec, dict) or "image" not in spec:
                    return []
                img_name = Path(spec["image"]).name
                return [
                    f"{', '.join(selectors)} {{",
                    f"  background: {gtk_picture(version, img_name)} center / {btn_w}px {btn_h}px no-repeat;",
                    "}",
                ]

            classes = ("maximize", "restore") if kind == "maximize" else (kind,)
            if version == "gtk-4.0":
                bases = []
                hover_sels = []
                hover_backdrop = []
                for cls in classes:
                    bases += [
                        f"headerbar windowcontrols > button.image-button.{cls}:not(.raised):not(.suggested-action):not(.destructive-action):not(.opaque)",
                        f"windowcontrols > button.image-button.{cls}:not(.raised):not(.suggested-action):not(.destructive-action):not(.opaque)",
                        f"headerbar button.titlebutton.{cls}:not(.appmenu)",
                    ]
                    if hover_together:
                        hover_sels += [
                            f"headerbar windowcontrols:hover > button.image-button.{cls}:not(.raised):not(.suggested-action):not(.destructive-action):not(.opaque)",
                            f"windowcontrols:hover > button.image-button.{cls}:not(.raised):not(.suggested-action):not(.destructive-action):not(.opaque)",
                        ]
                        hover_backdrop += [
                            f"headerbar windowcontrols:hover > button.image-button.{cls}:not(.raised):not(.suggested-action):not(.destructive-action):not(.opaque):backdrop",
                            f"windowcontrols:hover > button.image-button.{cls}:not(.raised):not(.suggested-action):not(.destructive-action):not(.opaque):backdrop",
                        ]
                hover_sels += [f"{b}:hover" for b in bases]
                hover_backdrop += [f"{b}:backdrop:hover" for b in bases]
            else:
                bases = []
                for cls in classes:
                    bases += [
                        f"headerbar button.titlebutton.{cls}:not(.appmenu)",
                        f".titlebar button.titlebutton.{cls}:not(.appmenu)",
                    ]
                hover_sels = [f"{b}:hover" for b in bases]
                hover_backdrop = [f"{b}:backdrop:hover" for b in bases]

            lines += btn_rule(bases, "normal")
            lines += btn_rule([f"{b}:backdrop" for b in bases], "inactive")
            lines += btn_rule(hover_sels + hover_backdrop, "hover")
            lines += btn_rule([f"{b}:active" for b in bases] + [f"{b}:active:backdrop" for b in bases], "pressed")
            lines += btn_rule([f"{b}:disabled" for b in bases] + [f"{b}:disabled:backdrop" for b in bases], "disabled")
            lines.append("")

    # Era-matched scrollbars (no stepper buttons).
    sb_era = scrollbar_era(theme, theme_directory)
    dark = is_dark_controls(controls)
    if sb_era == "aqua":
        hi_rgb = color_tuple(controls.get("highlight_color", "#2b79e8"))[:3]
        def _hex(rgb):
            return f"#{rgb[0]:02x}{rgb[1]:02x}{rgb[2]:02x}"
        b_col = _hex(_mix_rgb(hi_rgb, (0, 0, 0), 0.24))
        n0, n1, n2, n3 = (_hex(_mix_rgb(hi_rgb, (255, 255, 255), 0.38)),
                          _hex(_mix_rgb(hi_rgb, (255, 255, 255), 0.12)),
                          _hex(hi_rgb),
                          _hex(_mix_rgb(hi_rgb, (255, 255, 255), 0.20)))
        h0, h1, h2, h3 = (_hex(_mix_rgb(hi_rgb, (255, 255, 255), 0.48)),
                          _hex(_mix_rgb(hi_rgb, (255, 255, 255), 0.20)),
                          _hex(_mix_rgb(hi_rgb, (255, 255, 255), 0.10)),
                          _hex(_mix_rgb(hi_rgb, (255, 255, 255), 0.30)))
        p0, p1, p2, p3 = (_hex(_mix_rgb(hi_rgb, (255, 255, 255), 0.22)),
                          _hex(_mix_rgb(hi_rgb, (0, 0, 0), 0.08)),
                          _hex(_mix_rgb(hi_rgb, (0, 0, 0), 0.18)),
                          _hex(hi_rgb))
        lines += [
            "scrollbar, scrollbar trough { background-image: linear-gradient(to right, #e8eaef, #f8f9fb, #f2f4f8); border: 1px solid #c4c7ce; border-radius: 6px; }",
            "scrollbar.horizontal, scrollbar.horizontal trough { background-image: linear-gradient(to bottom, #e8eaef, #f8f9fb, #f2f4f8); }",
            "scrollbar button { min-width: 0; min-height: 0; padding: 0; border: none; background: none; -gtk-icon-source: none; }",
            f"scrollbar slider {{ min-width: 8px; min-height: 8px; margin: 1px; border: 1px solid {b_col}; border-radius: 5px; background-image: linear-gradient(to right, {n0}, {n1} 42%, {n2} 55%, {n3}); }}",
            f"scrollbar.horizontal slider {{ background-image: linear-gradient(to bottom, {n0}, {n1} 42%, {n2} 55%, {n3}); }}",
            f"scrollbar slider:hover {{ background-image: linear-gradient(to right, {h0}, {h1} 42%, {h2} 55%, {h3}); }}",
            f"scrollbar.horizontal slider:hover {{ background-image: linear-gradient(to bottom, {h0}, {h1} 42%, {h2} 55%, {h3}); }}",
            f"scrollbar slider:active {{ background-image: linear-gradient(to right, {p0}, {p1} 42%, {p2} 55%, {p3}); }}",
            f"scrollbar.horizontal slider:active {{ background-image: linear-gradient(to bottom, {p0}, {p1} 42%, {p2} 55%, {p3}); }}",
            "scrollbar.vertical slider { min-height: 30px; }",
            "scrollbar.horizontal slider { min-width: 30px; }",
            "",
        ]
    elif sb_era == "mountain-lion":
        lines += [
            "scrollbar, scrollbar trough { background: transparent; border: none; }",
            "scrollbar button { min-width: 0; min-height: 0; padding: 0; border: none; background: none; -gtk-icon-source: none; }",
            "scrollbar slider { min-width: 6px; min-height: 6px; margin: 2px; border: none; border-radius: 4px; background-color: rgba(0, 0, 0, 0.34); }",
            "scrollbar slider:hover { background-color: rgba(0, 0, 0, 0.52); }",
            "scrollbar slider:active { background-color: rgba(0, 0, 0, 0.68); }",
            "scrollbar.vertical slider { min-height: 30px; }",
            "scrollbar.horizontal slider { min-width: 30px; }",
            "",
        ]
    else:
        n_bg = "rgba(255, 255, 255, 0.28)" if dark else "rgba(0, 0, 0, 0.22)"
        h_bg = "rgba(255, 255, 255, 0.46)" if dark else "rgba(0, 0, 0, 0.38)"
        p_bg = "rgba(255, 255, 255, 0.62)" if dark else "rgba(0, 0, 0, 0.52)"
        lines += [
            "scrollbar, scrollbar trough { background: transparent; border: none; }",
            "scrollbar button { min-width: 0; min-height: 0; padding: 0; border: none; background: none; -gtk-icon-source: none; }",
            f"scrollbar slider {{ min-width: 6px; min-height: 6px; margin: 2px; border: none; border-radius: 4px; background-color: {n_bg}; }}",
            f"scrollbar slider:hover {{ background-color: {h_bg}; }}",
            f"scrollbar slider:active {{ background-color: {p_bg}; }}",
            "scrollbar.vertical slider { min-height: 28px; }",
            "scrollbar.horizontal slider { min-width: 28px; }",
            "",
        ]

    return "\n".join(lines) + "\n", middles


def kde_color(text):
    """ "#rrggbb" as KDE's settings write a colour: "red,green,blue"."""
    red, green, blue, alpha = color_tuple(text)
    return f"{red},{green},{blue}"


def mixed(first, second):
    """The colour halfway between two, as "#rrggbb"."""
    one, two = color_tuple(first), color_tuple(second)
    return "#" + "".join(f"{(one[part] + two[part]) // 2:02x}" for part in range(3))


def write_kde_settings(theme, output_directory):
    """Writes kdeglobals with the icon theme and colours.

    KDE programs read these from kdeglobals, not from the Qt style; without
    them they draw text and symbolic icons for a light desktop.
    """
    controls = theme["controls"]
    lines = []
    icon_theme = theme.get("icons", {}).get("theme")
    if icon_theme is not None:
        # Locked ($i), or a Plasma choice in ~/.config/kdeglobals wins over
        # this file (an XDG_CONFIG_DIRS one) and KDE programs alone show
        # other icons. Only this session lists the file, so Plasma keeps its own.
        lines += ["[Icons][$i]", f"Theme={icon_theme}", ""]
    sound_pack = theme.get("sounds", {}).get("pack")
    if sound_pack is not None:
        lines += ["[Sounds][$i]", "Enable=true", f"Theme={sound_pack}", ""]

    text = controls.get("text_color")
    tool_bar = controls.get("tool_bar")
    header_bg = tool_bar["fill"][0] if tool_bar and tool_bar.get("fill") else controls.get("window_color")
    header_inactive_bg = (
        tool_bar["fill_inactive"][0] if tool_bar and tool_bar.get("fill_inactive") else header_bg
    )
    # KDE colour set, background, foreground.
    sets = [
        ("Window", controls.get("window_color"), text),
        ("View", controls.get("base_color"), text),
        ("Button", controls.get("window_color"), text),
        ("Header", header_bg, text),
        ("Tooltip", controls.get("window_color"), text),
        ("Selection", controls.get("highlight_color"), controls.get("highlight_text_color")),
    ]
    for name, background, foreground in sets:
        if background is None or foreground is None:
            continue
        alt_bg = (
            rgba_hex(blend_rgba(color_tuple(background), color_tuple(foreground), 0.025))
            if name == "View"
            else background
        )
        lines += [
            f"[Colors:{name}]",
            f"BackgroundNormal={kde_color(background)}",
            f"BackgroundAlternate={kde_color(alt_bg)}",
            f"ForegroundNormal={kde_color(foreground)}",
            # Secondary text: halfway between text and background.
            f"ForegroundInactive={kde_color(mixed(foreground, background))}",
            "",
        ]
    if header_bg is not None and text is not None:
        lines += [
            "[Colors:Header][Inactive]",
            f"BackgroundNormal={kde_color(header_inactive_bg)}",
            f"BackgroundAlternate={kde_color(header_inactive_bg)}",
            f"ForegroundNormal={kde_color(mixed(text, header_inactive_bg))}",
            f"ForegroundInactive={kde_color(mixed(text, header_inactive_bg))}",
            "",
            "[WM]",
            f"activeBackground={kde_color(header_bg)}",
            f"activeForeground={kde_color(text)}",
            f"inactiveBackground={kde_color(header_inactive_bg)}",
            f"inactiveForeground={kde_color(mixed(text, header_inactive_bg))}",
            "",
        ]
    font = theme.get("fonts", {}).get("interface")
    font_lines = []
    if font and font.get("family") and font.get("size"):
        family = font["family"]
        pt = round(font["size"] * POINTS_PER_PIXEL, 2)
        small_pt = max(8, round((font["size"] - 2) * POINTS_PER_PIXEL, 2))
        font_lines = [
            "[General]",
            f"font={family},{pt:g},-1,5,400,0,0,0,0,0",
            f"menuFont={family},{pt:g},-1,5,400,0,0,0,0,0",
            f"toolBarFont={family},{pt:g},-1,5,400,0,0,0,0,0",
            f"smallestReadableFont={family},{small_pt:g},-1,5,400,0,0,0,0,0",
            "",
        ]
    if not lines and not font_lines:
        return

    # KDE programs also build their palette from a named colour scheme,
    # light without Plasma, so write the colours as a scheme too.
    color_lines = [line for line in lines if not line.startswith(("[Icons]", "Theme="))]
    if any(line.startswith("[Colors:") for line in color_lines):
        schemes_directory = output_directory / "share" / "color-schemes"
        schemes_directory.mkdir(parents=True, exist_ok=True)
        (schemes_directory / f"{APP_THEME_NAME}.colors").write_text(
            "\n".join(["[General]", f"ColorScheme={APP_THEME_NAME}", f"Name={APP_THEME_NAME}", ""] + color_lines))
        lines += ["[UiSettings]", f"ColorScheme={APP_THEME_NAME}", ""]
        # A program whose own settings say "Default" (Konsole writes it)
        # skips the line above for Breeze's scheme: one of the same file
        # name earlier in XDG_DATA_DIRS, as this folder is, takes its place.
        for scheme, breeze_name in KDE_DEFAULT_SCHEMES.items():
            name = f"{APP_THEME_NAME} (in place of {breeze_name})"
            (schemes_directory / f"{scheme}.colors").write_text(
                "\n".join(["[General]", f"ColorScheme={scheme}", f"Name={name}", ""] + color_lines))

    lines += font_lines
    settings_directory = output_directory / "xdg"
    settings_directory.mkdir(parents=True, exist_ok=True)
    (settings_directory / "kdeglobals").write_text("\n".join(lines))


def gtk_theme_variant_name(output_directory):
    """Content-addressed GTK theme name so running apps reload on theme switch."""
    digest = hashlib.sha256()
    theme_root = output_directory / "share" / "themes" / APP_THEME_NAME
    for version in GTK_BASE_IMPORT:
        css_file = theme_root / version / "gtk.css"
        if css_file.is_file():
            digest.update(f"{version}/gtk.css\0".encode("utf-8"))
            digest.update(css_file.read_bytes())
    assets_dir = theme_root / "gtk-3.0" / "assets"
    if assets_dir.is_dir():
        for asset in sorted(assets_dir.iterdir()):
            if asset.is_file():
                digest.update(f"gtk-3.0/assets/{asset.name}\0".encode("utf-8"))
                digest.update(asset.read_bytes())
    return f"{APP_THEME_NAME}-{digest.hexdigest()[:8]}"


def write_gtk_settings(theme, output_directory, decoration_layout="", gtk_theme_name=APP_THEME_NAME):
    """Writes GTK's settings.ini (read from every XDG config dir).

    GTK on Wayland reads font and pointer from dconf
    (write_interface_settings.py); on X11, with no XSETTINGS service, only
    from here, so they are written here too, the same."""
    lines = ["[Settings]", f"gtk-theme-name={gtk_theme_name}"]
    icon_theme = theme.get("icons", {}).get("theme")
    if icon_theme is not None:
        lines.append(f"gtk-icon-theme-name={icon_theme}")
    sound_pack = theme.get("sounds", {}).get("pack")
    if sound_pack is not None:
        lines.append(f"gtk-sound-theme-name={sound_pack}")
        lines.append("gtk-enable-event-sounds=true")
    interface = wanted_interface_values(theme)
    for key, setting in (("font-name", "gtk-font-name"), ("cursor-theme", "gtk-cursor-theme-name"),
                         ("cursor-size", "gtk-cursor-theme-size")):
        if key in interface:
            lines.append(f"{setting}={interface[key]}")
    if decoration_layout:
        lines.append(f"gtk-decoration-layout={decoration_layout}")
    if theme["controls"].get("dark", False):
        # Editors and terminals pick their own colours from this.
        lines.append("gtk-application-prefer-dark-theme=true")
    if len(lines) == 1:
        return
    for version in GTK_BASE_IMPORT:
        settings_directory = output_directory / "xdg" / version
        settings_directory.mkdir(parents=True, exist_ok=True)
        (settings_directory / "settings.ini").write_text("\n".join(lines) + "\n")


def write_gtk_themes(theme, theme_directory, output_directory):
    for version in GTK_BASE_IMPORT:
        gtk_directory = output_directory / "share" / "themes" / APP_THEME_NAME / version
        assets_directory = gtk_directory / "assets"
        assets_directory.mkdir(parents=True, exist_ok=True)

        controls_pictures = theme_directory / "images" / "controls"
        if controls_pictures.is_dir():
            for picture in controls_pictures.glob("*.png"):
                shutil.copyfile(picture, assets_directory / picture.name)

        # Copy optional [controls] window_texture (1x and @2x) for GTK window backgrounds.
        window_texture = theme.get("controls", {}).get("window_texture")
        if window_texture:
            rel = Path(window_texture)
            for suffix in ("", "@2x"):
                rel_variant = (rel.parent / f"{rel.stem}{suffix}{rel.suffix}").as_posix()
                src = safe_theme_asset(theme_directory, rel_variant)
                if src is not None and src.is_file():
                    shutil.copyfile(src, assets_directory / src.name)

        # Copy [window.buttons] traffic-light images (1x and @2x) for CSD apps.
        window_buttons = theme.get("window", {}).get("buttons", {})
        for kind in ("close", "minimize", "maximize"):
            kind_table = window_buttons.get(kind)
            if not isinstance(kind_table, dict):
                continue
            for state_spec in kind_table.values():
                if not isinstance(state_spec, dict) or "image" not in state_spec:
                    continue
                rel = Path(state_spec["image"])
                for suffix in ("", "@2x"):
                    rel_variant = (rel.parent / f"{rel.stem}{suffix}{rel.suffix}").as_posix()
                    src = safe_theme_asset(theme_directory, rel_variant)
                    if src is not None and src.is_file():
                        shutil.copyfile(src, assets_directory / src.name)

        text, middles = gtk_css(theme, theme_directory, version)
        (gtk_directory / "gtk.css").write_text(text)
        cut_middles(assets_directory, middles)

    gtk_theme_name = gtk_theme_variant_name(output_directory)
    themes_root = output_directory / "share" / "themes"
    for entry in themes_root.glob(f"{APP_THEME_NAME}-*"):
        if entry.is_symlink() or entry.is_file():
            entry.unlink()
    (themes_root / gtk_theme_name).symlink_to(APP_THEME_NAME)
    (output_directory / "gtk-theme-name").write_text(f"{gtk_theme_name}\n")
    return gtk_theme_name


DOLPHIN_UI_RC = """<?xml version="1.0"?>
<!DOCTYPE gui SYSTEM "kpartgui.dtd">
<gui name="dolphin" version="51">
    <MenuBar>
        <Menu name="file">
            <Action name="new_menu" />
            <Action name="file_new" />
            <Action name="new_tab" />
            <Action name="file_close" />
            <Action name="undo_close_tab" />
            <Separator/>
            <Action name="add_to_places" />
            <Separator/>
            <Action name="renamefile" />
            <Action name="duplicate" />
            <Action name="movetotrash" />
            <Action name="deletefile" />
            <Separator/>
            <Action name="show_target" />
            <Separator/>
            <Action name="properties" />
        </Menu>
        <Menu name="edit">
            <Action name="edit_cut" />
            <Action name="edit_copy" />
            <Action name="copy_location" />
            <Action name="edit_paste" />
            <Separator />
            <Action name="show_filter_bar" />
            <Action name="edit_find" />
            <Separator />
            <Action name="toggle_selection_mode" />
            <Action name="copy_to_inactive_split_view" />
            <Action name="move_to_inactive_split_view" />
            <Action name="edit_select_all" />
            <Action name="invert_selection" />
        </Menu>
        <Menu name="view">
            <Action name="view_zoom_in"/>
            <Action name="view_zoom_reset"/>
            <Action name="view_zoom_out"/>
            <Separator/>
            <Action name="sort" />
            <Action name="group_by" />
            <Action name="view_mode" />
            <Action name="additional_info" />
            <Action name="show_preview" />
            <Action name="show_hidden_files" />
            <Action name="act_as_admin" />
            <Separator/>
            <Action name="restore_view_settings_default" />
            <Action name="view_properties" />
            <Separator/>
            <Action name="split_view_menu" />
            <Action name="popout_split_view" />
            <Action name="focus_inactive_split_view" />
            <Action name="split_stash" />
            <Action name="redisplay" />
            <Action name="stop" />
            <Separator/>
            <Action name="panels" />
            <Menu name="location_bar" icon="edit-select-text">
                <text context="@title:menu">Location Bar</text>
                <Action name="editable_location" />
                <Action name="replace_location" />
            </Menu>
        </Menu>
        <Menu name="go">
            <Action name="bookmarks" />
            <Action name="closed_tabs" />
        </Menu>
        <Menu name="tools">
            <Action name="open_preferred_search_tool" />
            <Action name="open_terminal" />
            <Action name="open_terminal_here" />
            <Action name="manage_disk_space" />
            <Action name="compare_files" />
            <Action name="change_remote_encoding" />
        </Menu>
        <Menu name="settings">
            <Action name="window_color_sheme"/>
        </Menu>
    </MenuBar>
    <State name="new_file" >
        <disable>
            <Action name="edit_undo" />
            <Action name="edit_redo" />
            <Action name="edit_cut" />
            <Action name="renamefile" />
            <Action name="movetotrash" />
            <Action name="deletefile" />
            <Action name="invert_selection" />
            <Separator/>
            <Action name="go_back" />
            <Action name="go_forward" />
        </disable>
    </State>
    <State name="has_selection" >
        <enable>
            <Action name="invert_selection" />
        </enable>
    </State>
    <State name="has_no_selection" >
        <disable>
            <Action name="delete_shortcut" />
            <Action name="invert_selection" />
        </disable>
    </State>
    <ToolBar noMerge="1" name="mainToolBar" iconText="icononly">
        <text context="@title:menu">Main Toolbar</text>
        <Action name="go_back" />
        <Action name="go_forward" />
        <Separator name="sep_nav" />
        <Action name="icons" />
        <Action name="compact" />
        <Action name="details" />
        <Separator name="sep_view" />
        <Action name="url_navigators" />
        <Action name="sort" />
        <Action name="split_view" />
        <Action name="toggle_search" />
        <Action name="hamburger_menu" />
    </ToolBar>
    <ActionProperties scheme="Default">
        <Action priority="0" name="go_back"/>
        <Action priority="0" name="go_forward"/>
        <Action priority="0" name="go_up"/>
        <Action priority="0" name="go_home"/>
        <Action priority="0" name="stop"/>
        <Action priority="0" name="icons"/>
        <Action priority="0" name="compact"/>
        <Action priority="0" name="details"/>
        <Action priority="0" name="view_mode" />
        <Action priority="0" name="view_settings" />
        <Action priority="0" name="view_zoom_in"/>
        <Action priority="0" name="view_zoom_reset"/>
        <Action priority="0" name="view_zoom_out"/>
        <Action priority="0" name="edit_cut"/>
        <Action priority="0" name="edit_copy"/>
        <Action priority="0" name="edit_paste"/>
        <Action priority="0" name="toggle_search"/>
        <Action priority="0" name="toggle_filter"/>
        <Action priority="0" name="sort"/>
        <Action priority="0" name="split_view"/>
    </ActionProperties>
</gui>
"""

DOLPHIN_RC = """[General]
BrowseThroughArchives=false
EditableUrl=false
GlobalViewProps=false
LockPanels=true
ShowFullPath=false
ShowFullPathInTitlebar=false
ShowSelectionToggle=false
ShowSpaceInfo=true
ShowStatusBar=FullWidth
ShowToolTips=false
ShowZoomSlider=false
SortFoldersFirst=true

[MainWindow]
MenuBar=Disabled
ToolBarsMovable=Disabled

[PlacesPanel]
IconSize=22

[IconsMode]
IconSize=64
MaximumTextLines=2
PreviewSize=64

[DetailsMode]
ExpandableFolders=true
IconSize=22
PreviewSize=22
"""


def write_dolphin_defaults(output_directory):
    """Writes non-destructive Finder-style defaults for Dolphin via XDG dirs.

    User overrides in ~/.local/share/kxmlgui5/dolphin/dolphinui.rc and
    ~/.config/dolphinrc always take precedence.
    """
    kxml_dir = output_directory / "share" / "kxmlgui5" / "dolphin"
    kxml_dir.mkdir(parents=True, exist_ok=True)
    (kxml_dir / "dolphinui.rc").write_text(DOLPHIN_UI_RC)

    xdg_dir = output_directory / "xdg"
    xdg_dir.mkdir(parents=True, exist_ok=True)
    (xdg_dir / "dolphinrc").write_text(DOLPHIN_RC)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("theme", type=Path, help="desktop theme directory, holding theme.toml")
    parser.add_argument("output", type=Path, help="directory to write the toolkit themes into")
    parser.add_argument("--icon-theme", default="", help="the icon theme the user picked, if any")
    parser.add_argument("--sound-pack", default="", help="the resolved sound pack name, if any")
    parser.add_argument("--accent", default="", help="the accent colour name the user picked, if any")
    parser.add_argument("--font", default="", help="the system font family the user picked, if any")
    parser.add_argument("--decoration-layout", default="", help="GTK decoration layout string, if any")
    arguments = parser.parse_args()

    theme_file = arguments.theme / "theme.toml"
    if not theme_file.is_file():
        fail(f"{theme_file} does not exist")
    with open(theme_file, "rb") as file:
        theme = usable_icon_theme(tomllib.load(file), arguments.theme, arguments.icon_theme)
    if arguments.sound_pack:
        theme = dict(theme, sounds=dict(theme.get("sounds", {}), pack=arguments.sound_pack))
    theme = apply_accent_color(theme, arguments.accent)
    theme = apply_font_family(theme, arguments.font)

    if "controls" not in theme:
        print(f"{theme_file} has no [controls] table; applications keep their own look")
        return

    # Start clean, so nothing from an earlier theme lingers.
    if arguments.output.exists():
        shutil.rmtree(arguments.output)

    wrote_qt = write_kvantum_theme(theme, arguments.theme, arguments.output)
    gtk_theme_name = write_gtk_themes(theme, arguments.theme, arguments.output)
    write_gtk_settings(theme, arguments.output, arguments.decoration_layout, gtk_theme_name=gtk_theme_name)
    write_kde_settings(theme, arguments.output)
    write_dolphin_defaults(arguments.output)
    toolkits = "Qt and GTK" if wrote_qt else "GTK only"
    print(f"wrote toolkit themes named {APP_THEME_NAME} into {arguments.output} ({toolkits})")


if __name__ == "__main__":
    main()
