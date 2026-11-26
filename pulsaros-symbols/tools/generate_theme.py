#!/usr/bin/env python3
"""Build the PulsarSymbols icon theme from the SF Symbols glyph set.

The upstream sf-symbols-online project ships the symbols as small monochrome
PNGs. GTK and GNOME Shell only recolour *symbolic SVG* icons, so this script
traces each bitmap into a clean SVG path (Pillow only, no external tracer),
then maps the Linux/XDesktop icon names used by Pulsar OS to the symbols.

It also installs the two application icons that are part of the theme: the
macOS Finder face and the MacTahoe Settings gear. Both are rendered at every
fixed freedesktop size and as scalable SVGs.

Usage:
  generate_theme.py --sf-glyphs /path/to/sf-symbols-online/glyphs \
                    --stage /path/to/staging
"""

from __future__ import annotations

import argparse
import base64
import math
import shutil
import subprocess
import sys
from pathlib import Path

from PIL import Image

# Linux icon name -> (context, SF symbol). Contexts are the standard icon theme
# contexts; the symbol is traced once per unique glyph and reused for aliases.
ICONS: dict[str, tuple[str, str]] = {
    # Actions -----------------------------------------------------------------
    "go-previous-symbolic": ("actions", "chevron.left"),
    "go-next-symbolic": ("actions", "chevron.right"),
    "go-up-symbolic": ("actions", "chevron.up"),
    "go-down-symbolic": ("actions", "chevron.down"),
    "pan-start-symbolic": ("actions", "chevron.left"),
    "pan-end-symbolic": ("actions", "chevron.right"),
    "pan-up-symbolic": ("actions", "chevron.up"),
    "pan-down-symbolic": ("actions", "chevron.down"),
    "view-refresh-symbolic": ("actions", "arrow.clockwise"),
    "view-refresh": ("actions", "arrow.clockwise"),
    "edit-copy-symbolic": ("actions", "doc.on.doc"),
    "edit-paste-symbolic": ("actions", "doc.on.clipboard"),
    "edit-delete-symbolic": ("actions", "trash"),
    "edit-find-symbolic": ("actions", "magnifyingglass"),
    "edit-undo-symbolic": ("actions", "arrow.counterclockwise"),
    "edit-redo-symbolic": ("actions", "arrow.clockwise"),
    "document-open-symbolic": ("actions", "folder"),
    "document-save-symbolic": ("actions", "square.and.arrow.down"),
    "document-new-symbolic": ("actions", "square.and.pencil"),
    "list-add-symbolic": ("actions", "plus"),
    "list-remove-symbolic": ("actions", "minus"),
    "window-close-symbolic": ("actions", "xmark"),
    "open-menu-symbolic": ("actions", "ellipsis"),
    "view-grid-symbolic": ("actions", "square.grid.2x2"),
    "view-list-symbolic": ("actions", "list.bullet"),
    "view-columns-symbolic": ("actions", "square.grid.3x2"),
    "zoom-in-symbolic": ("actions", "plus.magnifyingglass"),
    "zoom-out-symbolic": ("actions", "minus.magnifyingglass"),
    "media-playback-start-symbolic": ("actions", "play.fill"),
    "media-playback-pause-symbolic": ("actions", "pause.fill"),
    "media-playback-stop-symbolic": ("actions", "stop.fill"),
    "media-skip-forward-symbolic": ("actions", "forward.fill"),
    "media-skip-backward-symbolic": ("actions", "backward.fill"),
    "sidebar-show-symbolic": ("actions", "sidebar.left"),
    "sidebar-hide-symbolic": ("actions", "sidebar.left"),
    "format-text-bold-symbolic": ("actions", "bold"),
    "format-text-italic-symbolic": ("actions", "italic"),
    "format-text-underline-symbolic": ("actions", "underline"),
    "format-justify-left-symbolic": ("actions", "text.alignleft"),
    "format-justify-center-symbolic": ("actions", "text.aligncenter"),
    "format-justify-right-symbolic": ("actions", "text.alignright"),
    "object-select-symbolic": ("actions", "checkmark"),
    "starred-symbolic": ("actions", "star.fill"),
    "non-starred-symbolic": ("actions", "star"),
    "emblem-favorite-symbolic": ("actions", "heart.fill"),
    "mail-send-symbolic": ("actions", "paperplane.fill"),
    "share-symbolic": ("actions", "square.and.arrow.up"),
    "window-new-symbolic": ("actions", "plus.square"),

    # Status ------------------------------------------------------------------
    "bluetooth-symbolic": ("status", "bluetooth"),
    "bluetooth-active-symbolic": ("status", "bluetooth"),
    "bluetooth-paired-symbolic": ("status", "bluetooth"),
    "network-wireless-symbolic": ("status", "wifi"),
    "network-wireless": ("status", "wifi"),
    "network-wireless-signal-excellent-symbolic": ("status", "wifi"),
    "network-wireless-signal-good-symbolic": ("status", "wifi"),
    "network-wireless-signal-ok-symbolic": ("status", "wifi"),
    "network-wireless-signal-weak-symbolic": ("status", "wifi"),
    "network-wireless-signal-none-symbolic": ("status", "wifi.slash"),
    "network-wireless-offline-symbolic": ("status", "wifi.slash"),
    "network-wireless-acquiring-symbolic": ("status", "wifi.exclamationmark"),
    "network-cellular-symbolic": ("status", "antenna.radiowaves.left.and.right"),
    "network-cellular-3g-symbolic": ("status", "antenna.radiowaves.left.and.right"),
    "network-cellular-4g-symbolic": ("status", "antenna.radiowaves.left.and.right"),
    "audio-volume-high-symbolic": ("status", "speaker.3.fill"),
    "audio-volume-medium-symbolic": ("status", "speaker.2.fill"),
    "audio-volume-low-symbolic": ("status", "speaker.1.fill"),
    "audio-volume-muted-symbolic": ("status", "speaker.slash.fill"),
    "audio-volume-high": ("status", "speaker.3.fill"),
    "audio-volume-muted": ("status", "speaker.slash.fill"),
    "audio-input-microphone-symbolic": ("status", "mic.fill"),
    "battery-level-0-symbolic": ("status", "battery.0"),
    "battery-level-10-symbolic": ("status", "battery.0"),
    "battery-level-20-symbolic": ("status", "battery.25"),
    "battery-level-30-symbolic": ("status", "battery.25"),
    "battery-level-50-symbolic": ("status", "battery.25"),
    "battery-level-70-symbolic": ("status", "battery.100"),
    "battery-level-90-symbolic": ("status", "battery.100"),
    "battery-level-100-symbolic": ("status", "battery.100"),
    "battery-empty-symbolic": ("status", "battery.0"),
    "battery-full-symbolic": ("status", "battery.100"),
    "battery-good-symbolic": ("status", "battery.100"),
    "battery-low-symbolic": ("status", "battery.25"),
    "battery-caution-symbolic": ("status", "battery.25"),
    "user-available-symbolic": ("status", "person.fill"),
    "user-away-symbolic": ("status", "person.fill"),
    "user-busy-symbolic": ("status", "person.fill"),
    "user-offline-symbolic": ("status", "person.fill"),
    "user-invisible-symbolic": ("status", "person.fill"),
    "notifications-symbolic": ("status", "bell.fill"),
    "notification-symbolic": ("status", "bell.fill"),
    "message-indicator-symbolic": ("status", "bell.fill"),
    "locked-symbolic": ("status", "lock.fill"),
    "unlocked-symbolic": ("status", "lock.open.fill"),
    "changes-prevent-symbolic": ("status", "lock.fill"),
    "changes-allow-symbolic": ("status", "lock.open.fill"),
    "airplane-mode-symbolic": ("status", "airplane"),
    "night-light-symbolic": ("status", "moon.fill"),
    "display-brightness-symbolic": ("status", "sun.max.fill"),
    "weather-clear-symbolic": ("status", "sun.max.fill"),
    "weather-clear-night-symbolic": ("status", "moon.stars.fill"),
    "alarm-symbolic": ("status", "clock.fill"),
    "appointment-soon-symbolic": ("status", "calendar"),
    "media-playback-playing-symbolic": ("status", "play.circle.fill"),
    "dialog-information-symbolic": ("status", "info.circle.fill"),
    "dialog-warning-symbolic": ("status", "exclamationmark.triangle.fill"),
    "dialog-error-symbolic": ("status", "exclamationmark.octagon.fill"),
    "dialog-question-symbolic": ("status", "questionmark.circle.fill"),

    # Devices -----------------------------------------------------------------
    "audio-speakers-symbolic": ("devices", "speaker.fill"),
    "audio-speakers": ("devices", "speaker.fill"),
    "audio-headphones-symbolic": ("devices", "headphones"),
    "audio-headset-symbolic": ("devices", "headphones"),
    "camera-web-symbolic": ("devices", "camera.fill"),
    "camera-photo-symbolic": ("devices", "camera"),
    "camera-video-symbolic": ("devices", "video.fill"),
    "input-keyboard-symbolic": ("devices", "keyboard"),
    "printer-symbolic": ("devices", "printer"),
    "printer-network-symbolic": ("devices", "printer.fill"),
    "phone-symbolic": ("devices", "phone"),
    "video-display-symbolic": ("devices", "desktopcomputer"),
    "computer-symbolic": ("devices", "desktopcomputer"),
    "modem-symbolic": ("devices", "antenna.radiowaves.left.and.right"),

    # Places ------------------------------------------------------------------
    "folder-symbolic": ("places", "folder"),
    "document-open-recent-symbolic": ("places", "clock"),
    "document-open-recent": ("places", "clock"),
    "folder": ("places", "folder"),
    "folder-documents-symbolic": ("places", "doc"),
    "folder-download-symbolic": ("places", "arrow.down.circle"),
    "folder-music-symbolic": ("places", "music.note"),
    "folder-pictures-symbolic": ("places", "photo"),
    "folder-videos-symbolic": ("places", "film"),
    "folder-desktop-symbolic": ("places", "desktopcomputer"),
    "folder-publicshare-symbolic": ("places", "person.2"),
    "folder-templates-symbolic": ("places", "doc.on.doc"),
    "folder-saved-search-symbolic": ("places", "magnifyingglass"),
    "user-home-symbolic": ("places", "house"),
    "user-home": ("places", "house"),
    "user-trash-symbolic": ("places", "trash"),
    "user-trash-full-symbolic": ("places", "trash.fill"),
    "user-trash": ("places", "trash"),
    "network-workgroup-symbolic": ("places", "person.2"),

    # Applications ------------------------------------------------------------
    "utilities-terminal-symbolic": ("apps", "command"),
    "utilities-terminal": ("apps", "command"),
    "org.gnome.Terminal-symbolic": ("apps", "command"),
    "system-settings-symbolic": ("apps", "gear"),
    "preferences-system-symbolic": ("apps", "gear"),
    "preferences-system": ("apps", "gear"),
    "org.gnome.Settings-symbolic": ("apps", "gear"),
    "web-browser-symbolic": ("apps", "globe"),
    "accessories-text-editor-symbolic": ("apps", "doc.text"),
    "text-editor-symbolic": ("apps", "doc.text"),
    "accessories-calculator-symbolic": ("apps", "plus.slash.minus"),
    "calculator-symbolic": ("apps", "plus.slash.minus"),
    "app-store-symbolic": ("apps", "bag.fill"),
    "multimedia-player-symbolic": ("apps", "play.rectangle.fill"),
    "image-viewer-symbolic": ("apps", "photo"),
    "accessories-camera-symbolic": ("apps", "camera"),
    "mail-client-symbolic": ("apps", "envelope.fill"),
    "x-office-calendar-symbolic": ("apps", "calendar"),
    "x-office-address-book-symbolic": ("apps", "person.crop.circle.fill"),
    "preferences-system-time-symbolic": ("apps", "clock.fill"),
    "preferences-system-power-symbolic": ("apps", "power"),
    "security-high-symbolic": ("apps", "shield.fill"),
    "help-browser-symbolic": ("apps", "questionmark.circle"),
    "user-info-symbolic": ("apps", "person.crop.circle.fill"),
    "applications-system-symbolic": ("apps", "gear"),
    "applications-internet-symbolic": ("apps", "globe"),
    "applications-multimedia-symbolic": ("apps", "play.rectangle.fill"),
    "applications-graphics-symbolic": ("apps", "photo"),
    "applications-office-symbolic": ("apps", "doc.richtext"),
    "applications-utilities-symbolic": ("apps", "wrench"),
    "applications-development-symbolic": ("apps", "hammer"),
    "applications-games-symbolic": ("apps", "gamecontroller"),
    "applications-education-symbolic": ("apps", "book.fill"),
    "preferences-desktop-symbolic": ("apps", "gear"),

    "network-wired-symbolic": ("status", "globe"),
    "system-users-symbolic": ("status", "person.crop.circle.fill"),

    # MIME types --------------------------------------------------------------
    "text-x-generic-symbolic": ("mimetypes", "doc.text"),
    "text-plain-symbolic": ("mimetypes", "doc.text"),
    "text-html-symbolic": ("mimetypes", "doc.richtext"),
    "image-x-generic-symbolic": ("mimetypes", "photo"),
    "audio-x-generic-symbolic": ("mimetypes", "music.note"),
    "video-x-generic-symbolic": ("mimetypes", "film"),
    "application-pdf-symbolic": ("mimetypes", "doc.richtext"),
    "application-zip-symbolic": ("mimetypes", "archivebox"),
    "application-x-executable-symbolic": ("mimetypes", "command"),
    "font-x-generic-symbolic": ("mimetypes", "textformat"),
    "x-office-document-symbolic": ("mimetypes", "doc.fill"),
    "x-office-spreadsheet-symbolic": ("mimetypes", "square.grid.2x2.fill"),
    "x-office-presentation-symbolic": ("mimetypes", "play.rectangle"),
}

CONTEXTS = ("actions", "apps", "categories", "devices", "emotes", "mimetypes", "places", "status", "ui")

# freedesktop context names for index.theme.
CONTEXT_NAMES = {
    "actions": "Actions",
    "apps": "Applications",
    "categories": "Categories",
    "devices": "Devices",
    "emotes": "Emotes",
    "mimetypes": "MimeTypes",
    "places": "Places",
    "status": "Status",
    "ui": "UI Elements",
}

# Fixed application icon sizes required by the icon theme spec.
APP_SIZES = (16, 24, 32, 48, 64, 128, 256, 512)


def load_mask(path: Path, target: int = 160):
    image = Image.open(path).convert("RGBA")
    alpha = image.getchannel("A")
    box = alpha.getbbox()
    if not box:
        return None
    alpha = alpha.crop(box)
    width, height = alpha.size
    scale = target / max(width, height)
    width, height = max(1, round(width * scale)), max(1, round(height * scale))
    alpha = alpha.resize((width, height), Image.LANCZOS)
    pixels = alpha.load()
    return [[pixels[x, y] > 110 for x in range(width)] for y in range(height)], width, height


def boundary_edges(mask, width, height):
    def filled(x, y):
        return 0 <= x < width and 0 <= y < height and mask[y][x]

    edges: dict[tuple[int, int], list[tuple[int, int]]] = {}

    def add(start, end):
        edges.setdefault(start, []).append(end)

    # Each filled pixel contributes the unit edges where it touches the
    # background. Chained together they form the outer contour and the holes.
    for y in range(height):
        for x in range(width):
            if not mask[y][x]:
                continue
            if not filled(x, y - 1):
                add((x, y), (x + 1, y))
            if not filled(x + 1, y):
                add((x + 1, y), (x + 1, y + 1))
            if not filled(x, y + 1):
                add((x + 1, y + 1), (x, y + 1))
            if not filled(x - 1, y):
                add((x, y + 1), (x, y))
    return edges


def trace_loops(mask, width, height):
    edges = boundary_edges(mask, width, height)
    used: dict[tuple[tuple[int, int], int], bool] = {}
    loops = []

    for start in list(edges):
        for first in range(len(edges[start])):
            if used.get((start, first)):
                continue
            current = start
            nxt = edges[current][first]
            used[(current, first)] = True
            points = [current, nxt]
            guard = 0
            while nxt != start and guard < 500000:
                guard += 1
                options = edges.get(nxt, [])
                dx, dy = nxt[0] - current[0], nxt[1] - current[1]
                # Keep tracing around the same filled region: straight first,
                # then the two turns that keep the interior on the same side.
                for direction in ((dx, dy), (-dy, dx), (dy, -dx), (-dx, -dy)):
                    chosen = None
                    for index, candidate in enumerate(options):
                        if used.get((nxt, index)):
                            continue
                        if (candidate[0] - nxt[0], candidate[1] - nxt[1]) == direction:
                            chosen = index
                            break
                    if chosen is not None:
                        break
                if chosen is None:
                    break
                used[(nxt, chosen)] = True
                current, nxt = nxt, options[chosen]
                points.append(nxt)
            if len(points) > 3 and nxt == start:
                loops.append(points[:-1])
    return loops


def simplify(points, epsilon):
    if len(points) < 3:
        return points
    ax, ay = points[0]
    bx, by = points[-1]
    dx, dy = bx - ax, by - ay
    length = math.hypot(dx, dy)
    best, best_distance = 0, -1.0
    for index in range(1, len(points) - 1):
        px, py = points[index]
        if length == 0:
            distance = math.hypot(px - ax, py - ay)
        else:
            distance = abs(dy * px - dx * py + bx * ay - by * ax) / length
        if distance > best_distance:
            best, best_distance = index, distance
    if best_distance > epsilon:
        left = simplify(points[: best + 1], epsilon)
        right = simplify(points[best:], epsilon)
        return left[:-1] + right
    return [points[0], points[-1]]


def glyph_path(glyph: Path, target: int = 160):
    """Return (svg path data, width, height) for a monochrome symbol."""
    loaded = load_mask(glyph, target)
    if loaded is None:
        return None
    mask, width, height = loaded
    parts = []
    for points in trace_loops(mask, width, height):
        points = simplify(points, 0.7)
        if len(points) < 3:
            continue
        data = f"M{points[0][0]:.1f} {points[0][1]:.1f}" + "".join(
            f"L{x:.1f} {y:.1f}" for x, y in points[1:]
        ) + "Z"
        parts.append(data)
    if not parts:
        return None
    return " ".join(parts), width, height


def symbolic_svg(glyph: Path, context: str = "apps") -> str:
    data, width, height = glyph_path(glyph)
    max_dim = max(width, height)
    # Status and device icons in the top bar and system status indicators need to fill
    # the 16px canvas edge-to-edge (~3% margin). Other icons retain ~8% margin.
    pad_ratio = 0.03 if context in ("status", "devices") else 0.08
    pad = max(1, round(max_dim * pad_ratio))
    total_dim = max_dim + 2 * pad
    min_x = round((width - total_dim) / 2)
    min_y = round((height - total_dim) / 2)
    return (
        f'<svg xmlns="http://www.w3.org/2000/svg" width="16" height="16" '
        f'viewBox="{min_x} {min_y} {total_dim} {total_dim}">'
        f'<path class="ColorScheme-Text" fill="currentColor" fill-rule="evenodd" d="{data}"/>'
        f'</svg>\n'
    )


def app_tile_svg(glyph: Path, background=("#5AB0F7", "#0A64C8"), glyph_scale=0.56, radius=112) -> str:
    data, width, height = glyph_path(glyph, 240)
    size = 512
    inner = size * glyph_scale
    scale = inner / max(width, height)
    tx = (size - width * scale) / 2
    ty = (size - height * scale) / 2
    return f'''<svg xmlns="http://www.w3.org/2000/svg" width="{size}" height="{size}" viewBox="0 0 {size} {size}">
<defs>
<linearGradient id="bg" x1="0" y1="0" x2="0" y2="{size}" gradientUnits="userSpaceOnUse">
<stop stop-color="{background[0]}"/><stop offset="1" stop-color="{background[1]}"/>
</linearGradient>
<linearGradient id="rim" x1="0" y1="0" x2="{size}" y2="{size}" gradientUnits="userSpaceOnUse">
<stop stop-color="white" stop-opacity=".55"/><stop offset=".5" stop-color="white" stop-opacity=".08"/>
<stop offset="1" stop-color="black" stop-opacity=".18"/>
</linearGradient>
</defs>
<rect x="16" y="16" width="480" height="480" rx="{radius}" fill="url(#bg)"/>
<rect x="16" y="16" width="480" height="480" rx="{radius}" fill="none" stroke="url(#rim)" stroke-width="2"/>
<rect x="28" y="28" width="456" height="228" rx="{radius - 12}" fill="white" opacity=".07"/>
<g transform="translate({tx:.2f} {ty:.2f}) scale({scale:.5f})"><path d="{data}" fill="#ffffff" fill-rule="evenodd"/></g>
</svg>
'''


def install_app_icon(icon_dir: Path, name: str, svg: str) -> None:
    """Install one app icon as SVG plus the spec's fixed raster sizes."""
    scalable = icon_dir / "scalable" / "apps"
    scalable.mkdir(parents=True, exist_ok=True)
    svg_path = scalable / f"{name}.svg"
    svg_path.write_text(svg, encoding="utf-8")
    for size in APP_SIZES:
        out_dir = icon_dir / f"{size}x{size}" / "apps"
        out_dir.mkdir(parents=True, exist_ok=True)
        subprocess.run(
            ["rsvg-convert", "-w", str(size), "-h", str(size), "-o", str(out_dir / f"{name}.png"), str(svg_path)],
            check=False,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )


def write_index(stage: Path):
    icon_dir = stage / "usr/share/icons/PulsarSymbols"
    icon_dir.mkdir(parents=True, exist_ok=True)
    app_dirs = [f"{size}x{size}/apps" for size in APP_SIZES] + ["scalable/apps"]
    directories = [f"symbolic/{context}" for context in CONTEXTS] + app_dirs
    lines = [
        "[Icon Theme]",
        "Name=PulsarSymbols",
        "Comment=Apple SF Symbols icon theme for Pulsar OS",
        "Inherits=macOS-27-Icons,MacTahoe-blue-dark,Adwaita,hicolor",
        "Example=folder",
        "",
        "Directories=" + ",".join(directories),
        "",
    ]
    for context in CONTEXTS:
        lines += [
            f"[symbolic/{context}]",
            "Size=16",
            "MinSize=8",
            "MaxSize=512",
            f"Context={CONTEXT_NAMES[context]}",
            "Type=Scalable",
            "",
        ]
    for size in APP_SIZES:
        lines += [
            f"[{size}x{size}/apps]",
            f"Size={size}",
            f"MinSize={size}",
            f"MaxSize={size}",
            "Context=Applications",
            "Type=Fixed",
            "",
        ]
    lines += [
        "[scalable/apps]",
        "Size=512",
        "MinSize=16",
        "MaxSize=512",
        "Context=Applications",
        "Type=Scalable",
        "",
    ]
    (icon_dir / "index.theme").write_text("\n".join(lines), encoding="utf-8")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sf-glyphs", required=True, type=Path, help="sf-symbols-online/glyphs directory")
    parser.add_argument("--stage", required=True, type=Path, help="package staging directory")
    parser.add_argument("--settings-icon", type=Path, help="Settings app artwork (defaults to the bundled MacTahoe gear)")
    parser.add_argument("--finder-icon", type=Path, help="Finder app artwork (defaults to the bundled Forma SVG)")
    args = parser.parse_args()

    glyphs = args.sf_glyphs
    if not glyphs.is_dir():
        parser.error(f"glyph directory not found: {glyphs}")

    icon_dir = args.stage / "usr/share/icons/PulsarSymbols"
    cache: dict[str, str] = {}
    written = 0
    skipped = []

    for name, (context, symbol) in ICONS.items():
        glyph = glyphs / f"{symbol}.png"
        if not glyph.is_file():
            skipped.append(f"{name} -> {symbol}")
            continue
        key = f"{symbol}:{context}"
        if key not in cache:
            cache[key] = symbolic_svg(glyph, context)
        target = icon_dir / "symbolic" / context / f"{name}.svg"
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(cache[key], encoding="utf-8")
        written += 1

    assets = Path(__file__).resolve().parent.parent / "assets"
    finder_icon = args.finder_icon or assets / "finder.svg"
    if finder_icon.is_file():
        finder_svg = finder_icon.read_text(encoding="utf-8")
        # The finder needs both the launcher name used by Forma and the short one.
        for name in ("finder", "forma-finder", "io.github.egely1337.Mayonnaise.Finder"):
            install_app_icon(icon_dir, name, finder_svg)

    settings_icon = args.settings_icon or assets / "preferences-system.svg"
    if settings_icon.is_file():
        settings_svg = settings_icon.read_text(encoding="utf-8")
        for name in (
            "org.gnome.Settings",
            "system-settings",
            "preferences-system",
            "gnome-control-center",
        ):
            install_app_icon(icon_dir, name, settings_svg)

    write_index(args.stage)
    print(f"PulsarSymbols: {written} symbolic icons, {len(cache)} source glyphs")
    if skipped:
        print(f"Missing glyphs ({len(skipped)}): " + ", ".join(skipped[:12]), file=sys.stderr)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
