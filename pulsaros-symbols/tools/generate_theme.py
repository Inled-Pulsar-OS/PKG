#!/usr/bin/env python3
"""Build the PulsarSymbols icon theme from Ionicons (MIT licence).

GTK and GNOME Shell only recolour *symbolic SVG* icons (fills), so every Ionicons drawing is converted to a filled
outline (strokes become polygons, see ../../pulsar-uikit/tools/ionicons_geom.py) and written as a 16x16 symbolic SVG.
Each freedesktop icon name used by Pulsar OS is mapped to one Ionicons drawing (ICONS below):

  "ionicon-name"      one Ionicons file (plain name = filled, "-outline" = outline), vendored in third_party/ionicons
  "uikit:<Icon>"      a composition from pulsar-uikit/tools/gen_ionicons.py (sidebar, columns, keyboard, zoom...)
  "local:<name>"      a composition defined in LOCAL below (alignment, text styles, wifi off)

Nothing here is derived from Apple's SF Symbols. Offline and reproducible:

    python3 -m venv /tmp/v && /tmp/v/bin/pip install shapely svgelements
    /tmp/v/bin/python tools/generate_theme.py --stage .          # rewrite usr/share/icons/PulsarSymbols
    /tmp/v/bin/python tools/generate_theme.py --fetch --stage .  # (maintainers) refresh the vendored Ionicons

Commit the generated theme: package builds only copy it.
"""

from __future__ import annotations

import argparse
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT.parent / "pulsar-uikit" / "tools"))
from ionicons_geom import svg_geometry, custom_geometry, to_glyph, stroke, fetch_svgs  # noqa: E402
import gen_ionicons as uikit_icons  # noqa: E402  (CUSTOM compositions shared with uikit::Icon)
from shapely.geometry import LineString  # noqa: E402

ION_DIR = ROOT / "third_party" / "ionicons"
ION_VERSION = "8.1.1"

# Linux icon name -> (context, drawing). Contexts are the standard icon theme contexts.
ICONS: dict[str, tuple[str, str]] = {
    "go-previous-symbolic": ("actions", "chevron-back-outline"),
    "go-next-symbolic": ("actions", "chevron-forward-outline"),
    "go-up-symbolic": ("actions", "chevron-up-outline"),
    "go-down-symbolic": ("actions", "chevron-down-outline"),
    "pan-start-symbolic": ("actions", "chevron-back-outline"),
    "pan-end-symbolic": ("actions", "chevron-forward-outline"),
    "pan-up-symbolic": ("actions", "chevron-up-outline"),
    "pan-down-symbolic": ("actions", "chevron-down-outline"),
    "view-refresh-symbolic": ("actions", "refresh-outline"),
    "edit-copy-symbolic": ("actions", "copy-outline"),
    "edit-paste-symbolic": ("actions", "clipboard-outline"),
    "edit-delete-symbolic": ("actions", "trash-outline"),
    "edit-find-symbolic": ("actions", "search-outline"),
    "edit-undo-symbolic": ("actions", "arrow-undo-outline"),
    "edit-redo-symbolic": ("actions", "arrow-redo-outline"),
    "document-open-symbolic": ("actions", "folder-outline"),
    "document-save-symbolic": ("actions", "download-outline"),
    "document-new-symbolic": ("actions", "create-outline"),
    "list-add-symbolic": ("actions", "add-outline"),
    "list-remove-symbolic": ("actions", "remove-outline"),
    "window-close-symbolic": ("actions", "close-outline"),
    "open-menu-symbolic": ("actions", "ellipsis-horizontal"),
    "view-grid-symbolic": ("actions", "grid-outline"),
    "view-list-symbolic": ("actions", "list-outline"),
    "view-columns-symbolic": ("actions", "uikit:Columns"),
    "zoom-in-symbolic": ("actions", "uikit:ZoomIn"),
    "zoom-out-symbolic": ("actions", "uikit:ZoomOut"),
    "media-playback-start-symbolic": ("actions", "play"),
    "media-playback-pause-symbolic": ("actions", "pause"),
    "media-playback-stop-symbolic": ("actions", "stop"),
    "media-skip-forward-symbolic": ("actions", "play-forward"),
    "media-skip-backward-symbolic": ("actions", "play-back"),
    "sidebar-show-symbolic": ("actions", "uikit:Sidebar"),
    "sidebar-hide-symbolic": ("actions", "uikit:Sidebar"),
    "format-justify-left-symbolic": ("actions", "local:align-left"),
    "format-justify-center-symbolic": ("actions", "local:align-center"),
    "format-justify-right-symbolic": ("actions", "local:align-right"),
    "object-select-symbolic": ("actions", "checkmark-outline"),
    "starred-symbolic": ("actions", "star"),
    "non-starred-symbolic": ("actions", "star-outline"),
    "emblem-favorite-symbolic": ("actions", "heart"),
    "mail-send-symbolic": ("actions", "paper-plane"),
    "share-symbolic": ("actions", "share-outline"),
    "window-new-symbolic": ("actions", "duplicate-outline"),
    "bluetooth-symbolic": ("status", "bluetooth-outline"),
    "bluetooth-active-symbolic": ("status", "bluetooth-outline"),
    "bluetooth-paired-symbolic": ("status", "bluetooth-outline"),
    "network-wireless-symbolic": ("status", "wifi-outline"),
    "network-wireless-signal-excellent-symbolic": ("status", "wifi-outline"),
    "network-wireless-signal-good-symbolic": ("status", "wifi-outline"),
    "network-wireless-signal-ok-symbolic": ("status", "wifi-outline"),
    "network-wireless-signal-weak-symbolic": ("status", "wifi-outline"),
    "network-wireless-signal-none-symbolic": ("status", "local:wifi-off"),
    "network-wireless-offline-symbolic": ("status", "local:wifi-off"),
    "network-wireless-acquiring-symbolic": ("status", "wifi-outline"),
    "network-cellular-symbolic": ("status", "cellular-outline"),
    "network-cellular-3g-symbolic": ("status", "cellular-outline"),
    "network-cellular-4g-symbolic": ("status", "cellular-outline"),
    "audio-volume-high-symbolic": ("status", "volume-high"),
    "audio-volume-medium-symbolic": ("status", "volume-medium"),
    "audio-volume-low-symbolic": ("status", "volume-low"),
    "audio-volume-muted-symbolic": ("status", "volume-mute"),
    "audio-input-microphone-symbolic": ("status", "mic"),
    "battery-level-0-symbolic": ("status", "battery-dead-outline"),
    "battery-level-10-symbolic": ("status", "battery-dead-outline"),
    "battery-level-20-symbolic": ("status", "battery-half-outline"),
    "battery-level-30-symbolic": ("status", "battery-half-outline"),
    "battery-level-50-symbolic": ("status", "battery-half-outline"),
    "battery-level-70-symbolic": ("status", "battery-full-outline"),
    "battery-level-90-symbolic": ("status", "battery-full-outline"),
    "battery-level-100-symbolic": ("status", "battery-full-outline"),
    "battery-empty-symbolic": ("status", "battery-dead-outline"),
    "battery-full-symbolic": ("status", "battery-full-outline"),
    "battery-good-symbolic": ("status", "battery-full-outline"),
    "battery-low-symbolic": ("status", "battery-half-outline"),
    "battery-caution-symbolic": ("status", "battery-half-outline"),
    "user-available-symbolic": ("status", "person"),
    "user-away-symbolic": ("status", "person"),
    "user-busy-symbolic": ("status", "person"),
    "user-offline-symbolic": ("status", "person"),
    "user-invisible-symbolic": ("status", "person"),
    "notifications-symbolic": ("status", "notifications"),
    "notification-symbolic": ("status", "notifications"),
    "message-indicator-symbolic": ("status", "notifications"),
    "locked-symbolic": ("status", "lock-closed"),
    "unlocked-symbolic": ("status", "lock-open"),
    "changes-prevent-symbolic": ("status", "lock-closed"),
    "changes-allow-symbolic": ("status", "lock-open"),
    "airplane-mode-symbolic": ("status", "airplane"),
    "night-light-symbolic": ("status", "moon"),
    "display-brightness-symbolic": ("status", "sunny"),
    "weather-clear-symbolic": ("status", "sunny"),
    "weather-clear-night-symbolic": ("status", "cloudy-night"),
    "alarm-symbolic": ("status", "time"),
    "appointment-soon-symbolic": ("status", "calendar-outline"),
    "media-playback-playing-symbolic": ("status", "play-circle"),
    "dialog-information-symbolic": ("status", "information-circle"),
    "dialog-warning-symbolic": ("status", "warning"),
    "dialog-error-symbolic": ("status", "alert-circle"),
    "dialog-question-symbolic": ("status", "help-circle"),
    "audio-speakers-symbolic": ("devices", "volume-high"),
    "audio-headphones-symbolic": ("devices", "headset"),
    "audio-headset-symbolic": ("devices", "headset"),
    "camera-web-symbolic": ("devices", "camera"),
    "camera-photo-symbolic": ("devices", "camera-outline"),
    "camera-video-symbolic": ("devices", "videocam"),
    "input-keyboard-symbolic": ("devices", "uikit:Keyboard"),
    "printer-symbolic": ("devices", "print-outline"),
    "printer-network-symbolic": ("devices", "print"),
    "phone-symbolic": ("devices", "phone-portrait-outline"),
    "video-display-symbolic": ("devices", "desktop-outline"),
    "computer-symbolic": ("devices", "desktop-outline"),
    "drive-harddisk-symbolic": ("devices", "desktop-outline"),
    "drive-removable-media-symbolic": ("devices", "archive-outline"),
    "modem-symbolic": ("devices", "cellular-outline"),
    "folder-symbolic": ("places", "folder-outline"),
    "document-open-recent-symbolic": ("places", "time-outline"),
    "folder-documents-symbolic": ("places", "document-outline"),
    "folder-download-symbolic": ("places", "arrow-down-circle-outline"),
    "folder-music-symbolic": ("places", "musical-note-outline"),
    "folder-pictures-symbolic": ("places", "image-outline"),
    "folder-videos-symbolic": ("places", "film-outline"),
    "folder-desktop-symbolic": ("places", "desktop-outline"),
    "folder-publicshare-symbolic": ("places", "people-outline"),
    "folder-templates-symbolic": ("places", "copy-outline"),
    "folder-saved-search-symbolic": ("places", "search-outline"),
    "user-home-symbolic": ("places", "home-outline"),
    "user-trash-symbolic": ("places", "trash-outline"),
    "user-trash-full-symbolic": ("places", "trash"),
    "network-workgroup-symbolic": ("places", "people-outline"),
    "utilities-terminal-symbolic": ("apps", "terminal-outline"),
    "org.gnome.Terminal-symbolic": ("apps", "terminal-outline"),
    "system-settings-symbolic": ("apps", "settings-outline"),
    "preferences-system-symbolic": ("apps", "settings-outline"),
    "org.gnome.Settings-symbolic": ("apps", "settings-outline"),
    "web-browser-symbolic": ("apps", "globe-outline"),
    "accessories-text-editor-symbolic": ("apps", "document-text-outline"),
    "text-editor-symbolic": ("apps", "document-text-outline"),
    "accessories-calculator-symbolic": ("apps", "calculator-outline"),
    "calculator-symbolic": ("apps", "calculator-outline"),
    "app-store-symbolic": ("apps", "bag-handle"),
    "multimedia-player-symbolic": ("apps", "play-circle"),
    "image-viewer-symbolic": ("apps", "image-outline"),
    "accessories-camera-symbolic": ("apps", "camera-outline"),
    "mail-client-symbolic": ("apps", "mail"),
    "x-office-calendar-symbolic": ("apps", "calendar-outline"),
    "x-office-address-book-symbolic": ("apps", "person-circle"),
    "preferences-system-time-symbolic": ("apps", "time"),
    "preferences-system-power-symbolic": ("apps", "power-outline"),
    "security-high-symbolic": ("apps", "shield"),
    "help-browser-symbolic": ("apps", "help-circle-outline"),
    "user-info-symbolic": ("apps", "person-circle"),
    "applications-system-symbolic": ("apps", "settings-outline"),
    "applications-internet-symbolic": ("apps", "globe-outline"),
    "applications-multimedia-symbolic": ("apps", "play-circle"),
    "applications-graphics-symbolic": ("apps", "image-outline"),
    "applications-office-symbolic": ("apps", "reader-outline"),
    "applications-utilities-symbolic": ("apps", "construct-outline"),
    "applications-development-symbolic": ("apps", "hammer-outline"),
    "applications-games-symbolic": ("apps", "game-controller-outline"),
    "applications-education-symbolic": ("apps", "book"),
    "preferences-desktop-symbolic": ("apps", "settings-outline"),
    "network-wired-symbolic": ("status", "globe-outline"),
    "system-users-symbolic": ("status", "person-circle"),
    "text-x-generic-symbolic": ("mimetypes", "document-text-outline"),
    "text-plain-symbolic": ("mimetypes", "document-text-outline"),
    "text-html-symbolic": ("mimetypes", "reader-outline"),
    "image-x-generic-symbolic": ("mimetypes", "image-outline"),
    "audio-x-generic-symbolic": ("mimetypes", "musical-note-outline"),
    "video-x-generic-symbolic": ("mimetypes", "film-outline"),
    "application-pdf-symbolic": ("mimetypes", "reader-outline"),
    "application-zip-symbolic": ("mimetypes", "archive-outline"),
    "application-x-executable-symbolic": ("mimetypes", "terminal-outline"),
    "font-x-generic-symbolic": ("mimetypes", "text-outline"),
    "x-office-document-symbolic": ("mimetypes", "document"),
    "x-office-spreadsheet-symbolic": ("mimetypes", "grid"),
    "x-office-presentation-symbolic": ("mimetypes", "play-circle-outline"),
    "format-text-bold-symbolic": ("actions", "local:bold"),
    "format-text-italic-symbolic": ("actions", "local:italic"),
    "format-text-underline-symbolic": ("actions", "local:underline"),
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


def _l(x1, y1, x2, y2, w=32):
    return stroke("M%g %gL%g %g" % (x1, y1, x2, y2), w)


# Compositions only used by this theme (512 grid, same 32px round strokes as Ionicons).
LOCAL = {
    "align-left": [_l(64, 112, 448, 112), _l(64, 224, 320, 224), _l(64, 336, 448, 336), _l(64, 448, 320, 448)],
    "align-center": [_l(64, 112, 448, 112), _l(128, 224, 384, 224), _l(64, 336, 448, 336), _l(128, 448, 384, 448)],
    "align-right": [_l(64, 112, 448, 112), _l(192, 224, 448, 224), _l(64, 336, 448, 336), _l(192, 448, 448, 448)],
    "bold": [stroke("M176 80 V432 M176 80 H288 C352 80 384 112 384 160 C384 208 352 240 288 240 H176 "
                    "M176 240 H304 C368 240 400 272 400 336 C400 400 368 432 304 432 H176", 48)],
    "italic": [_l(208, 80, 384, 80), _l(128, 432, 304, 432), _l(320, 80, 192, 432)],
    "underline": [stroke("M160 80 V240 C160 304 200 344 256 344 C312 344 352 304 352 240 V80"), _l(128, 424, 384, 424)],
}


def read(name: str) -> str:
    return (ION_DIR / "svg" / f"{name}.svg").read_text()


def geometry(key: str):
    if key.startswith("uikit:"):
        icon = key[len("uikit:"):]
        c = uikit_icons.CUSTOM[icon]
        if "base" in c:
            return svg_geometry(uikit_icons._read(c["base"])).union(custom_geometry(c["adds"]))
        return custom_geometry(c["adds"], c.get("cuts", ()), c.get("fill", False))
    if key == "local:wifi-off":
        g = svg_geometry(read("wifi-outline"))
        slash = LineString([(3.2, 3.2), (20.8, 20.8)])
        return g.difference(slash.buffer(1.9)).union(slash.buffer(0.75, cap_style="round"))
    if key.startswith("local:"):
        return custom_geometry(LOCAL[key[len("local:"):]])
    return svg_geometry(read(key))


def symbolic_svg(key: str, context: str) -> str:
    width, height, data = to_glyph(geometry(key))
    max_dim = max(width, height)
    # Status and device icons in the top bar need to fill the 16px canvas edge-to-edge (~3% margin);
    # the others keep ~8%.
    pad_ratio = 0.03 if context in ("status", "devices") else 0.08
    total = max_dim * (1 + 2 * pad_ratio)
    min_x = (width - total) / 2
    min_y = (height - total) / 2
    return (
        f'<svg xmlns="http://www.w3.org/2000/svg" width="16" height="16" '
        f'viewBox="{min_x:.3f} {min_y:.3f} {total:.3f} {total:.3f}">'
        f'<path class="ColorScheme-Text" fill="currentColor" fill-rule="evenodd" d="{data}"/>'
        f'</svg>\n'
    )


def write_index(stage: pathlib.Path) -> None:
    icon_dir = stage / "usr/share/icons/PulsarSymbols"
    icon_dir.mkdir(parents=True, exist_ok=True)
    directories = [f"symbolic/{context}" for context in CONTEXTS]
    lines = [
        "[Icon Theme]",
        "Name=PulsarSymbols",
        "Comment=Ionicons-based symbolic icon theme for Pulsar OS",
        "Inherits=MacTahoe-blue-dark,Adwaita,hicolor",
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
    (icon_dir / "index.theme").write_text("\n".join(lines), encoding="utf-8")


def needed_ionicons() -> set[str]:
    # also used by tools/regen_extension_icons.py (menu bar, Control Center, Notification Center icons)
    names = {"wifi-outline", "volume-high", "volume-medium", "volume-low", "volume-mute", "volume-off", "tv-outline",
             "copy-outline", "moon", "play", "pause", "play-forward", "play-back", "scan-outline", "browsers-outline",
             "partly-sunny-outline", "sunny-outline", "sunny", "contrast-outline", "options-outline"}
    # also used by pulsaros-recovery/rust-recovery/tools/gen_icons.py
    names |= {"battery-full-outline", "battery-half-outline", "battery-dead-outline", "battery-charging-outline",
              "time-outline", "globe-outline", "server-outline", "terminal-outline", "git-network-outline",
              "lock-closed-outline", "lock-open-outline", "settings-outline", "checkmark-outline", "arrow-back-outline",
              "warning-outline", "refresh-outline", "rocket", "chatbox-ellipses", "wifi", "folder-outline", "folder-open-outline", "cube-outline",
              "checkmark-circle-outline", "alert-circle-outline", "download-outline", "power-outline", "ellipse-outline"}
    # also used by tools/regen_welcome_icons.py
    names |= {"chevron-back-outline", "chevron-forward-outline", "eye-outline", "eye-off-outline", "shield-checkmark-outline",
              "hardware-chip-outline", "color-palette-outline", "bag-handle-outline", "sparkles-outline",
              "chatbubble-ellipses-outline", "bluetooth-outline", "desktop-outline", "arrow-forward-outline", "close-outline"}
    for _ctx, key in ICONS.values():
        if key.startswith("uikit:"):
            c = uikit_icons.CUSTOM[key[len("uikit:"):]]
            if "base" in c:
                names.add(c["base"])
        elif not key.startswith("local:"):
            names.add(key)
    return names


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--stage", required=True, type=pathlib.Path, help="package staging directory")
    parser.add_argument("--fetch", action="store_true", help="re-download the pinned Ionicons release (needs network)")
    args = parser.parse_args()

    if args.fetch:
        print(fetch_svgs(needed_ionicons(), ION_DIR, ION_VERSION), "Ionicons vendored in", ION_DIR)
        # the uikit compositions read the uikit copy of the vendored SVGs
    icon_dir = args.stage / "usr/share/icons/PulsarSymbols"
    cache: dict[tuple[str, str], str] = {}
    for name, (context, key) in ICONS.items():
        if (key, context) not in cache:
            cache[(key, context)] = symbolic_svg(key, context)
        target = icon_dir / "symbolic" / context / f"{name}.svg"
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(cache[(key, context)], encoding="utf-8")
    write_index(args.stage)
    print(f"PulsarSymbols: {len(ICONS)} symbolic icons, {len(cache)} drawings")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
