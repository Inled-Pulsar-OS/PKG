#!/usr/bin/env python3
# -*- coding: utf-8 -*-
# ==============================================================================
# Pulsar OS - OOTB Setup Assistant (macOS Setup Assistant GTK4 & Libadwaita Style)
# ==============================================================================

import sys
import os
import argparse

# Parse CLI flags before anything else so we can bypass the witness check
parser = argparse.ArgumentParser(
    description="Pulsar OS OOTB Setup Assistant",
    add_help=True,
)
parser.add_argument(
    "--force",
    action="store_true",
    help="Run the assistant even if the system does not require setup (no witness file).",
)
parser.add_argument(
    "--test",
    action="store_true",
    help="Run in test mode: no system changes are applied, only the UI is shown.",
)
_args, _unknown = parser.parse_known_args()

if _args.test:
    os.environ["TEST_MODE"] = "1"

# Check OOTB witness flag before loading graphical libraries, bypass in test mode
if not _args.force and not os.path.exists("/etc/pulsar-need-setup") and "TEST_MODE" not in os.environ:
    print("OOTB setup not required. Exiting.")
    sys.exit(0)

import subprocess
import threading
import time
import re
import json
import shutil
import gi

gi.require_version('Gtk', '4.0')
gi.require_version('Adw', '1')
try:
    gi.require_version('WebKit', '6.0')
    from gi.repository import WebKit
    HAS_WEBKIT = True
except Exception:
    HAS_WEBKIT = False

from gi.repository import Gtk, Gdk, GLib, Adw, Gio, Pango

# ── Animated Fingerprint Widget (Native GTK4 Animated Symbolic Fingerprint) ──
class NativeAnimatedFingerprint(Gtk.Box):
    def __init__(self, size=130):
        super().__init__(orientation=Gtk.Orientation.VERTICAL)
        self.set_halign(Gtk.Align.CENTER)
        self.set_valign(Gtk.Align.CENTER)
        self.set_hexpand(True)
        self.set_vexpand(False)

        self.circle_box = Gtk.Box()
        self.circle_box.set_size_request(size, size)
        self.circle_box.set_halign(Gtk.Align.CENTER)
        self.circle_box.set_valign(Gtk.Align.CENTER)
        self.circle_box.add_css_class("touchid-circle-frame")
        self.circle_box.set_hexpand(False)
        self.circle_box.set_vexpand(False)

        self.icon = Gtk.Image.new_from_icon_name("fingerprint-symbolic")
        self.icon.set_pixel_size(int(size * 0.58))
        self.icon.set_halign(Gtk.Align.CENTER)
        self.icon.set_valign(Gtk.Align.CENTER)
        self.icon.add_css_class("touchid-fp-icon")

        overlay = Gtk.Overlay()
        overlay.set_halign(Gtk.Align.CENTER)
        overlay.set_valign(Gtk.Align.CENTER)
        overlay.set_child(self.circle_box)
        overlay.add_overlay(self.icon)
        self.append(overlay)
        self._pulse_timer = None

    def set_stage(self, stage, total_stages=8):
        self.circle_box.remove_css_class("retry")
        self.circle_box.add_css_class("pulse")
        if self._pulse_timer:
            GLib.source_remove(self._pulse_timer)
        self._pulse_timer = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 350, self._clear_pulse)

    def _clear_pulse(self):
        self.circle_box.remove_css_class("pulse")
        self._pulse_timer = None
        return GLib.SOURCE_REMOVE

    def set_retry(self):
        self.circle_box.remove_css_class("pulse")
        self.circle_box.add_css_class("retry")
        GLib.timeout_add(GLib.PRIORITY_DEFAULT, 450, self._clear_retry)

    def _clear_retry(self):
        self.circle_box.remove_css_class("retry")
        return GLib.SOURCE_REMOVE

    def set_completed(self):
        self.circle_box.remove_css_class("pulse")
        self.circle_box.remove_css_class("retry")
        self.circle_box.add_css_class("completed")
        self.icon.set_from_icon_name("emblem-ok-symbolic")

    def reset(self):
        self.circle_box.remove_css_class("pulse")
        self.circle_box.remove_css_class("retry")
        self.circle_box.remove_css_class("completed")
        self.icon.set_from_icon_name("fingerprint-symbolic")

    # Compatibility methods
    def evaluate_javascript(self, script, *args):
        if "setStage" in script:
            self.set_stage(1, 8)
        elif "setRetry" in script:
            self.set_retry()
        elif "setCompleted" in script:
            self.set_completed()

def create_animated_fingerprint_widget(size=130):
    return NativeAnimatedFingerprint(size)


# Custom CSS for Apple macOS OOTB Setup Look-and-Feel (Tahoe 26 Style)
CSS_DATA = """
/* ── Window & Backdrop ───────────────────────────────────────────── */
window {
    background-color: transparent;
    --bg-color: #f5f5f7;
    --card-bg: #ffffff;
    --card-border: rgba(0, 0, 0, 0.08);
    --text-color: #1d1d1f;
    --text-secondary: #86868b;
    --list-hover: rgba(0, 113, 227, 0.08);
    --entry-bg: #ffffff;
}
.dark-theme {
    --bg-color: #1e1e1f;
    --card-bg: #242426;
    --card-border: rgba(255, 255, 255, 0.12);
    --text-color: #f5f5f7;
    --text-secondary: #a1a1a6;
    --list-hover: rgba(255, 255, 255, 0.08);
    --entry-bg: #1c1c1e;
}
window, window * {
    font-family: 'SF Pro Display', 'Inter', -apple-system, sans-serif;
}
window, window label, window entry, window list, window list row {
    color: var(--text-color);
}

/* ── Centered Card Box ───────────────────────────────────────────── */
window .apple-box {
    background-color: var(--card-bg);
    border: 1px solid var(--card-border);
    border-radius: 26px;
    padding: 34px 40px 22px 40px;
    box-shadow: 0 24px 64px rgba(0, 0, 0, 0.24);
    min-width: 560px;
    min-height: 440px;
}
.dark-theme window .apple-box,
.dark-theme .apple-box {
    box-shadow: 0 28px 72px rgba(0, 0, 0, 0.55);
}

/* ── Typography ───────────────────────────────────────────────────── */
window label.welcome-title,
label.welcome-title {
    font-size: 24px;
    font-weight: 700;
    color: var(--text-color);
    margin-top: 4px;
    margin-bottom: 8px;
}
window label.welcome-subtitle,
label.welcome-subtitle {
    font-size: 13px;
    color: var(--text-secondary);
    margin-bottom: 14px;
}

/* ── Navigation Buttons (Pill Redondeados Medio Gordos) ───────────── */
button.apple-pill-arrow-btn {
    min-width: 38px;
    min-height: 38px;
    border-radius: 9999px;
    border: none;
    padding: 0;
    transition: all 120ms ease;
    background-color: rgba(142, 142, 147, 0.22);
    color: rgba(255, 255, 255, 0.30);
    box-shadow: none;
}

/* Enabled state: Vibrant Apple Blue */
button.apple-pill-arrow-btn:not(:disabled):not(.secondary) {
    background-color: #0071e3;
    color: #ffffff;
    box-shadow: 0 2px 8px rgba(0, 113, 227, 0.35);
}
button.apple-pill-arrow-btn:not(:disabled):not(.secondary):hover {
    background-color: #007bf5;
    box-shadow: 0 4px 12px rgba(0, 113, 227, 0.45);
    transform: scale(1.04);
}
button.apple-pill-arrow-btn:not(:disabled):not(.secondary):active {
    background-color: #0063c6;
    transform: scale(0.98);
}

/* Disabled state: strictly NOT blue, subtle translucent gray, unclickable */
button.apple-pill-arrow-btn:disabled,
button.apple-pill-arrow-btn:disabled:hover,
button.apple-pill-arrow-btn:disabled:active {
    background-color: rgba(142, 142, 147, 0.20);
    color: rgba(255, 255, 255, 0.25);
    box-shadow: none;
    transform: none;
    opacity: 0.38;
}
button.apple-pill-arrow-btn:disabled image {
    opacity: 0.30;
}

/* Secondary (Back button) */
button.apple-pill-arrow-btn.secondary {
    background-color: rgba(142, 142, 147, 0.18);
    color: var(--text-color);
    box-shadow: none;
}
.dark-theme button.apple-pill-arrow-btn.secondary {
    background-color: rgba(255, 255, 255, 0.15);
    color: #f5f5f7;
}
button.apple-pill-arrow-btn.secondary:hover {
    background-color: rgba(142, 142, 147, 0.28);
}
.dark-theme button.apple-pill-arrow-btn.secondary:hover {
    background-color: rgba(255, 255, 255, 0.25);
}
button.apple-pill-arrow-btn.secondary:disabled {
    opacity: 0.25;
    background-color: rgba(142, 142, 147, 0.10);
}

/* Legacy button class fallback */
window .apple-box button.pulsar-continue-btn,
window button.pulsar-continue-btn {
    background-color: #0071e3;
    border-radius: 9999px;
    font-size: 13px;
    font-weight: 500;
    padding: 6px 20px;
    min-height: 32px;
    border: none;
    color: #ffffff;
}
window button.secondary-action {
    background-color: var(--bg-color);
    color: var(--text-color);
    border-radius: 9999px;
    font-size: 13px;
    font-weight: 500;
    padding: 6px 20px;
    min-height: 32px;
    border: 1px solid var(--card-border);
}

/* ── Apple Setup Assistant Lists (Finitas y Centradas) ────────────── */
.apple-thin-list-box {
    background-color: transparent;
    border: 1px solid var(--card-border);
    border-radius: 8px;
    padding: 2px;
}
.apple-thin-list-box list {
    background-color: transparent;
}
.apple-thin-list-box list row {
    padding: 3px 8px;
    min-height: 25px;
    border-radius: 6px;
    margin: 1px 2px;
    background-color: transparent;
    border: none;
    transition: all 100ms ease;
}
.apple-thin-list-box list row label {
    font-size: 13px;
    font-weight: 400;
    color: var(--text-color);
}
.apple-thin-list-box list row:hover:not(:selected) {
    background-color: var(--list-hover);
}
.apple-thin-list-box list row:selected,
window list row:selected,
window listview row:selected {
    background-color: #0071e3;
    background: #0071e3;
}
.apple-thin-list-box list row:selected label,
window list row:selected label {
    color: #ffffff;
    font-weight: 600;
}

/* ── Entries & Search ────────────────────────────────────────────── */
window entry,
entry.apple-search-entry {
    background-color: var(--entry-bg);
    border: 1px solid var(--card-border);
    border-radius: 8px;
    color: var(--text-color);
    padding: 5px 10px;
    font-size: 13px;
}
window entry:focus {
    border-color: #0071e3;
}

/* ── Legal Disclaimer Footer ─────────────────────────────────────── */
.ootb-legal-footer {
    font-size: 11px;
    color: rgba(255, 255, 255, 0.88);
    text-shadow: 0 1px 4px rgba(0, 0, 0, 0.7);
    margin-bottom: 22px;
    line-height: 1.4;
}

/* ── User Avatar Selection ───────────────────────────────────────── */
button.avatar-btn {
    border-radius: 9999px;
    padding: 3px;
    background-color: transparent;
    border: 3.5px solid transparent;
    transition: all 120ms ease;
}
button.avatar-btn:hover {
    background-color: rgba(0, 113, 227, 0.12);
    border-color: rgba(0, 113, 227, 0.35);
}
button.avatar-btn.selected {
    border-color: #0071e3;
    background-color: rgba(0, 113, 227, 0.22);
}

/* ── Express Setup Summary Card ──────────────────────────────────── */
.summary-card {
    background-color: transparent;
    border: 1px solid var(--card-border);
    border-radius: 12px;
    padding: 12px 18px;
    min-width: 320px;
}
.summary-row-label {
    font-size: 13px;
    color: var(--text-secondary);
}
.summary-row-value {
    font-size: 13px;
    font-weight: 600;
    color: var(--text-color);
}
button.customize-settings-btn {
    background: transparent;
    border: none;
    color: #0071e3;
    font-size: 13px;
    font-weight: 500;
    padding: 6px 14px;
    border-radius: 9999px;
}
button.customize-settings-btn:hover {
    background-color: rgba(0, 113, 227, 0.08);
}

/* ── Theme Cards ─────────────────────────────────────────────────── */
.theme-card {
    border-radius: 12px;
    padding: 12px 14px;
    border: 1.5px solid var(--card-border);
    background-color: var(--entry-bg);
    transition: all 150ms ease;
}
.theme-card.selected {
    border-color: #0071e3;
    box-shadow: 0 0 0 1px #0071e3, 0 4px 12px rgba(0, 113, 227, 0.25);
}
.theme-preview-dark {
    min-width: 110px;
    min-height: 70px;
    border-radius: 8px;
    background: linear-gradient(135deg, #1c1c1e 0%, #2c2c2e 100%);
    border: 1px solid rgba(255, 255, 255, 0.1);
}
.theme-preview-glass {
    min-width: 110px;
    min-height: 70px;
    border-radius: 8px;
    background: linear-gradient(135deg, rgba(30, 30, 40, 0.85) 0%, rgba(50, 60, 80, 0.7) 100%);
    border: 1px solid rgba(0, 113, 227, 0.4);
}
.theme-preview-light {
    min-width: 110px;
    min-height: 70px;
    border-radius: 8px;
    background: linear-gradient(135deg, #f5f5f7 0%, #ffffff 100%);
    border: 1px solid rgba(0, 0, 0, 0.1);
}
.theme-card-title {
    font-size: 13px;
    font-weight: 600;
    color: var(--text-color);
}
.theme-card-badge {
    font-size: 11px;
    color: var(--text-secondary);
}

/* ── Wi-Fi Status Badge ──────────────────────────────────────────── */
.wifi-badge {
    font-size: 12px;
    padding: 4px 12px;
    border-radius: 9999px;
    background-color: rgba(142, 142, 147, 0.15);
    color: var(--text-secondary);
}
.wifi-badge.connected {
    background-color: rgba(52, 199, 89, 0.15);
    color: #248a3d;
}
.wifi-badge.error {
    background-color: rgba(255, 59, 48, 0.15);
    color: #d70015;
}
.progress-bar-thin trough {
    min-height: 4px;
    border-radius: 2px;
    background-color: rgba(128, 128, 128, 0.2);
}
.progress-bar-thin progress {
    min-height: 4px;
    border-radius: 2px;
    background-color: #0071e3;
}
.progress-text {
    font-size: 12px;
    color: var(--text-secondary);
}
"""


COMMON_LANGS = {
    "es_ES": "Español (España)",
    "en_US": "English (United States)",
    "en_GB": "English (United Kingdom)",
    "fr_FR": "Français (France)",
    "de_DE": "Deutsch (Deutschland)",
    "it_IT": "Italiano (Italia)",
    "pt_BR": "Português (Brasil)",
    "pt_PT": "Português (Portugal)",
    "ru_RU": "Русский (Россия)",
    "zh_CN": "中文 (中国)",
    "ja_JP": "日本語 (日本)",
}

def get_all_countries():
    countries = []
    json_path = "/usr/share/iso-codes/json/iso_3166-1.json"
    if not os.path.exists(json_path):
        raise FileNotFoundError(f"Country database not found: {json_path}")
    with open(json_path, "r") as f:
        data = json.load(f)
        for entry in data.get("3166-1", []):
            name = entry.get("name")
            if name:
                countries.append(name)
    if not countries:
        raise ValueError("No countries found in country database.")
    return sorted(list(set(countries)))

def get_all_supported_locales():
    locales = []
    supported_path = "/usr/share/i18n/SUPPORTED"
    if not os.path.exists(supported_path):
        raise FileNotFoundError(f"Supported locales database not found: {supported_path}")
    with open(supported_path, "r") as f:
        for line in f:
            line = line.strip()
            if not line:
                continue
            parts = line.split()
            if len(parts) >= 1:
                loc = parts[0]
                if "UTF-8" in loc or "utf8" in loc or "utf-8" in loc:
                    locales.append(loc)
    if not locales:
        raise ValueError("No UTF-8 locales found in supported locales.")
    return sorted(list(set(locales)))

def get_readable_locale_name(loc):
    code = loc.split(".")[0]
    if code in COMMON_LANGS:
        return COMMON_LANGS[code]
    parts = code.split("_")
    if len(parts) == 2:
        return f"{parts[0].lower()} ({parts[1].upper()})"
    return code

def get_all_keymaps():
    out = subprocess.check_output(["localectl", "list-x11-keymap-layouts"], text=True)
    layouts = [line.strip() for line in out.split("\n") if line.strip()]
    if not layouts:
        raise ValueError("No keyboard layouts returned by localectl.")
    return sorted(list(set(layouts)))

def get_all_timezones():
    out = subprocess.check_output(["timedatectl", "list-timezones"], text=True)
    timezones = [line.strip() for line in out.split("\n") if line.strip()]
    if not timezones:
        raise ValueError("No timezones returned by timedatectl.")
    return sorted(list(set(timezones)))

def get_system_face_images():
    # Debian ships default GNOME faces in /usr/share/pixmaps/faces/.
    # Arch has no system faces, so we fall back to the bundled set shipped
    # by pulsaros-welcome under /usr/share/pulsaros/avatars/.
    faces = []
    for faces_dir in ("/usr/share/pixmaps/faces/", "/usr/share/pulsaros/avatars/"):
        if not os.path.isdir(faces_dir):
            continue
        for file in sorted(os.listdir(faces_dir)):
            if file.endswith(".jpg") or file.endswith(".png"):
                faces.append(os.path.join(faces_dir, file))
        if faces:
            break
    if not faces:
        return faces
    return sorted(faces)[:6]


def get_existing_groups():
    groups = set()
    try:
        with open("/etc/group", "r") as f:
            for line in f:
                if ":" in line:
                    groups.add(line.split(":")[0])
    except Exception:
        pass
    return groups


def get_active_network():
    """Returns dict with active connection info or None: {'type': 'wifi'|'ethernet', 'name': str, 'device': str}"""
    if "TEST_MODE" in os.environ:
        return {"type": "wifi", "name": "Skynet-5", "device": "wlan0"}
    try:
        res = subprocess.run(
            ["nmcli", "-t", "-f", "DEVICE,TYPE,STATE,CONNECTION", "dev"],
            capture_output=True, text=True, timeout=3
        )
        if res.returncode == 0:
            for line in res.stdout.strip().splitlines():
                parts = line.split(":")
                if len(parts) >= 4:
                    dev, dev_type, state, conn = parts[0], parts[1], parts[2], parts[3]
                    if state == "connected":
                        return {"type": dev_type, "name": conn or dev, "device": dev}
    except Exception:
        pass
    return None


def get_wifi_scan_results():
    """Returns list of unique wifi networks sorted by signal strength."""
    if "TEST_MODE" in os.environ:
        return [
            {"ssid": "Skynet-5", "signal": 100, "security": "WPA3", "in_use": True},
            {"ssid": "Office_WiFi", "signal": 80, "security": "WPA2", "in_use": False},
            {"ssid": "Guest_Network", "signal": 60, "security": "", "in_use": False},
        ]
    networks = []
    seen = set()
    try:
        res = subprocess.run(
            ["nmcli", "-t", "-f", "SSID,SIGNAL,SECURITY,IN-USE", "dev", "wifi", "list"],
            capture_output=True, text=True, timeout=6
        )
        if res.returncode == 0:
            for line in res.stdout.strip().splitlines():
                parts = line.split(":")
                if len(parts) >= 4:
                    ssid = parts[0].replace("\\:", ":").strip()
                    if not ssid:
                        continue
                    if ssid in seen:
                        continue
                    seen.add(ssid)
                    try:
                        sig = int(parts[1])
                    except Exception:
                        sig = 50
                    sec = parts[2].strip()
                    in_use = "*" in parts[3]
                    networks.append({
                        "ssid": ssid,
                        "signal": sig,
                        "security": sec,
                        "in_use": in_use
                    })
    except Exception:
        pass
    networks.sort(key=lambda x: (not x["in_use"], -x["signal"]))
    return networks


def nmcli_connect_wifi(ssid, password=""):
    """Connect to a Wi-Fi network. Returns (success: bool, message: str)"""
    if "TEST_MODE" in os.environ:
        return True, "Connected successfully."
    try:
        cmd = ["nmcli", "dev", "wifi", "connect", ssid]
        if password:
            cmd.extend(["password", password])
        res = subprocess.run(cmd, capture_output=True, text=True, timeout=25)
        if res.returncode == 0:
            return True, res.stdout.strip() or "Connected successfully."
        else:
            return False, res.stderr.strip() or res.stdout.strip() or "Connection failed."
    except Exception as e:
        return False, str(e)


def has_fingerprint_hardware():
    if "TEST_MODE" in os.environ:
        return True
    try:
        import dbus
        bus = dbus.SystemBus()
        mgr = bus.get_object('net.reactivated.Fprint', '/net/reactivated/Fprint/Manager')
        devs = mgr.GetDevices(dbus_interface='net.reactivated.Fprint.Manager')
        if devs and len(devs) > 0:
            return True
    except Exception:
        pass
    if shutil.which("fprintd-list"):
        try:
            res = subprocess.run(["fprintd-list"], capture_output=True, text=True, timeout=2)
            if "found 1 devices" in res.stdout or "Using device" in res.stdout:
                return True
        except Exception:
            pass
    return False


def has_camera_hardware():
    if "TEST_MODE" in os.environ:
        return True
    return any(os.path.exists(f"/dev/video{i}") for i in range(4))


def has_face_id_hardware():
    """Face ID needs a webcam AND a CPU with AVX2 (the Gaze engine requires it)."""
    if "TEST_MODE" in os.environ:
        return True
    if not has_camera_hardware():
        return False
    try:
        with open("/proc/cpuinfo", "r") as f:
            if " avx2" in f.read():
                return True
    except Exception:
        pass
    return False

def get_num_enroll_stages():
    try:
        res = subprocess.run([
            "gdbus", "call", "--system",
            "--dest", "net.reactivated.Fprint",
            "--object-path", "/net/reactivated/Fprint/Device/0",
            "--method", "org.freedesktop.DBus.Properties.Get",
            "net.reactivated.Fprint.Device", "num-enroll-stages"
        ], capture_output=True, text=True, timeout=2)
        if res.returncode == 0:
            val = res.stdout.strip().replace("(<", "").replace(">,)", "").replace("uint32", "").replace("(", "").replace(")", "").strip()
            return max(5, int(val))
    except Exception:
        pass
    return 13



def get_country_defaults(country_name):
    if not country_name:
        return {'locale': 'en_US.UTF-8', 'layout': 'us', 'timezone': 'UTC'}
    c_lower = country_name.lower()
    if any(s in c_lower for s in ['spain', 'españa']):
        return {'locale': 'es_ES.UTF-8', 'layout': 'es', 'timezone': 'Europe/Madrid'}
    elif any(s in c_lower for s in ['mexico', 'méxico']):
        return {'locale': 'es_MX.UTF-8', 'layout': 'latam', 'timezone': 'America/Mexico_City'}
    elif any(s in c_lower for s in ['argentina']):
        return {'locale': 'es_AR.UTF-8', 'layout': 'latam', 'timezone': 'America/Argentina/Buenos_Aires'}
    elif any(s in c_lower for s in ['colombia']):
        return {'locale': 'es_CO.UTF-8', 'layout': 'latam', 'timezone': 'America/Bogota'}
    elif any(s in c_lower for s in ['chile']):
        return {'locale': 'es_CL.UTF-8', 'layout': 'latam', 'timezone': 'America/Santiago'}
    elif any(s in c_lower for s in ['peru', 'perú']):
        return {'locale': 'es_PE.UTF-8', 'layout': 'latam', 'timezone': 'America/Lima'}
    elif any(s in c_lower for s in ['united kingdom']):
        return {'locale': 'en_GB.UTF-8', 'layout': 'gb', 'timezone': 'Europe/London'}
    elif any(s in c_lower for s in ['united states']):
        return {'locale': 'en_US.UTF-8', 'layout': 'us', 'timezone': 'America/New_York'}
    elif any(s in c_lower for s in ['france']):
        return {'locale': 'fr_FR.UTF-8', 'layout': 'fr', 'timezone': 'Europe/Paris'}
    elif any(s in c_lower for s in ['germany', 'deutschland']):
        return {'locale': 'de_DE.UTF-8', 'layout': 'de', 'timezone': 'Europe/Berlin'}
    elif any(s in c_lower for s in ['italy', 'italia']):
        return {'locale': 'it_IT.UTF-8', 'layout': 'it', 'timezone': 'Europe/Rome'}
    elif any(s in c_lower for s in ['brazil', 'brasil']):
        return {'locale': 'pt_BR.UTF-8', 'layout': 'br', 'timezone': 'America/Sao_Paulo'}
    elif any(s in c_lower for s in ['portugal']):
        return {'locale': 'pt_PT.UTF-8', 'layout': 'pt', 'timezone': 'Europe/Lisbon'}
    return {'locale': 'en_US.UTF-8', 'layout': 'us', 'timezone': 'UTC'}


def detect_system_defaults():
    alpha2 = None
    country = None
    tz = None
    online_success = False

    # 1. Multi-source GeoIP probes (2.5s timeout per provider)
    endpoints = [
        ('https://ipwho.is/', lambda d: (d.get('country_code'), d.get('country'), d.get('timezone', {}).get('id')) if d.get('success') else None),
        ('http://ip-api.com/json/', lambda d: (d.get('countryCode'), d.get('country'), d.get('timezone')) if d.get('status') == 'success' else None),
        ('https://freeipapi.com/api/json', lambda d: (d.get('countryCode'), d.get('countryName'), (d.get('timeZones') or [None])[0]) if d.get('countryCode') else None),
        ('https://ipapi.co/json/', lambda d: (d.get('country_code'), d.get('country_name'), d.get('timezone')) if d.get('country_code') and not d.get('error') else None),
        ('https://get.geojs.io/v1/ip/geo.json', lambda d: (d.get('country_code'), d.get('country'), d.get('timezone')) if d.get('country_code') else None),
    ]
    for url, parser in endpoints:
        try:
            req = urllib.request.Request(url, headers={'User-Agent': 'Mozilla/5.0 (PulsarOS)'})
            with urllib.request.urlopen(req, timeout=2.5) as resp:
                if resp.status == 200:
                    data = json.loads(resp.read().decode('utf-8'))
                    res = parser(data)
                    if res and res[0]:
                        alpha2, country, tz = res
                        online_success = True
                        break
        except Exception:
            continue

    # 2. Hardware Wi-Fi regulatory domain probe (iw reg get)
    # Ignore '00', 'ZZ' and 'US' because virtual/VM Wi-Fi drivers default to US regdom.
    if not alpha2:
        try:
            out = subprocess.check_output(['iw', 'reg', 'get'], text=True, stderr=subprocess.DEVNULL)
            for m in re.finditer(r'country\s+([A-Z]{2}):', out):
                code = m.group(1).upper()
                if code not in ('00', 'ZZ', 'US'):
                    alpha2 = code
                    break
        except Exception:
            pass

    # 3. System Timezone probe (timedatectl / /etc/localtime / /etc/timezone)
    if not tz or tz == 'UTC':
        try:
            out = subprocess.check_output(
                ['timedatectl', 'show', '--property=Timezone', '--value'],
                text=True, stderr=subprocess.DEVNULL
            ).strip()
            if out and out != 'UTC':
                tz = out
        except Exception:
            pass
        if (not tz or tz == 'UTC') and os.path.islink('/etc/localtime'):
            try:
                target = os.path.realpath('/etc/localtime')
                if 'zoneinfo/' in target:
                    t = target.split('zoneinfo/')[-1]
                    if t and t != 'UTC':
                        tz = t
            except Exception:
                pass
        if (not tz or tz == 'UTC') and os.path.exists('/etc/timezone'):
            try:
                with open('/etc/timezone', 'r', encoding='utf-8') as f:
                    c = f.read().strip()
                    if c and c != 'UTC':
                        tz = c
            except Exception:
                pass

    # 4. Map Timezone -> Country Code if alpha2 still missing
    if not alpha2 and tz and tz != 'UTC':
        tz_to_cc = {}
        for zpath in ['/usr/share/zoneinfo/zone1970.tab', '/usr/share/zoneinfo/zone.tab']:
            if os.path.exists(zpath):
                try:
                    with open(zpath, 'r', encoding='utf-8') as f:
                        for line in f:
                            line = line.strip()
                            if not line or line.startswith('#'): continue
                            parts = line.split('\t')
                            if len(parts) >= 3:
                                cc = parts[0].split(',')[0].strip()
                                zone = parts[2].strip()
                                tz_to_cc[zone] = cc
                except Exception:
                    pass
        alpha2 = tz_to_cc.get(tz)
        if not alpha2:
            tz_base = tz.split('/')[-1]
            for zone, cc in tz_to_cc.items():
                if zone.endswith('/' + tz_base):
                    alpha2 = cc
                    break

    # 5. System Locale & Layout probe
    system_locale = os.environ.get('LANG', '')
    system_layout = ''
    try:
        out = subprocess.check_output(['localectl', 'status'], text=True, stderr=subprocess.DEVNULL)
        for line in out.splitlines():
            line = line.strip()
            if line.startswith('System Locale:'):
                m = re.search(r'LANG=([^\s]+)', line)
                if m: system_locale = m.group(1)
            elif line.startswith('X11 Layout:'):
                system_layout = line.split(':', 1)[1].strip()
            elif line.startswith('VC Keymap:') and not system_layout:
                system_layout = line.split(':', 1)[1].strip()
    except Exception:
        pass
    if not system_locale and os.path.exists('/etc/locale.conf'):
        try:
            with open('/etc/locale.conf') as f:
                for line in f:
                    if line.startswith('LANG='):
                        system_locale = line.split('=', 1)[1].strip().strip('"\'')
        except Exception:
            pass

    if not alpha2 and system_locale and '_' in system_locale:
        if system_locale not in ('en_US.UTF-8', 'en_US.utf8', 'C.UTF-8', 'C', 'POSIX'):
            part = system_locale.split('_')[1].split('.')[0]
            if len(part) == 2:
                alpha2 = part.upper()

    # 6. Map alpha2 to Country Name in iso_3166-1.json
    if alpha2:
        try:
            with open('/usr/share/iso-codes/json/iso_3166-1.json') as f:
                d = json.load(f)
                for e in d.get('3166-1', []):
                    if e.get('alpha_2') == alpha2:
                        country = e.get('name')
                        break
        except Exception:
            pass

    # 7. Defaults mapping by country code
    country_defaults = {
        'ES': {'locale': 'es_ES.UTF-8', 'layout': 'es', 'tz': 'Europe/Madrid', 'name': 'Spain'},
        'MX': {'locale': 'es_MX.UTF-8', 'layout': 'latam', 'tz': 'America/Mexico_City', 'name': 'Mexico'},
        'AR': {'locale': 'es_AR.UTF-8', 'layout': 'latam', 'tz': 'America/Argentina/Buenos_Aires', 'name': 'Argentina'},
        'CO': {'locale': 'es_CO.UTF-8', 'layout': 'latam', 'tz': 'America/Bogota', 'name': 'Colombia'},
        'CL': {'locale': 'es_CL.UTF-8', 'layout': 'latam', 'tz': 'America/Santiago', 'name': 'Chile'},
        'PE': {'locale': 'es_PE.UTF-8', 'layout': 'latam', 'tz': 'America/Lima', 'name': 'Peru'},
        'US': {'locale': 'en_US.UTF-8', 'layout': 'us', 'tz': 'America/New_York', 'name': 'United States'},
        'GB': {'locale': 'en_GB.UTF-8', 'layout': 'gb', 'tz': 'Europe/London', 'name': 'United Kingdom'},
        'FR': {'locale': 'fr_FR.UTF-8', 'layout': 'fr', 'tz': 'Europe/Paris', 'name': 'France'},
        'DE': {'locale': 'de_DE.UTF-8', 'layout': 'de', 'tz': 'Europe/Berlin', 'name': 'Germany'},
        'IT': {'locale': 'it_IT.UTF-8', 'layout': 'it', 'tz': 'Europe/Rome', 'name': 'Italy'},
        'PT': {'locale': 'pt_PT.UTF-8', 'layout': 'pt', 'tz': 'Europe/Lisbon', 'name': 'Portugal'},
        'BR': {'locale': 'pt_BR.UTF-8', 'layout': 'br', 'tz': 'America/Sao_Paulo', 'name': 'Brazil'},
    }

    c_def = country_defaults.get(alpha2, {})
    if not country and c_def.get('name'):
        country = c_def.get('name')

    final_tz = tz if (tz and tz != 'UTC') else c_def.get('tz')
    final_layout = system_layout if (system_layout and system_layout != 'us') or alpha2 == 'US' else (c_def.get('layout') or 'us')
    if c_def.get('locale') and (online_success or system_locale in ('', 'C', 'C.UTF-8', 'POSIX', 'en_US.UTF-8', 'en_US.utf8')):
        final_locale = c_def['locale']
    else:
        final_locale = system_locale if system_locale else (c_def.get('locale') or 'en_US.UTF-8')

    # Success condition: Must have reliable online GeoIP or non-UTC system timezone + concrete country
    is_success = bool((online_success or (tz and tz != 'UTC')) and country and final_tz and final_tz != 'UTC' and final_layout and final_locale)

    # Offline / VM fallback: never skip Express Setup. Use sensible presets (editable by the user)
    # and let the UI refine them in the background once GeoIP becomes reachable.
    is_fallback = False
    if not is_success:
        is_fallback = True
        fb_code = alpha2 if alpha2 in country_defaults else 'US'
        fb = country_defaults[fb_code]
        alpha2 = fb_code
        country = country or fb['name']
        final_tz = final_tz if (final_tz and final_tz != 'UTC') else fb['tz']
        final_layout = final_layout or fb['layout']
        final_locale = final_locale or fb['locale']
        is_success = True

    return {
        'success': is_success,
        'fallback': is_fallback,
        'country': country,
        'country_code': alpha2,
        'timezone': final_tz,
        'layout': final_layout,
        'locale': final_locale
    }


def create_hero_icon(name, fallback="preferences-desktop-locale-symbolic"):
    svg_paths = [
        f"/usr/share/pulsaros/icons/{name}.svg",
        os.path.join(os.path.dirname(os.path.abspath(__file__)), "icons", f"{name}.svg") if "__file__" in globals() else ""
    ]
    for p in svg_paths:
        if p and os.path.exists(p):
            img = Gtk.Image.new_from_file(p)
            img.set_pixel_size(64)
            img.set_halign(Gtk.Align.CENTER)
            img.set_margin_bottom(6)
            return img
    img = Gtk.Image.new_from_icon_name(fallback)
    img.set_pixel_size(64)
    img.add_css_class("symbolic-blue")
    img.set_halign(Gtk.Align.CENTER)
    img.set_margin_bottom(6)
    return img

class OOTBWindow(Adw.ApplicationWindow):
    def __init__(self, app):
        super().__init__(application=app)
        self.set_title("Pulsar OS Setup Assistant")
        self.set_resizable(False)

        if "TEST_MODE" not in os.environ:
            self.set_decorated(False)
            display = Gdk.Display.get_default()
            monitors = display.get_monitors()
            if monitors and len(monitors) > 0:
                geo = monitors[0].get_geometry()
                self.set_default_size(geo.width, geo.height)
            else:
                self.set_default_size(1920, 1080)
            self.fullscreen()
        else:
            self.set_default_size(1120, 750)

        self.apply_css()

        # Root layout with blurred background wallpaper
        root_overlay = Gtk.Overlay()
        root_overlay.set_hexpand(True)
        root_overlay.set_vexpand(True)

        bg_pic = Gtk.Picture()
        blurred_bg = "/usr/share/backgrounds/pulsar-os-tahoe-blurred.png"
        if not os.path.exists(blurred_bg):
            blurred_bg = "/usr/share/backgrounds/pulsar-os-tahoe.png"
        if os.path.exists(blurred_bg):
            bg_pic.set_file(Gio.File.new_for_path(blurred_bg))
        bg_pic.set_content_fit(Gtk.ContentFit.COVER)
        bg_pic.set_hexpand(True)
        bg_pic.set_vexpand(True)
        root_overlay.set_child(bg_pic)

        fg_vbox = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
        fg_vbox.set_hexpand(True)
        fg_vbox.set_vexpand(True)

        top_spacer = Gtk.Box()
        top_spacer.set_vexpand(True)
        fg_vbox.append(top_spacer)

        self.card_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=0)
        self.card_box.add_css_class("apple-box")
        self.card_box.set_size_request(560, 440)
        self.card_box.set_valign(Gtk.Align.CENTER)
        self.card_box.set_halign(Gtk.Align.CENTER)
        fg_vbox.append(self.card_box)

        bottom_spacer = Gtk.Box()
        bottom_spacer.set_vexpand(True)
        fg_vbox.append(bottom_spacer)

        # Footer legal text
        self.legal_footer = Gtk.Label(
            label="Licensed under MIT-INLED (license.inled.es)"
        )
        self.legal_footer.add_css_class("ootb-legal-footer")
        self.legal_footer.set_justify(Gtk.Justification.CENTER)
        fg_vbox.append(self.legal_footer)

        # ViewStack for pages
        self.stack = Adw.ViewStack()
        self.stack.set_vexpand(True)
        self.card_box.append(self.stack)

        # Navigation bar
        self.nav_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL)
        self.nav_box.set_margin_top(14)
        self.nav_box.set_margin_bottom(2)

        # Back pill arrow button (←)
        self.btn_back = Gtk.Button()
        self.btn_back.add_css_class("apple-pill-arrow-btn")
        self.btn_back.add_css_class("secondary")
        back_svg = "/usr/share/pulsaros/icons/arrow-left.svg"
        if os.path.exists(back_svg):
            self.btn_back.set_child(Gtk.Image.new_from_file(back_svg))
        else:
            self.btn_back.set_child(Gtk.Image.new_from_icon_name("go-previous-symbolic"))
        self.btn_back.connect("clicked", self.on_back_clicked)
        self.btn_back.set_visible(False)
        self.nav_box.append(self.btn_back)

        self.btn_header_back = self.btn_back  # compatibility alias

        nav_spacer = Gtk.Box()
        nav_spacer.set_hexpand(True)
        self.nav_box.append(nav_spacer)

        # Next pill arrow button (→)
        self.btn_next = Gtk.Button()
        self.btn_next.add_css_class("apple-pill-arrow-btn")
        self.set_next_button_arrow()
        self.btn_next.connect("clicked", self.on_next_clicked)
        self.btn_next.set_sensitive(True)
        self.nav_box.append(self.btn_next)

        self.card_box.append(self.nav_box)

        root_overlay.add_overlay(fg_vbox)
        self.set_content(root_overlay)

        # Load system configurations dynamically and auto-detect
        self.country_list = get_all_countries()
        self.locale_list = get_all_supported_locales()
        self.keymap_list = get_all_keymaps()
        self.timezone_list = get_all_timezones()
        self.face_images = get_system_face_images()

        self.defaults = detect_system_defaults()
        self.detection_successful = self.defaults.get('success', False)
        self.selected_country = self.defaults.get('country')
        self.selected_wifi_ssid = None
        self.selected_language = self.defaults.get('locale')
        self.selected_keymap = self.defaults.get('layout')
        self.selected_timezone = self.defaults.get('timezone')
        self.selected_avatar_path = self.face_images[0] if self.face_images else None
        self.selected_theme = 'dark'

        # Probe the biometric hardware once so every navigation path agrees on
        # whether the Touch ID / Face ID / presence pages must be shown at all.
        self.has_fingerprint = has_fingerprint_hardware()
        self.has_face_id = has_face_id_hardware()
        self.has_camera = has_camera_hardware()

        # Build pages
        self.is_customizing = not self.detection_successful
        self.build_quick_setup_page()
        self.build_country_page()
        self.build_lang_page()
        self.build_wifi_page()
        self.build_keymap_page()
        self.build_timezone_page()
        self.build_account_page()
        self.build_touch_id_page()
        self.build_face_id_page()
        self.build_presence_page()
        self.build_theme_page()
        self.build_progress_page()
        self.build_finished_page()

        # States
        self.selected_presence_enabled = False
        self.selected_presence_timeout = 30
        self.touch_id_enrolled = False
        self.face_id_enrolled = False

        # Show first page
        if self.detection_successful:
            self.update_quick_setup_summary()
            self.stack.set_visible_child_name("quick_setup")
            if self.defaults.get('fallback'):
                self._start_express_refinement()
        else:
            self.stack.set_visible_child_name("country_select")
            # Retry GeoIP detection briefly in background in case Wi-Fi/DHCP finished after launch
            def _retry_geoip():
                for delay in (2, 4):
                    time.sleep(delay)
                    if self.stack.get_visible_child_name() != "country_select" or getattr(self, "is_customizing", False) and self.detection_successful:
                        return
                    if not get_active_network():
                        continue
                    d = detect_system_defaults()
                    if d.get("success"):
                        def _apply_detected():
                            if self.stack.get_visible_child_name() == "country_select":
                                self.defaults = d
                                self.detection_successful = True
                                self.selected_country = d.get("country")
                                self.selected_language = d.get("locale")
                                self.selected_keymap = d.get("layout")
                                self.selected_timezone = d.get("timezone")
                                self.is_customizing = False
                                self.preselect_defaults()
                                self.update_quick_setup_summary()
                                self.stack.set_visible_child_name("quick_setup")
                                self.update_nav_buttons()
                            return False
                        GLib.idle_add(_apply_detected)
                        return
            threading.Thread(target=_retry_geoip, daemon=True).start()

        self.btn_header_back.set_visible(False)
        self.preselect_defaults()

        # Connect stack changes to dynamically update button sensitivity & states
        self.stack.connect("notify::visible-child-name", lambda *args: self.update_nav_buttons())
        self.update_nav_buttons()

    def _start_express_refinement(self):
        """Offline fallback was used: keep retrying GeoIP and refresh the Express card
        until the user touches it or detection succeeds (up to ~2 minutes)."""
        def _worker():
            for _ in range(24):
                time.sleep(5)
                if getattr(self, "is_customizing", False) or getattr(self, "_express_touched", False):
                    return
                if self.stack.get_visible_child_name() != "quick_setup":
                    return
                if not get_active_network():
                    continue
                d = detect_system_defaults()
                if d.get("success") and not d.get("fallback"):
                    def _apply():
                        if getattr(self, "is_customizing", False) or getattr(self, "_express_touched", False):
                            return False
                        self.defaults = d
                        self.selected_country = d.get("country")
                        self.selected_language = d.get("locale")
                        self.selected_keymap = d.get("layout")
                        self.selected_timezone = d.get("timezone")
                        self.preselect_defaults()
                        self.update_quick_setup_summary()
                        return False
                    GLib.idle_add(_apply)
                    return
        threading.Thread(target=_worker, daemon=True).start()

    def set_next_button_arrow(self):
        if not hasattr(self, "btn_next") or self.btn_next is None:
            return
        next_svg = "/usr/share/pulsaros/icons/arrow-right.svg"
        if os.path.exists(next_svg):
            self.btn_next.set_child(Gtk.Image.new_from_file(next_svg))
        else:
            self.btn_next.set_child(Gtk.Image.new_from_icon_name("go-next-symbolic"))

    def update_nav_buttons(self):
        self.set_next_button_arrow()
        current_page = self.stack.get_visible_child_name()

        # Manage Back button visibility
        if current_page == "quick_setup":
            self.btn_back.set_visible(not getattr(self, "detection_successful", False))
        elif current_page == "country_select":
            self.btn_back.set_visible(getattr(self, "detection_successful", False))
        elif current_page in ("progress", "finished"):
            self.btn_back.set_visible(False)
            self.btn_next.set_visible(False)
        else:
            self.btn_back.set_visible(True)
            self.btn_next.set_visible(True)

        # Manage Next button sensitivity according to page requirements
        if current_page == "quick_setup":
            self.btn_next.set_sensitive(True)
        elif current_page == "country_select":
            has_country = bool(getattr(self, "selected_country", None))
            if not has_country and hasattr(self, "country_listbox"):
                sel_row = self.country_listbox.get_selected_row()
                if sel_row is not None:
                    self.selected_country = sel_row.country_name
                    has_country = True
            self.btn_next.set_sensitive(has_country)
        elif current_page == "lang_select":
            self.btn_next.set_sensitive(bool(getattr(self, "selected_language", None)))
        elif current_page == "keymap_select":
            self.btn_next.set_sensitive(bool(getattr(self, "selected_keymap", None)))
        elif current_page == "wifi_select":
            self.btn_next.set_sensitive(True)
        elif current_page == "timezone":
            self.btn_next.set_sensitive(bool(getattr(self, "selected_timezone", None)))
        elif current_page == "account":
            self.validate_passwords(None)
        elif current_page in ("touch_id", "face_id", "presence_select", "theme_select"):
            self.btn_next.set_sensitive(True)

    def apply_css(self):
        # Apply dark theme by default matching self.selected_theme
        if getattr(self, "selected_theme", "dark") in ["dark", "liquid_glass"]:
            self.add_css_class("dark-theme")
            Adw.StyleManager.get_default().set_color_scheme(Adw.ColorScheme.FORCE_DARK)
        else:
            self.remove_css_class("dark-theme")
            Adw.StyleManager.get_default().set_color_scheme(Adw.ColorScheme.FORCE_LIGHT)
        display = Gdk.Display.get_default()
        if not display:
            return

        # 1. Load the system theme (MacTahoe-Dark) stylesheet directly to ensure consistency in chroots
        theme_paths = [
            "/usr/share/themes/MacTahoe-Dark/gtk-4.0/gtk.css",
            "/etc/skel/.config/gtk-4.0/gtk.css"
        ]
        for path in theme_paths:
            if os.path.exists(path):
                try:
                    theme_provider = Gtk.CssProvider()
                    theme_provider.load_from_path(path)
                    Gtk.StyleContext.add_provider_for_display(
                        display,
                        theme_provider,
                        Gtk.STYLE_PROVIDER_PRIORITY_THEME
                    )
                    break
                except Exception as ex:
                    print(f"Failed to load theme from {path}: {ex}")

        # 2. Load our custom app overrides
        provider = Gtk.CssProvider()
        provider.load_from_data(CSS_DATA.encode('utf-8'))
        Gtk.StyleContext.add_provider_for_display(
            display,
            provider,
            Gtk.STYLE_PROVIDER_PRIORITY_USER
        )

    def create_input_field(self, label_text, entry_widget, subtext=None):
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=2)
        box.set_margin_bottom(8)

        row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=16)
        lbl = Gtk.Label(label=label_text)
        lbl.set_size_request(130, -1)
        lbl.set_halign(Gtk.Align.END)
        lbl.add_css_class("input-label")
        row.append(lbl)

        entry_widget.set_hexpand(True)
        row.append(entry_widget)
        box.append(row)

        if subtext:
            sub_row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=16)
            spacer = Gtk.Box()
            spacer.set_size_request(130, -1)
            sub_row.append(spacer)

            sub_lbl = Gtk.Label(label=subtext)
            sub_lbl.add_css_class("input-subtext")
            sub_lbl.set_halign(Gtk.Align.START)
            sub_row.append(sub_lbl)
            box.append(sub_row)

        return box


    def build_quick_setup_page(self):
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        box.set_valign(Gtk.Align.CENTER)
        box.set_halign(Gtk.Align.CENTER)

        icon = create_hero_icon("sparkles", "preferences-system-symbolic")
        box.append(icon)

        self.quick_setup_title = Gtk.Label()
        self.quick_setup_title.set_markup("<span font_weight='bold' size='17000'>Express Setup</span>")
        self.quick_setup_title.add_css_class("welcome-title")
        box.append(self.quick_setup_title)

        self.quick_setup_subtitle = Gtk.Label(label="Pulsar OS has configured these settings based on your location:")
        self.quick_setup_subtitle.add_css_class("welcome-subtitle")
        self.quick_setup_subtitle.set_max_width_chars(42)
        self.quick_setup_subtitle.set_wrap(True)
        self.quick_setup_subtitle.set_justify(Gtk.Justification.CENTER)
        box.append(self.quick_setup_subtitle)

        # Preset Summary Card (Clean text without emojis)
        card = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        card.add_css_class("summary-card")
        card.set_halign(Gtk.Align.CENTER)

        def make_preset_row(label_text, value_widget, target_page):
            row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=12)
            row.set_size_request(340, 28)
            lbl_name = Gtk.Label(label=label_text)
            lbl_name.add_css_class("summary-row-label")
            lbl_name.set_halign(Gtk.Align.START)
            lbl_name.set_hexpand(True)
            value_widget.add_css_class("summary-row-value")
            value_widget.set_halign(Gtk.Align.END)
            edit_btn = Gtk.Button(label="Edit")
            edit_btn.add_css_class("flat")
            edit_btn.connect("clicked", lambda *_, p=target_page: self.on_edit_express_param(p))
            row.append(lbl_name)
            row.append(value_widget)
            row.append(edit_btn)
            return row, lbl_name, edit_btn

        self.val_country = Gtk.Label(label=self.selected_country or "Spain")
        self.val_language = Gtk.Label(label=get_readable_locale_name(self.selected_language or "es_ES.UTF-8"))
        self.val_keymap = Gtk.Label(label=(self.selected_keymap or "es").upper())
        self.val_timezone = Gtk.Label(label=self.selected_timezone or "Europe/Madrid")

        r1, self.lbl_card_country, _ = make_preset_row("Country / Region:", self.val_country, "country_select")
        r2, self.lbl_card_lang, _ = make_preset_row("Language:", self.val_language, "lang_select")
        r3, self.lbl_card_keymap, _ = make_preset_row("Keyboard:", self.val_keymap, "keymap_select")
        r4, self.lbl_card_tz, _ = make_preset_row("Time Zone:", self.val_timezone, "timezone")

        card.append(r1)
        card.append(r2)
        card.append(r3)
        card.append(r4)
        box.append(card)

        # Secondary Button: Customize Settings
        self.btn_customize = Gtk.Button(label="Customize Settings")
        self.btn_customize.add_css_class("customize-settings-btn")
        self.btn_customize.set_halign(Gtk.Align.CENTER)
        self.btn_customize.set_margin_top(8)
        self.btn_customize.connect("clicked", self.on_customize_settings_clicked)
        box.append(self.btn_customize)

        self.stack.add_named(box, "quick_setup")

    def update_quick_setup_summary(self):
        if hasattr(self, 'quick_setup_title'):
            self.quick_setup_title.set_markup("<span font_weight='bold' size='17000'>Express Setup</span>")
        if hasattr(self, 'quick_setup_subtitle'):
            self.quick_setup_subtitle.set_text("Pulsar OS has configured these settings based on your location:")
        if hasattr(self, 'btn_customize'):
            self.btn_customize.set_label("Customize Settings")
        if hasattr(self, 'lbl_card_country'):
            self.lbl_card_country.set_text("Country / Region:")
        if hasattr(self, 'lbl_card_lang'):
            self.lbl_card_lang.set_text("Language:")
        if hasattr(self, 'lbl_card_keymap'):
            self.lbl_card_keymap.set_text("Keyboard:")
        if hasattr(self, 'lbl_card_tz'):
            self.lbl_card_tz.set_text("Time Zone:")
        if hasattr(self, 'val_country'):
            self.val_country.set_text(self.selected_country or "")
        if hasattr(self, 'val_language'):
            self.val_language.set_text(get_readable_locale_name(self.selected_language or "en_US.UTF-8"))
        if hasattr(self, 'val_keymap'):
            self.val_keymap.set_text((self.selected_keymap or "es").upper())
        if hasattr(self, 'val_timezone'):
            self.val_timezone.set_text(self.selected_timezone or "")

    def on_customize_settings_clicked(self, btn):
        self.is_customizing = True
        self.stack.set_visible_child_name("country_select")
        self.btn_back.set_visible(getattr(self, "detection_successful", False))
        self.update_nav_buttons()

    def on_edit_express_param(self, target_page):
        self._express_touched = True
        self.is_customizing = True
        self.stack.set_visible_child_name(target_page)
        self.btn_back.set_visible(True)
        self.update_nav_buttons()

    def build_country_page(self):
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        box.set_valign(Gtk.Align.CENTER)
        box.set_halign(Gtk.Align.CENTER)

        icon = create_hero_icon("globe", "preferences-desktop-locale-symbolic")
        box.append(icon)

        title = Gtk.Label()
        title.set_markup("<span font_weight='bold' size='17000'>Select Your Country or Region</span>")
        title.add_css_class("welcome-title")
        box.append(title)

        self.country_search = Gtk.SearchEntry()
        self.country_search.set_placeholder_text("Search...")
        self.country_search.set_size_request(280, -1)
        self.country_search.set_halign(Gtk.Align.CENTER)
        self.country_search.connect("search-changed", self.on_country_search_changed)
        box.append(self.country_search)

        scrolled = Gtk.ScrolledWindow()
        scrolled.set_size_request(280, 160)
        scrolled.add_css_class("apple-thin-list-box")
        scrolled.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)
        scrolled.set_halign(Gtk.Align.CENTER)

        self.country_listbox = Gtk.ListBox()
        self.country_listbox.connect("row-selected", self.on_country_row_selected)
        self.country_listbox.set_filter_func(self.filter_country_row)
        scrolled.set_child(self.country_listbox)
        box.append(scrolled)

        self.country_listbox.set_selection_mode(Gtk.SelectionMode.SINGLE)
        self.country_listbox.set_activate_on_single_click(True)
        self.country_listbox.connect("row-activated", lambda lb, r: lb.select_row(r))

        for c in self.country_list:
            row = Gtk.ListBoxRow()
            row.country_name = c
            row.set_selectable(True)
            row.set_activatable(True)
            lbl = Gtk.Label(label=c)
            lbl.set_halign(Gtk.Align.CENTER)
            row.set_child(lbl)
            self.country_listbox.append(row)

        self.stack.add_named(box, "country_select")

    def build_lang_page(self):
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        box.set_valign(Gtk.Align.CENTER)
        box.set_halign(Gtk.Align.CENTER)

        icon = create_hero_icon("globe", "preferences-desktop-locale-symbolic")
        box.append(icon)

        title = Gtk.Label()
        title.set_markup("<span font_weight='bold' size='17000'>Select System Language</span>")
        title.add_css_class("welcome-title")
        box.append(title)

        self.lang_search = Gtk.SearchEntry()
        self.lang_search.set_placeholder_text("Search language...")
        self.lang_search.set_size_request(280, -1)
        self.lang_search.set_halign(Gtk.Align.CENTER)
        self.lang_search.connect("search-changed", self.on_lang_search_changed)
        box.append(self.lang_search)

        scrolled = Gtk.ScrolledWindow()
        scrolled.set_size_request(280, 160)
        scrolled.add_css_class("apple-thin-list-box")
        scrolled.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)
        scrolled.set_halign(Gtk.Align.CENTER)

        self.lang_listbox = Gtk.ListBox()
        self.lang_listbox.connect("row-selected", self.on_lang_row_selected)
        self.lang_listbox.set_filter_func(self.filter_lang_row)
        scrolled.set_child(self.lang_listbox)
        box.append(scrolled)

        self.lang_listbox.set_selection_mode(Gtk.SelectionMode.SINGLE)
        self.lang_listbox.set_activate_on_single_click(True)
        self.lang_listbox.connect("row-activated", lambda lb, r: lb.select_row(r))

        for loc in self.locale_list:
            row = Gtk.ListBoxRow()
            row.lang_val = loc
            row.lang_label = f"{get_readable_locale_name(loc)} ({loc})"
            row.set_selectable(True)
            row.set_activatable(True)
            lbl = Gtk.Label(label=row.lang_label)
            lbl.set_halign(Gtk.Align.CENTER)
            row.set_child(lbl)
            gesture = Gtk.GestureClick.new()
            gesture.connect("pressed", lambda g, n, x, y, r=row: (self.lang_listbox.select_row(r), self.on_lang_row_selected(self.lang_listbox, r)))
            row.add_controller(gesture)
            self.lang_listbox.append(row)

        self.stack.add_named(box, "lang_select")

    def filter_lang_row(self, row):
        query = self.lang_search.get_text().lower().strip()
        if not query:
            return True
        return query in row.lang_label.lower()

    def on_lang_search_changed(self, entry):
        self.lang_listbox.invalidate_filter()
        if self.selected_language:
            self.btn_next.set_sensitive(True)

    def on_lang_row_selected(self, listbox, row):
        if row is not None:
            self.selected_language = row.lang_val
            self.btn_next.set_sensitive(True)
        else:
            self.selected_language = None
            self.btn_next.set_sensitive(False)

    def filter_country_row(self, row):
        query = self.country_search.get_text().lower().strip()
        if not query:
            return True
        return query in row.country_name.lower()

    def on_theme_toggled(self, button, is_dark):
        if button.get_active():
            self.set_theme_dark(is_dark)

    def on_country_search_changed(self, entry):
        self.country_listbox.invalidate_filter()

    def on_country_row_selected(self, listbox, row):
        if row is not None:
            self.selected_country = row.country_name
            self.btn_next.set_sensitive(True)
            c_def = get_country_defaults(self.selected_country)
            if c_def:
                if c_def.get('locale'):
                    self.selected_language = c_def['locale']
                    if hasattr(self, 'lang_listbox'):
                        self.select_listbox_row_by_value(self.lang_listbox, "lang_val", self.selected_language)
                if c_def.get('layout'):
                    self.selected_keymap = c_def['layout']
                    if hasattr(self, 'keymap_listbox'):
                        self.select_listbox_row_by_value(self.keymap_listbox, "key_val", self.selected_keymap)
                if c_def.get('timezone') and c_def['timezone'] != 'UTC':
                    self.selected_timezone = c_def['timezone']
                    if hasattr(self, 'tz_listbox'):
                        self.select_listbox_row_by_value(self.tz_listbox, "tz_val", self.selected_timezone)
        else:
            self.selected_country = None
            self.btn_next.set_sensitive(False)

    def build_wifi_page(self):
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=14)
        box.set_valign(Gtk.Align.CENTER)
        box.set_halign(Gtk.Align.CENTER)

        icon = Gtk.Image.new_from_icon_name("network-wireless-symbolic")
        icon.set_pixel_size(72)
        icon.add_css_class("symbolic-blue")
        box.append(icon)

        title = Gtk.Label()
        title.set_markup("<span font_weight='bold' size='16000'>Wi-Fi Connection</span>")
        title.add_css_class("welcome-title")
        box.append(title)

        desc = Gtk.Label(label="Connect to the internet to download language packages and system components.")
        desc.add_css_class("welcome-subtitle")
        desc.set_max_width_chars(45)
        desc.set_wrap(True)
        desc.set_justify(Gtk.Justification.CENTER)
        box.append(desc)

        # Status Badge
        self.wifi_status_badge = Gtk.Label(label="Checking network status...")
        self.wifi_status_badge.add_css_class("wifi-badge")
        self.wifi_status_badge.set_halign(Gtk.Align.CENTER)
        box.append(self.wifi_status_badge)

        # Open GNOME Settings Button
        settings_btn_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=10)
        settings_btn_box.set_halign(Gtk.Align.CENTER)
        settings_btn_box.set_margin_top(8)

        self.open_wifi_btn = Gtk.Button()
        btn_content = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)
        btn_icon = Gtk.Image.new_from_icon_name("network-wireless-symbolic")
        btn_lbl = Gtk.Label(label="Open Wi-Fi Settings")
        btn_content.append(btn_icon)
        btn_content.append(btn_lbl)
        self.open_wifi_btn.set_child(btn_content)
        self.open_wifi_btn.add_css_class("pulsar-continue-btn")
        self.open_wifi_btn.connect("clicked", self.on_open_wifi_settings_clicked)
        settings_btn_box.append(self.open_wifi_btn)

        # Refresh / Check button
        self.wifi_refresh_btn = Gtk.Button()
        self.wifi_refresh_btn.set_icon_name("view-refresh-symbolic")
        self.wifi_refresh_btn.set_tooltip_text("Check connection status")
        self.wifi_refresh_btn.add_css_class("back-arrow-btn")
        self.wifi_refresh_btn.connect("clicked", lambda b: self.refresh_wifi_status())
        settings_btn_box.append(self.wifi_refresh_btn)

        box.append(settings_btn_box)

        hint = Gtk.Label(label="Configure your network in GNOME Settings and click Continue.")
        hint.add_css_class("input-subtext")
        hint.set_halign(Gtk.Align.CENTER)
        hint.set_margin_top(4)
        box.append(hint)

        self.stack.add_named(box, "wifi_select")

    def on_open_wifi_settings_clicked(self, btn):
        try:
            subprocess.Popen(["gnome-control-center", "wifi"])
        except Exception:
            try:
                subprocess.Popen(["gnome-control-center", "network"])
            except Exception:
                pass
        # Periodically check status after opening settings
        GLib.timeout_add(1500, self.refresh_wifi_status)

    def refresh_wifi_status(self):
        def _check():
            active = get_active_network()
            GLib.idle_add(self._update_wifi_status_ui, active)

        threading.Thread(target=_check, daemon=True).start()
        return False

    def _update_wifi_status_ui(self, active):
        if active:
            conn_type = "Wi-Fi" if active["type"] == "wifi" else "Ethernet"
            name = active["name"]
            self.wifi_status_badge.set_label(f"✓ Connected to {name} ({conn_type})")
            self.wifi_status_badge.remove_css_class("error")
            self.wifi_status_badge.add_css_class("connected")
        else:
            self.wifi_status_badge.set_label("Not connected — You can connect via Settings or skip")
            self.wifi_status_badge.remove_css_class("connected")
            self.wifi_status_badge.remove_css_class("error")
        self.btn_next.set_sensitive(True)



    def build_keymap_page(self):
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        box.set_valign(Gtk.Align.CENTER)
        box.set_halign(Gtk.Align.CENTER)

        icon = create_hero_icon("keyboard", "input-keyboard-symbolic")
        box.append(icon)

        title = Gtk.Label()
        title.set_markup("<span font_weight='bold' size='17000'>Keyboard Layout</span>")
        title.add_css_class("welcome-title")
        box.append(title)

        self.keymap_search = Gtk.SearchEntry()
        self.keymap_search.set_placeholder_text("Search keyboard...")
        self.keymap_search.set_size_request(280, -1)
        self.keymap_search.set_halign(Gtk.Align.CENTER)
        self.keymap_search.connect("search-changed", self.on_keymap_search_changed)
        box.append(self.keymap_search)

        scrolled = Gtk.ScrolledWindow()
        scrolled.set_size_request(280, 160)
        scrolled.add_css_class("apple-thin-list-box")
        scrolled.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)
        scrolled.set_halign(Gtk.Align.CENTER)

        self.keymap_listbox = Gtk.ListBox()
        self.keymap_listbox.connect("row-selected", self.on_keymap_row_selected)
        self.keymap_listbox.set_filter_func(self.filter_keymap_row)
        scrolled.set_child(self.keymap_listbox)
        box.append(scrolled)

        self.keymap_listbox.set_selection_mode(Gtk.SelectionMode.SINGLE)
        self.keymap_listbox.set_activate_on_single_click(True)
        self.keymap_listbox.connect("row-activated", lambda lb, r: lb.select_row(r))

        for k in self.keymap_list:
            row = Gtk.ListBoxRow()
            row.key_val = k
            row.set_selectable(True)
            row.set_activatable(True)
            lbl = Gtk.Label(label=k)
            lbl.set_halign(Gtk.Align.CENTER)
            row.set_child(lbl)
            gesture = Gtk.GestureClick.new()
            gesture.connect("pressed", lambda g, n, x, y, r=row: (self.keymap_listbox.select_row(r), self.on_keymap_row_selected(self.keymap_listbox, r)))
            row.add_controller(gesture)
            self.keymap_listbox.append(row)

        self.stack.add_named(box, "keymap_select")

    def filter_keymap_row(self, row):
        query = self.keymap_search.get_text().lower().strip()
        if not query:
            return True
        return query in row.key_val.lower()

    def on_keymap_search_changed(self, entry):
        self.keymap_listbox.invalidate_filter()
        if self.selected_keymap:
            self.btn_next.set_sensitive(True)

    def on_keymap_row_selected(self, listbox, row):
        if row is not None:
            self.selected_keymap = row.key_val
            self.btn_next.set_sensitive(True)
        else:
            self.selected_keymap = None
            self.btn_next.set_sensitive(False)

    def build_timezone_page(self):
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        box.set_valign(Gtk.Align.CENTER)
        box.set_halign(Gtk.Align.CENTER)

        icon = create_hero_icon("clock", "preferences-system-time-symbolic")
        box.append(icon)

        title = Gtk.Label()
        title.set_markup("<span font_weight='bold' size='17000'>Time Zone</span>")
        title.add_css_class("welcome-title")
        box.append(title)

        self.tz_search = Gtk.SearchEntry()
        self.tz_search.set_placeholder_text("Search timezone...")
        self.tz_search.set_size_request(280, -1)
        self.tz_search.set_halign(Gtk.Align.CENTER)
        self.tz_search.connect("search-changed", self.on_tz_search_changed)
        box.append(self.tz_search)

        scrolled = Gtk.ScrolledWindow()
        scrolled.set_size_request(280, 160)
        scrolled.add_css_class("apple-thin-list-box")
        scrolled.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)
        scrolled.set_halign(Gtk.Align.CENTER)

        self.tz_listbox = Gtk.ListBox()
        self.tz_listbox.connect("row-selected", self.on_tz_row_selected)
        self.tz_listbox.set_filter_func(self.filter_tz_row)
        scrolled.set_child(self.tz_listbox)
        box.append(scrolled)

        self.tz_listbox.set_selection_mode(Gtk.SelectionMode.SINGLE)
        self.tz_listbox.set_activate_on_single_click(True)
        self.tz_listbox.connect("row-activated", lambda lb, r: lb.select_row(r))

        for tz in self.timezone_list:
            row = Gtk.ListBoxRow()
            row.tz_val = tz
            row.set_selectable(True)
            row.set_activatable(True)
            lbl = Gtk.Label(label=tz)
            lbl.set_halign(Gtk.Align.CENTER)
            row.set_child(lbl)
            gesture = Gtk.GestureClick.new()
            gesture.connect("pressed", lambda g, n, x, y, r=row: (self.tz_listbox.select_row(r), self.on_tz_row_selected(self.tz_listbox, r)))
            row.add_controller(gesture)
            self.tz_listbox.append(row)

        self.stack.add_named(box, "timezone")

    def filter_tz_row(self, row):
        query = self.tz_search.get_text().lower().strip()
        if not query:
            return True
        return query in row.tz_val.lower()

    def on_tz_search_changed(self, entry):
        self.tz_listbox.invalidate_filter()
        if self.selected_timezone:
            self.btn_next.set_sensitive(True)

    def on_tz_row_selected(self, listbox, row):
        if row is not None:
            self.selected_timezone = row.tz_val
            self.btn_next.set_sensitive(True)
        else:
            self.selected_timezone = None
            self.btn_next.set_sensitive(False)

    def build_account_page(self):
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        box.set_valign(Gtk.Align.CENTER)
        box.set_halign(Gtk.Align.CENTER)
        box.set_margin_start(20)
        box.set_margin_end(20)

        icon = create_hero_icon("person", "avatar-default-symbolic")
        box.append(icon)

        title = Gtk.Label()
        title.set_markup("<span font_weight='bold' size='16000'>Create a Pulsar Account</span>")
        title.add_css_class("welcome-title")
        box.append(title)

        desc = Gtk.Label(label="The password you create here will be used to log in to this computer.")
        desc.add_css_class("welcome-subtitle")
        box.append(desc)

        # Horizontal User Avatars (real JPG system faces styled inside circular Adw.Avatar)
        avatar_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=12)
        avatar_box.set_halign(Gtk.Align.CENTER)
        avatar_box.set_margin_bottom(16)
        box.append(avatar_box)

        self.avatar_buttons = []
        if self.face_images:
            for idx, av_path in enumerate(self.face_images):
                btn = Gtk.Button()
                btn.set_has_frame(False)
                btn.avatar_path = av_path
                btn.add_css_class("avatar-btn")

                # Use Adw.Avatar for circular cropping
                avatar = Adw.Avatar()
                avatar.set_size(60)
                avatar.set_can_target(False)
                try:
                    file = Gio.File.new_for_path(av_path)
                    texture = Gdk.Texture.new_from_file(file)
                    avatar.set_custom_image(texture)
                except Exception as e:
                    print(f"Error loading avatar image: {e}")
                    avatar.set_text("👤")

                btn.set_child(avatar)
                btn.connect("clicked", self.on_avatar_clicked)
                avatar_box.append(btn)
                self.avatar_buttons.append(btn)
        else:
            fallback_faces = ["🐼", "🦊", "🦉", "👤"]
            for av in fallback_faces:
                btn = Gtk.Button()
                btn.set_has_frame(False)
                btn.avatar_path = av
                btn.add_css_class("avatar-btn")
                lbl = Gtk.Label(label=av)
                lbl.add_css_class("avatar-label")
                lbl.set_can_target(False)
                btn.set_child(lbl)
                btn.connect("clicked", self.on_avatar_clicked)
                avatar_box.append(btn)
                self.avatar_buttons.append(btn)

        if self.avatar_buttons:
            self.avatar_buttons[0].add_css_class("selected")
            # Pre-set avatar so Continue works even if user doesn't click
            self.selected_avatar_path = self.avatar_buttons[0].avatar_path

        # Aligned form inputs
        form_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=4)
        form_box.set_size_request(420, -1)
        box.append(form_box)

        self.fullname_entry = Gtk.Entry()
        self.fullname_entry.connect("changed", self.on_fullname_changed)
        form_box.append(self.create_input_field("Full name", self.fullname_entry))

        self.username_entry = Gtk.Entry()
        self.username_entry.connect("changed", lambda e: self.validate_passwords(None))
        form_box.append(self.create_input_field("Account name", self.username_entry, "This will be the name of your home folder."))

        self.password_entry = Gtk.PasswordEntry()
        self.password_entry.connect("changed", self.validate_passwords)
        form_box.append(self.create_input_field("Password", self.password_entry))

        self.confirm_entry = Gtk.PasswordEntry()
        self.confirm_entry.connect("changed", self.validate_passwords)
        form_box.append(self.create_input_field("Verify", self.confirm_entry))

        # Real-time password validation warning label
        self.error_label = Gtk.Label(label="")
        self.error_label.add_css_class("error-text")
        self.error_label.set_halign(Gtk.Align.START)
        self.error_label.set_margin_start(146)
        form_box.append(self.error_label)

        self.hint_entry = Gtk.Entry()
        form_box.append(self.create_input_field("Hint", self.hint_entry))

        self.stack.add_named(box, "account")

    def validate_passwords(self, entry=None):
        if not hasattr(self, 'fullname_entry') or not hasattr(self, 'password_entry'):
            return

        p1 = self.password_entry.get_text()
        p2 = self.confirm_entry.get_text()
        fullname = self.fullname_entry.get_text().strip()
        username = self.username_entry.get_text().strip()

        has_all_fields = bool(fullname and username and p1 and p2)
        passwords_match = (p1 == p2)
        password_valid_len = (len(p1) >= 4)

        if not p1 or not p2:
            self.error_label.set_label("")
        elif not passwords_match:
            self.error_label.set_markup("<span color='#ff3b30'>Passwords do not match</span>")
        elif not password_valid_len:
            self.error_label.set_markup("<span color='#ff3b30'>Password must be at least 4 characters</span>")
        else:
            self.error_label.set_markup("<span color='#34c759'>Passwords match</span>")

        is_valid = bool(has_all_fields and passwords_match and password_valid_len)
        self.btn_next.set_sensitive(is_valid)

    def on_fullname_changed(self, entry):
        fullname = entry.get_text()
        sanitized = re.sub(r'[^a-z0-9_-]', '', fullname.lower().replace(' ', ''))
        self.username_entry.set_text(sanitized[:16])
        self.validate_passwords(None)

    def on_avatar_clicked(self, btn):
        for b in self.avatar_buttons:
            b.remove_css_class("selected")
        btn.add_css_class("selected")
        self.selected_avatar_path = btn.avatar_path
        self.validate_passwords(None)

    def is_spanish(self):
        return False

    def tr(self, en_text, es_text):
        return en_text

    # ==========================================================================
    # Touch ID / Fingerprint Page
    # ==========================================================================
    def build_touch_id_page(self):
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=14)
        box.set_valign(Gtk.Align.CENTER)
        box.set_halign(Gtk.Align.CENTER)
        box.set_size_request(520, -1)

        # Animated Fingerprint Graphic
        self.ootb_fp_widget = create_animated_fingerprint_widget(130)
        self.ootb_fp_widget.set_halign(Gtk.Align.CENTER)
        self.ootb_fp_widget.set_valign(Gtk.Align.CENTER)
        self.ootb_fp_widget.set_hexpand(False)
        self.ootb_fp_widget.set_vexpand(False)
        box.append(self.ootb_fp_widget)

        title = Gtk.Label()
        title.set_markup(f"<span font_weight='bold' size='16000'>{self.tr('Touch ID', 'Huella dactilar')}</span>")
        title.add_css_class("welcome-title")
        box.append(title)

        subtitle = Gtk.Label(label=self.tr(
            "Use your fingerprint to unlock your device and authorize system tasks quickly and securely.",
            "Usa tu huella dactilar para desbloquear tu equipo y autorizar tareas del sistema de forma rápida y segura."
        ))
        subtitle.set_wrap(True)
        subtitle.set_justify(Gtk.Justification.CENTER)
        subtitle.add_css_class("welcome-subtitle")
        subtitle.set_max_width_chars(52)
        box.append(subtitle)

        # Interactive enrollment status card (hidden initially)
        self.touch_status_card = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=10)
        self.touch_status_card.add_css_class("apple-box")
        self.touch_status_card.set_margin_top(6)
        self.touch_status_card.set_margin_bottom(10)
        self.touch_status_card.set_size_request(380, -1)
        self.touch_status_card.set_visible(False)

        self.touch_progress_bar = Gtk.ProgressBar()
        self.touch_progress_bar.set_fraction(0.0)
        self.touch_progress_bar.set_visible(False)
        self.touch_status_card.append(self.touch_progress_bar)

        self.touch_instruction_label = Gtk.Label(label=self.tr(
            "Place your finger on the sensor when you start setup.",
            "Coloca tu dedo en el sensor cuando inicies la configuración."
        ))
        self.touch_instruction_label.set_wrap(True)
        self.touch_instruction_label.set_justify(Gtk.Justification.CENTER)
        self.touch_instruction_label.add_css_class("welcome-subtitle")
        self.touch_status_card.append(self.touch_instruction_label)

        box.append(self.touch_status_card)

        # Buttons
        btn_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=10)
        btn_box.set_halign(Gtk.Align.CENTER)
        btn_box.set_margin_top(14)

        btn_start_row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=14)
        btn_start_row.set_halign(Gtk.Align.CENTER)

        self.btn_start_touch_id = Gtk.Button(label=self.tr("Set Up Touch ID", "Configurar huella dactilar"))
        self.btn_start_touch_id.add_css_class("pulsar-continue-btn")
        self.btn_start_touch_id.connect("clicked", self.on_start_touch_id_clicked)
        btn_start_row.append(self.btn_start_touch_id)

        self.btn_skip_touch_id = Gtk.Button(label=self.tr("Set Up Later", "Configurar más tarde"))
        self.btn_skip_touch_id.add_css_class("secondary-action")
        self.btn_skip_touch_id.connect("clicked", self.on_skip_touch_id_clicked)
        btn_start_row.append(self.btn_skip_touch_id)

        btn_box.append(btn_start_row)
        box.append(btn_box)

        self.stack.add_named(box, "touch_id")

    def on_start_touch_id_clicked(self, btn):
        self.btn_start_touch_id.set_sensitive(False)
        self.touch_status_card.set_visible(True)
        self.touch_progress_bar.set_visible(True)
        self.touch_progress_bar.set_fraction(0.08)
        self.touch_instruction_label.set_markup(f"<b>{self.tr('Place your finger on the sensor...', 'Coloca tu dedo en el sensor...')}</b>")

        username = getattr(self, "saved_username", None) or self.username_entry.get_text().strip() or GLib.get_user_name()
        # Asegurar que el usuario existe
        try:
            import subprocess
            if subprocess.run(["id", username], capture_output=True, timeout=2).returncode != 0:
                try:
                    subprocess.run(["sudo", "useradd", "-m", "-s", "/bin/bash", username], timeout=3)
                except Exception:
                    pass
        except Exception:
            pass
        self.touch_enroll_proc = None

        def enroll_thread():
            if "TEST_MODE" in os.environ:
                for step in range(1, 6):
                    time.sleep(0.4)
                    frac = step / 5.0
                    GLib.idle_add(self.update_touch_id_progress, frac, self.tr("Lift your finger and place it again...", "Levanta el dedo y vuelve a colocarlo..."))
                GLib.idle_add(self.on_touch_id_success)
                return

            try:
                self.touch_enroll_proc = subprocess.Popen(
                    ["fprintd-enroll", username],
                    stdout=subprocess.PIPE,
                    stderr=subprocess.STDOUT,
                    text=True,
                    bufsize=1
                )
                stages = 0
                max_stages = get_num_enroll_stages()
                completed = False
                for line in self.touch_enroll_proc.stdout:
                    line_s = line.strip()
                    if not line_s:
                        continue
                    if "Enrolling" in line_s:
                        GLib.idle_add(self.update_touch_id_progress, 0.1, self.tr("Place your finger on the sensor...", "Coloca tu dedo en el sensor..."))
                    elif "enroll-stage-passed" in line_s:
                        stages += 1
                        frac = min(0.95, stages / float(max_stages))
                        msg = f"{self.tr('Lift and place your finger again', 'Levanta el dedo y vuelve a colocarlo')} ({stages}/{max_stages})"
                        GLib.idle_add(self.update_touch_id_progress, frac, msg)
                        ridge_n = min(8, max(1, int(round((stages / float(max_stages)) * 8.0))))
                        if hasattr(self, "ootb_fp_widget"):
                            if hasattr(self.ootb_fp_widget, "set_stage"):
                                GLib.idle_add(self.ootb_fp_widget.set_stage, stages, max_stages)
                            elif hasattr(self.ootb_fp_widget, "evaluate_javascript"):
                                try:
                                    self.ootb_fp_widget.evaluate_javascript(f"setStage({ridge_n});", -1, None, None, None, None, None)
                                except Exception:
                                    pass
                    elif "enroll-retry-scan" in line_s:
                        GLib.idle_add(self.update_touch_id_progress, None, self.tr("Reposition your finger firmly...", "Vuelve a colocar el dedo firmemente..."))
                        if hasattr(self, "ootb_fp_widget"):
                            if hasattr(self.ootb_fp_widget, "set_retry"):
                                GLib.idle_add(self.ootb_fp_widget.set_retry)
                            elif hasattr(self.ootb_fp_widget, "evaluate_javascript"):
                                try:
                                    self.ootb_fp_widget.evaluate_javascript("setRetry();", -1, None, None, None, None, None)
                                except Exception:
                                    pass
                    elif "enroll-swipe-too-short" in line_s:
                        GLib.idle_add(self.update_touch_id_progress, None, self.tr("Keep your finger longer on the sensor...", "Mantén el dedo más tiempo..."))
                        if hasattr(self, "ootb_fp_widget"):
                            if hasattr(self.ootb_fp_widget, "set_retry"):
                                GLib.idle_add(self.ootb_fp_widget.set_retry)
                            elif hasattr(self.ootb_fp_widget, "evaluate_javascript"):
                                try:
                                    self.ootb_fp_widget.evaluate_javascript("setRetry();", -1, None, None, None, None, None)
                                except Exception:
                                    pass
                    elif "enroll-finger-not-centered" in line_s:
                        GLib.idle_add(self.update_touch_id_progress, None, self.tr("Center your finger on the sensor...", "Centra tu dedo en el sensor..."))
                        if hasattr(self, "ootb_fp_widget"):
                            if hasattr(self.ootb_fp_widget, "set_retry"):
                                GLib.idle_add(self.ootb_fp_widget.set_retry)
                            elif hasattr(self.ootb_fp_widget, "evaluate_javascript"):
                                try:
                                    self.ootb_fp_widget.evaluate_javascript("setRetry();", -1, None, None, None, None, None)
                                except Exception:
                                    pass
                    elif "enroll-completed" in line_s:
                        completed = True
                        GLib.idle_add(self.update_touch_id_progress, 1.0, self.tr("Touch ID configured successfully!", "¡Touch ID configurado con éxito!"))
                        if hasattr(self, "ootb_fp_widget"):
                            if hasattr(self.ootb_fp_widget, "set_completed"):
                                GLib.idle_add(self.ootb_fp_widget.set_completed)
                            elif hasattr(self.ootb_fp_widget, "evaluate_javascript"):
                                try:
                                    self.ootb_fp_widget.evaluate_javascript("setCompleted();", -1, None, None, None, None, None)
                                except Exception:
                                    pass
                        break
                self.touch_enroll_proc.wait()
                if self.touch_enroll_proc.returncode == 0 or completed:
                    GLib.idle_add(self.on_touch_id_success)
                else:
                    GLib.idle_add(self.on_touch_id_failed)
            except Exception:
                GLib.idle_add(self.on_touch_id_failed)

        threading.Thread(target=enroll_thread, daemon=True).start()

    def update_touch_id_progress(self, frac, msg):
        if frac is not None:
            self.touch_progress_bar.set_fraction(frac)
        self.touch_instruction_label.set_markup(f"<b>{msg}</b>")

    def on_touch_id_success(self):
        self.touch_id_enrolled = True
        self.touch_progress_bar.set_fraction(1.0)
        self.touch_instruction_label.set_markup(f"<span color='#34c759'><b>✓ {self.tr('Touch ID configured successfully', 'Touch ID configurado con éxito')}</b></span>")
        self.btn_start_touch_id.set_visible(False)
        self.btn_skip_touch_id.set_label(self.tr("Continue", "Continuar"))
        self.btn_skip_touch_id.remove_css_class("secondary-action")
        self.btn_skip_touch_id.add_css_class("pulsar-continue-btn")
        if hasattr(self, "ootb_fp_widget"):
            if hasattr(self.ootb_fp_widget, "set_completed"):
                self.ootb_fp_widget.set_completed()
            elif hasattr(self.ootb_fp_widget, "evaluate_javascript"):
                try:
                    self.ootb_fp_widget.evaluate_javascript("setCompleted();", -1, None, None, None, None, None)
                except Exception:
                    pass

    def on_touch_id_failed(self):
        self.btn_start_touch_id.set_sensitive(True)
        self.touch_progress_bar.set_visible(False)
        self.touch_instruction_label.set_markup(f"<span color='#ff3b30'>{self.tr('Could not complete fingerprint registration. You can retry or set up later.', 'No se pudo completar el registro de huella dactilar. Puedes reintentar o configurar más tarde.')}</span>")

    def on_skip_touch_id_clicked(self, btn):
        if hasattr(self, "touch_enroll_proc") and self.touch_enroll_proc and self.touch_enroll_proc.poll() is None:
            try:
                self.touch_enroll_proc.terminate()
            except Exception:
                pass
        if self.has_face_id:
            self.stack.set_visible_child_name("face_id")
        elif self.has_camera:
            self.stack.set_visible_child_name("presence_select")
        else:
            self.stack.set_visible_child_name("theme_select")

    def _go_to_presence_or_theme(self):
        """Presence auto-lock requires a camera; skip that page otherwise."""
        if self.has_camera:
            self.stack.set_visible_child_name("presence_select")
        else:
            self.stack.set_visible_child_name("theme_select")

    # ==========================================================================
    # Face ID Page
    # ==========================================================================
    def build_face_id_page(self):
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=14)
        box.set_valign(Gtk.Align.CENTER)
        box.set_halign(Gtk.Align.CENTER)
        box.set_size_request(520, -1)

        face_icon = Gtk.Image.new_from_icon_name("camera-web-symbolic")
        face_icon.set_pixel_size(80)
        face_icon.add_css_class("symbolic-blue")
        box.append(face_icon)

        title = Gtk.Label()
        title.set_markup(f"<span font_weight='bold' size='16000'>{self.tr('Face ID', 'Reconocimiento facial')}</span>")
        title.add_css_class("welcome-title")
        box.append(title)

        subtitle = Gtk.Label(label=self.tr(
            "Log in and unlock your Pulsar OS instantly just by looking at the screen.",
            "Inicia sesión y desbloquea tu Pulsar OS al instante con solo mirar a la pantalla."
        ))
        subtitle.set_wrap(True)
        subtitle.set_justify(Gtk.Justification.CENTER)
        subtitle.add_css_class("welcome-subtitle")
        subtitle.set_max_width_chars(52)
        box.append(subtitle)

        # Status Card
        self.face_status_card = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=10)
        self.face_status_card.add_css_class("apple-box")
        self.face_status_card.set_margin_top(6)
        self.face_status_card.set_margin_bottom(10)
        self.face_status_card.set_size_request(380, -1)

        self.face_progress_bar = Gtk.ProgressBar()
        self.face_progress_bar.set_fraction(0.0)
        self.face_progress_bar.set_visible(False)
        self.face_status_card.set_visible(False)
        self.face_status_card.append(self.face_progress_bar)

        self.face_instruction_label = Gtk.Label(label=self.tr(
            "Center your face in front of the screen with good lighting.",
            "Centra tu rostro frente a la pantalla con iluminación adecuada."
        ))
        self.face_instruction_label.set_wrap(True)
        self.face_instruction_label.set_justify(Gtk.Justification.CENTER)
        self.face_instruction_label.add_css_class("welcome-subtitle")
        self.face_status_card.append(self.face_instruction_label)

        box.append(self.face_status_card)

        # Buttons
        btn_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=10)
        btn_box.set_halign(Gtk.Align.CENTER)
        btn_box.set_margin_top(14)

        btn_row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=14)
        btn_row.set_halign(Gtk.Align.CENTER)

        self.btn_start_face_id = Gtk.Button(label=self.tr("Set Up Face ID", "Configurar reconocimiento facial"))
        self.btn_start_face_id.add_css_class("pulsar-continue-btn")
        self.btn_start_face_id.connect("clicked", self.on_start_face_id_clicked)
        btn_row.append(self.btn_start_face_id)

        self.btn_skip_face_id = Gtk.Button(label=self.tr("Set Up Later", "Configurar más tarde"))
        self.btn_skip_face_id.add_css_class("secondary-action")
        self.btn_skip_face_id.connect("clicked", self.on_skip_face_id_clicked)
        btn_row.append(self.btn_skip_face_id)

        btn_box.append(btn_row)
        box.append(btn_box)

        self.stack.add_named(box, "face_id")

    def on_start_face_id_clicked(self, btn):
        self.btn_start_face_id.set_sensitive(False)
        if hasattr(self, 'face_status_card'):
            self.face_status_card.set_visible(True)
        self.face_progress_bar.set_visible(True)
        self.face_progress_bar.set_fraction(0.2)
        self.face_instruction_label.set_markup(f"<b>{self.tr('Looking at camera. Keep your face centered...', 'Mirando a la cámara. Mantén el rostro centrado...')}</b>")

        username = getattr(self, "saved_username", None) or self.username_entry.get_text().strip() or GLib.get_user_name()

        def face_thread():
            if "TEST_MODE" in os.environ:
                for step in range(1, 5):
                    time.sleep(0.4)
                    frac = step / 4.0
                    GLib.idle_add(self.update_face_id_progress, frac, self.tr("Analyzing facial features...", "Analizando rasgos faciales..."))
                GLib.idle_add(self.on_face_id_success)
                return

            try:
                proc = subprocess.run(["gaze", "add-face", "default", "-u", username], stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=20)
                if proc.returncode == 0:
                    GLib.idle_add(self.on_face_id_success)
                else:
                    GLib.idle_add(self.on_face_id_failed)
            except Exception:
                GLib.idle_add(self.on_face_id_failed)

        threading.Thread(target=face_thread, daemon=True).start()

    def update_face_id_progress(self, frac, msg):
        if frac is not None:
            self.face_progress_bar.set_fraction(frac)
        self.face_instruction_label.set_markup(f"<b>{msg}</b>")

    def on_face_id_success(self):
        self.face_id_enrolled = True
        self.face_progress_bar.set_fraction(1.0)
        self.face_instruction_label.set_markup(f"<span color='#34c759'><b>✓ {self.tr('Face ID configured successfully', 'Face ID configurado con éxito')}</b></span>")
        self.btn_start_face_id.set_visible(False)
        self.btn_skip_face_id.set_label(self.tr("Continue", "Continuar"))
        self.btn_skip_face_id.remove_css_class("secondary-action")
        self.btn_skip_face_id.add_css_class("pulsar-continue-btn")

    def on_face_id_failed(self):
        self.btn_start_face_id.set_sensitive(True)
        self.face_progress_bar.set_visible(False)
        self.face_instruction_label.set_markup(f"<span color='#ff3b30'>{self.tr('Could not detect face clearly. Try with better lighting.', 'No se pudo detectar el rostro con claridad. Intenta con más iluminación.')}</span>")

    def on_skip_face_id_clicked(self, btn):
        self._go_to_presence_or_theme()

    # ==========================================================================
    # Presence Detection Page
    # ==========================================================================
    def build_presence_page(self):
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=14)
        box.set_valign(Gtk.Align.CENTER)
        box.set_halign(Gtk.Align.CENTER)
        box.set_size_request(520, -1)

        radar_icon = Gtk.Image.new_from_icon_name("security-high-symbolic")
        radar_icon.set_pixel_size(72)
        radar_icon.add_css_class("symbolic-blue")
        box.append(radar_icon)

        title = Gtk.Label()
        title.set_markup(f"<span font_weight='bold' size='16000'>{self.tr('Presence Detection', 'Detección de presencia')}</span>")
        title.add_css_class("welcome-title")
        box.append(title)

        subtitle = Gtk.Label(label=self.tr(
            "Protect your privacy by automatically locking your computer when you walk away from the screen.",
            "Protege tu privacidad bloqueando el equipo automáticamente cuando te alejes de la pantalla."
        ))
        subtitle.set_wrap(True)
        subtitle.set_justify(Gtk.Justification.CENTER)
        subtitle.add_css_class("welcome-subtitle")
        subtitle.set_max_width_chars(52)
        box.append(subtitle)

        # Settings Box
        pref_group = Adw.PreferencesGroup()
        pref_group.set_size_request(420, -1)

        self.ootb_presence_switch = Adw.SwitchRow()
        self.ootb_presence_switch.set_title(self.tr("Auto-lock on absence", "Bloqueo automático al alejarse"))
        self.ootb_presence_switch.set_subtitle(self.tr(
            "Lock screen when not in front of the computer",
            "Bloquear la pantalla cuando te alejes del equipo"
        ))
        self.ootb_presence_switch.set_active(False)
        pref_group.add(self.ootb_presence_switch)

        self.ootb_presence_timeout = Adw.ComboRow()
        self.ootb_presence_timeout.set_title(self.tr("Lock timeout", "Tiempo de espera"))
        self.ootb_presence_timeout.set_subtitle(self.tr("Time of absence before locking", "Tiempo de ausencia antes de bloquear"))
        model = Gtk.StringList.new([
            self.tr("15 seconds (High security)", "15 segundos (Máxima seguridad)"),
            self.tr("30 seconds (Recommended)", "30 segundos (Recomendado)"),
            self.tr("1 minute", "1 minuto"),
            self.tr("2 minutes", "2 minutos")
        ])
        self.ootb_presence_timeout.set_model(model)
        self.ootb_presence_timeout.set_selected(1) # 30s
        pref_group.add(self.ootb_presence_timeout)

        box.append(pref_group)

        privacy_lbl = Gtk.Label()
        privacy_lbl.set_markup(f"<span size='small' color='#86868b'>{self.tr('Processing is 100% on-device and private. You can change this later in Settings.', 'El procesamiento es 100% local y privado. Puedes cambiarlo más adelante en Ajustes.')}</span>")
        privacy_lbl.set_wrap(True)
        privacy_lbl.set_justify(Gtk.Justification.CENTER)
        privacy_lbl.set_max_width_chars(52)
        box.append(privacy_lbl)

        # Action Buttons
        btn_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=14)
        btn_box.set_halign(Gtk.Align.CENTER)

        btn_continue = Gtk.Button(label=self.tr("Continue", "Continuar"))
        btn_continue.add_css_class("pulsar-continue-btn")
        btn_continue.connect("clicked", self.on_presence_continue_clicked)
        btn_box.append(btn_continue)

        box.append(btn_box)

        self.stack.add_named(box, "presence_select")

    def on_presence_continue_clicked(self, btn):
        self.selected_presence_enabled = self.ootb_presence_switch.get_active()
        idx = self.ootb_presence_timeout.get_selected()
        mapping = {0: 15, 1: 30, 2: 60, 3: 120}
        self.selected_presence_timeout = mapping.get(idx, 30)
        self.stack.set_visible_child_name("theme_select")


    def build_theme_page(self):
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=16)
        box.set_valign(Gtk.Align.CENTER)
        box.set_halign(Gtk.Align.CENTER)

        icon = Gtk.Image.new_from_icon_name("preferences-desktop-display-symbolic")
        icon.set_pixel_size(72)
        icon.add_css_class("symbolic-blue")
        box.append(icon)

        title = Gtk.Label()
        title.set_markup("<span font_weight='bold' size='16000'>Choose Your Look</span>")
        title.add_css_class("welcome-title")
        box.append(title)

        desc = Gtk.Label(label="Select an appearance style for Pulsar OS.")
        desc.add_css_class("welcome-subtitle")
        box.append(desc)

        # Horizontal Box for Dark (Recommended) / Liquid Glass / Light options
        cards_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=20)
        cards_box.set_halign(Gtk.Align.CENTER)
        box.append(cards_box)

        # 1. Dark Theme Card (RECOMMENDED - default)
        self.dark_card = Gtk.Button()
        self.dark_card.add_css_class("theme-card")
        self.dark_card.add_css_class("selected") # default recommended
        
        dark_vbox = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6)
        dark_vbox.set_halign(Gtk.Align.CENTER)
        
        dark_preview = Gtk.Frame()
        dark_preview.add_css_class("theme-preview-dark")
        dark_vbox.append(dark_preview)
        
        dark_lbl = Gtk.Label(label="Dark")
        dark_lbl.add_css_class("theme-card-title")
        dark_vbox.append(dark_lbl)

        dark_badge = Gtk.Label(label="(Recommended)")
        dark_badge.add_css_class("theme-card-badge")
        dark_vbox.append(dark_badge)
        
        self.dark_card.set_child(dark_vbox)
        self.dark_card.connect("clicked", self.on_dark_theme_selected)
        cards_box.append(self.dark_card)

        # 2. Liquid Glass Theme Card (Dark + Liquid Glass)
        self.glass_card = Gtk.Button()
        self.glass_card.add_css_class("theme-card")
        
        glass_vbox = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6)
        glass_vbox.set_halign(Gtk.Align.CENTER)
        
        glass_preview = Gtk.Frame()
        glass_preview.add_css_class("theme-preview-glass")
        glass_vbox.append(glass_preview)
        
        glass_lbl = Gtk.Label(label="Liquid Glass")
        glass_lbl.add_css_class("theme-card-title")
        glass_vbox.append(glass_lbl)

        glass_badge = Gtk.Label(label="(Dark + Glass)")
        glass_badge.add_css_class("theme-card-badge")
        glass_vbox.append(glass_badge)
        
        self.glass_card.set_child(glass_vbox)
        self.glass_card.connect("clicked", self.on_glass_theme_selected)
        cards_box.append(self.glass_card)

        # 3. Light Theme Card
        self.light_card = Gtk.Button()
        self.light_card.add_css_class("theme-card")
        
        light_vbox = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6)
        light_vbox.set_halign(Gtk.Align.CENTER)
        
        light_preview = Gtk.Frame()
        light_preview.add_css_class("theme-preview-light")
        light_vbox.append(light_preview)
        
        light_lbl = Gtk.Label(label="Light")
        light_lbl.add_css_class("theme-card-title")
        light_vbox.append(light_lbl)

        light_spacer = Gtk.Label(label="")
        light_spacer.add_css_class("theme-card-badge")
        light_vbox.append(light_spacer)
        
        self.light_card.set_child(light_vbox)
        self.light_card.connect("clicked", self.on_light_theme_selected)
        cards_box.append(self.light_card)

        self.stack.add_named(box, "theme_select")

    def on_dark_theme_selected(self, btn):
        self.dark_card.add_css_class("selected")
        self.glass_card.remove_css_class("selected")
        self.light_card.remove_css_class("selected")
        self.set_theme_mode("dark")

    def on_glass_theme_selected(self, btn):
        self.glass_card.add_css_class("selected")
        self.dark_card.remove_css_class("selected")
        self.light_card.remove_css_class("selected")
        self.set_theme_mode("liquid_glass")

    def on_light_theme_selected(self, btn):
        self.light_card.add_css_class("selected")
        self.dark_card.remove_css_class("selected")
        self.glass_card.remove_css_class("selected")
        self.set_theme_mode("light")

    def set_theme_mode(self, mode):
        self.selected_theme = mode
        if mode in ["dark", "liquid_glass"]:
            self.add_css_class("dark-theme")
            Adw.StyleManager.get_default().set_color_scheme(Adw.ColorScheme.FORCE_DARK)
        else:
            self.remove_css_class("dark-theme")
            Adw.StyleManager.get_default().set_color_scheme(Adw.ColorScheme.FORCE_LIGHT)

        # Apply live effect immediately if running in an active GNOME user session
        try:
            if mode == "liquid_glass":
                subprocess.Popen(
                    ["/bin/sh", "-c",
                     "gnome-extensions enable liquid-glass@thinkingcoding1231.gmail.com 2>/dev/null; "
                     "gnome-extensions disable blur-my-shell@aunetx 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.blur-my-shell.applications blur false 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.blur-my-shell.overview blur false 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.blur-my-shell.dash-to-dock blur false 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.blur-my-shell.popup blur false 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.blur-my-shell.panel blur false 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.dash-to-dock apply-custom-theme true 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.dash-to-dock transparency-mode 'FIXED' 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.dash-to-dock background-opacity 0.0 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.dash-to-dock custom-theme-shrink true 2>/dev/null; "
                     "gsettings set org.gnome.desktop.interface color-scheme 'prefer-dark' 2>/dev/null; "
                     "gsettings set org.gnome.desktop.interface gtk-theme 'MacTahoe-Dark' 2>/dev/null; "
                     "gsettings set org.gnome.desktop.interface icon-theme 'MacTahoe-blue-dark' 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.user-theme name 'MacTahoe-Dark' 2>/dev/null; "
                     "dconf write /org/gnome/shell/extensions/liquid-glass/enable-application-glass 'true' 2>/dev/null; "
                     "dconf write /org/gnome/shell/extensions/liquid-glass/application-glass-all-windows 'true' 2>/dev/null; "
                     "dconf write /org/gnome/shell/extensions/liquid-glass/application-content-opacity '1.0' 2>/dev/null; "
                     "dconf write /org/gnome/shell/extensions/liquid-glass/enable-dock-glass 'true' 2>/dev/null; "
                     "dconf write /org/gnome/shell/extensions/liquid-glass/enable-menu-glass 'true' 2>/dev/null; "
                     "dconf write /org/gnome/shell/extensions/liquid-glass/enable-notification-glass 'true' 2>/dev/null; "
                     "dconf write /org/gnome/shell/extensions/liquid-glass/enable-osd-glass 'true' 2>/dev/null; "
                     "dconf write /org/gnome/shell/extensions/liquid-glass/enable-quick-settings-glass 'true' 2>/dev/null"],
                    stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL
                )
            elif mode == "dark":
                subprocess.Popen(
                    ["/bin/sh", "-c",
                     "gnome-extensions disable liquid-glass@thinkingcoding1231.gmail.com 2>/dev/null; "
                     "gnome-extensions enable blur-my-shell@aunetx 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.blur-my-shell.applications blur true 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.blur-my-shell.applications enable-all true 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.blur-my-shell.applications dynamic-opacity false 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.blur-my-shell.applications opacity 255 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.blur-my-shell.applications sigma 23 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.blur-my-shell.applications corner-radius 18 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.blur-my-shell.applications pipeline 'pipeline_default_rounded' 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.blur-my-shell.overview blur true 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.blur-my-shell.dash-to-dock blur true 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.blur-my-shell.dash-to-dock override-background true 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.blur-my-shell.dash-to-dock style-dash-to-dock 2 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.blur-my-shell.dash-to-dock sigma 30 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.blur-my-shell.dash-to-dock brightness 0.64 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.blur-my-shell.dash-to-dock pipeline 'pipeline_default_rounded' 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.blur-my-shell.dash-to-dock static-blur true 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.blur-my-shell.popup blur true 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.blur-my-shell.panel blur false 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.dash-to-dock apply-custom-theme false 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.dash-to-dock transparency-mode 'FIXED' 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.dash-to-dock background-opacity 0.15 2>/dev/null; "
                     "gsettings set org.gnome.desktop.interface color-scheme 'prefer-dark' 2>/dev/null; "
                     "gsettings set org.gnome.desktop.interface gtk-theme 'MacTahoe-Dark' 2>/dev/null; "
                     "gsettings set org.gnome.desktop.interface icon-theme 'MacTahoe-blue-dark' 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.user-theme name 'MacTahoe-Dark' 2>/dev/null"],
                    stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL
                )
            elif mode == "light":
                subprocess.Popen(
                    ["/bin/sh", "-c",
                     "gnome-extensions disable liquid-glass@thinkingcoding1231.gmail.com 2>/dev/null; "
                     "gnome-extensions enable blur-my-shell@aunetx 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.blur-my-shell.applications blur true 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.blur-my-shell.applications enable-all true 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.blur-my-shell.applications dynamic-opacity false 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.blur-my-shell.applications opacity 255 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.blur-my-shell.applications sigma 23 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.blur-my-shell.applications corner-radius 18 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.blur-my-shell.applications pipeline 'pipeline_default_rounded' 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.blur-my-shell.overview blur true 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.blur-my-shell.dash-to-dock blur true 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.blur-my-shell.dash-to-dock override-background true 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.blur-my-shell.dash-to-dock style-dash-to-dock 2 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.blur-my-shell.dash-to-dock sigma 30 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.blur-my-shell.dash-to-dock brightness 0.64 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.blur-my-shell.dash-to-dock pipeline 'pipeline_default_rounded' 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.blur-my-shell.dash-to-dock static-blur true 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.blur-my-shell.popup blur true 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.blur-my-shell.panel blur false 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.dash-to-dock apply-custom-theme false 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.dash-to-dock transparency-mode 'FIXED' 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.dash-to-dock background-opacity 0.15 2>/dev/null; "
                     "gsettings set org.gnome.desktop.interface color-scheme 'prefer-light' 2>/dev/null; "
                     "gsettings set org.gnome.desktop.interface gtk-theme 'MacTahoe-Light' 2>/dev/null; "
                     "gsettings set org.gnome.desktop.interface icon-theme 'MacTahoe-blue-light' 2>/dev/null; "
                     "gsettings set org.gnome.shell.extensions.user-theme name 'MacTahoe-Light' 2>/dev/null"],
                    stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL
                )
        except Exception:
            pass

    def set_theme_dark(self, is_dark):
        self.set_theme_mode("dark" if is_dark else "light")
    def build_progress_page(self):
        self.progress_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=14)
        self.progress_box.set_valign(Gtk.Align.CENTER)
        self.progress_box.set_halign(Gtk.Align.CENTER)
        self.progress_box.set_size_request(520, -1)

        # Header Icon
        self.progress_icon = Gtk.Image.new_from_icon_name("system-run-symbolic")
        self.progress_icon.set_pixel_size(56)
        self.progress_icon.add_css_class("suggested-action")
        self.progress_box.append(self.progress_icon)

        # Title
        self.progress_title = Gtk.Label(label="Configuring your system...")
        self.progress_title.add_css_class("welcome-title")
        self.progress_box.append(self.progress_title)

        # Subtitle
        self.progress_subtitle = Gtk.Label(label="Please wait while Pulsar OS sets up your user account and system files.")
        self.progress_subtitle.add_css_class("welcome-subtitle")
        self.progress_box.append(self.progress_subtitle)

        # Persistent Progress bar
        self.progress_bar = Gtk.ProgressBar()
        self.progress_bar.add_css_class("progress-bar-thin")
        self.progress_bar.set_size_request(420, -1)
        self.progress_bar.set_halign(Gtk.Align.CENTER)
        self.progress_box.append(self.progress_bar)

        # Real-time progress row: latest log message on left, live log view button on right
        info_row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)
        info_row.set_halign(Gtk.Align.CENTER)
        info_row.set_size_request(420, -1)

        self.progress_label = Gtk.Label(label="Starting configuration...")
        self.progress_label.add_css_class("progress-text")
        self.progress_label.set_hexpand(True)
        self.progress_label.set_halign(Gtk.Align.START)
        self.progress_label.set_ellipsize(Pango.EllipsizeMode.END)
        self.progress_label.set_max_width_chars(42)
        info_row.append(self.progress_label)

        self.btn_log = Gtk.Button()
        self.btn_log.set_icon_name("utilities-terminal-symbolic")
        self.btn_log.set_tooltip_text("Show Configuration Log")
        self.btn_log.add_css_class("flat")
        self.btn_log.connect("clicked", self.on_toggle_live_log_clicked)
        info_row.append(self.btn_log)

        self.progress_box.append(info_row)

        # Live log viewer panel (collapsible)
        self.log_panel = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=4)
        self.log_panel.set_visible(False)
        self.log_panel.set_halign(Gtk.Align.CENTER)

        log_scrolled = Gtk.ScrolledWindow()
        log_scrolled.set_size_request(480, 160)
        log_scrolled.set_policy(Gtk.PolicyType.AUTOMATIC, Gtk.PolicyType.AUTOMATIC)
        log_scrolled.add_css_class("live-log-view-flat")

        self.log_buffer = Gtk.TextBuffer()
        self.log_text_view = Gtk.TextView(buffer=self.log_buffer)
        self.log_text_view.set_editable(False)
        self.log_text_view.set_monospace(True)
        self.log_text_view.set_wrap_mode(Gtk.WrapMode.WORD_CHAR)
        self.log_text_view.add_css_class("live-log-text")

        log_scrolled.set_child(self.log_text_view)
        self.log_panel.append(log_scrolled)
        self.progress_box.append(self.log_panel)

        # Compatibility dummy spinner
        self.progress_spinner = Gtk.Spinner()
        self.progress_spinner.set_visible(False)

        self.stack.add_named(self.progress_box, "setup_progress")

    def on_toggle_live_log_clicked(self, btn):
        visible = self.log_panel.get_visible()
        self.log_panel.set_visible(not visible)
        self.btn_log.set_tooltip_text("Hide Configuration Log" if not visible else "Show Configuration Log")
        if not visible and hasattr(self, 'log_buffer') and hasattr(self, 'log_text_view'):
            mark = self.log_buffer.create_mark(None, self.log_buffer.get_end_iter(), False)
            self.log_text_view.scroll_to_mark(mark, 0.0, True, 0.0, 1.0)

    def append_log_line(self, msg, fraction=None):
        def _update():
            if hasattr(self, 'log_buffer') and self.log_buffer:
                iter_end = self.log_buffer.get_end_iter()
                self.log_buffer.insert(iter_end, msg + "\n")
                if hasattr(self, 'log_panel') and self.log_panel.get_visible() and hasattr(self, 'log_text_view'):
                    mark = self.log_buffer.create_mark(None, self.log_buffer.get_end_iter(), False)
                    self.log_text_view.scroll_to_mark(mark, 0.0, True, 0.0, 1.0)
            if hasattr(self, 'progress_label') and self.progress_label:
                clean = msg.strip()
                if clean.startswith("Executing: "):
                    clean = clean[len("Executing: "):]
                if not clean.startswith("  exit="):
                    self.progress_label.set_text(clean)
            if fraction is not None and hasattr(self, 'progress_bar') and self.progress_bar:
                self.progress_bar.set_fraction(fraction)
            return False
        GLib.idle_add(_update)

    def build_finished_page(self):
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=14)
        box.set_valign(Gtk.Align.CENTER)
        box.set_halign(Gtk.Align.CENTER)

        image = Gtk.Image.new_from_icon_name("object-select-symbolic")
        image.set_pixel_size(80)
        image.add_css_class("suggested-action")
        box.append(image)

        title = Gtk.Label()
        title.set_markup(f"<span font_weight='bold' size='16000'>{self.tr('All Set', 'Todo listo')}</span>")
        title.add_css_class("welcome-title")
        box.append(title)

        desc = Gtk.Label(label=self.tr("Your computer is ready to use.", "Tu equipo está listo para usarse."))
        desc.add_css_class("welcome-subtitle")
        box.append(desc)

        # Primary action: Restart Now button
        self.btn_restart_now = Gtk.Button(label=self.tr("Restart Now", "Reiniciar ahora"))
        self.btn_restart_now.add_css_class("suggested-action")
        self.btn_restart_now.add_css_class("pulsar-continue-btn")
        self.btn_restart_now.set_halign(Gtk.Align.CENTER)
        self.btn_restart_now.set_margin_top(16)
        self.btn_restart_now.connect("clicked", self.on_restart_now_clicked)
        box.append(self.btn_restart_now)

        # Buffer retained in memory for copying
        if not hasattr(self, 'log_buffer') or not self.log_buffer:
            self.log_buffer = Gtk.TextBuffer()

        # Secondary actions row: Copy Setup Log & Optional Driver Optimization
        sec_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=10)
        sec_box.set_halign(Gtk.Align.CENTER)
        sec_box.set_margin_top(6)

        copy_btn = Gtk.Button(label=self.tr("Copy Setup Log", "Copiar registro"))
        copy_btn.add_css_class("secondary-action")
        copy_btn.connect("clicked", self.on_copy_log_clicked)
        sec_box.append(copy_btn)

        self.btn_optimize_drivers = Gtk.Button(label=self.tr("Optimize Drivers", "Optimizar drivers"))
        self.btn_optimize_drivers.set_tooltip_text(self.tr(
            "Remove unused GPU drivers and CPU microcode to free disk space",
            "Elimina drivers de GPU y microcódigo de CPU no usados en este equipo"
        ))
        self.btn_optimize_drivers.add_css_class("secondary-action")
        self.btn_optimize_drivers.connect("clicked", self.on_optimize_drivers_clicked)
        sec_box.append(self.btn_optimize_drivers)

        box.append(sec_box)

        self.stack.add_named(box, "finished")

    def on_optimize_drivers_clicked(self, btn):
        btn.set_sensitive(False)
        btn.set_label(self.tr("Optimizing...", "Optimizando..."))

        def _worker():
            try:
                import glob as _glob
                pci_data = ""
                try:
                    res = subprocess.run(["lspci"], capture_output=True, text=True, timeout=5)
                    if res.returncode == 0:
                        pci_data = res.stdout.lower()
                except Exception:
                    pass
                pci_vendors = set()
                for vf in _glob.glob("/sys/bus/pci/devices/*/vendor"):
                    try:
                        with open(vf) as f:
                            pci_vendors.add(f.read().strip().lower())
                    except Exception:
                        pass
                has_nvidia = ("0x10de" in pci_vendors or "10de" in pci_vendors or "nvidia" in pci_data)

                cpu_vendor = ""
                try:
                    with open("/proc/cpuinfo") as cf:
                        for line in cf:
                            if line.startswith("vendor_id"):
                                cpu_vendor = line.split(":", 1)[1].strip()
                                break
                except Exception:
                    pass

                is_deb = os.path.exists("/etc/debian_version")
                if not has_nvidia:
                    if is_deb:
                        subprocess.run(["sudo", "env", "DEBIAN_FRONTEND=noninteractive", "dpkg", "--purge", "--force-all", "nvidia-driver", "nvidia-kernel-dkms"], capture_output=True, timeout=30)
                    else:
                        subprocess.run(["sudo", "pacman", "-Rdd", "--noconfirm", "nvidia", "nvidia-dkms", "nvidia-utils", "nvidia-settings", "lib32-nvidia-utils"], capture_output=True, timeout=30)

                if "AuthenticAMD" in cpu_vendor or "AMD" in cpu_vendor:
                    if is_deb:
                        subprocess.run(["sudo", "env", "DEBIAN_FRONTEND=noninteractive", "dpkg", "--purge", "--force-all", "intel-microcode"], capture_output=True, timeout=30)
                    else:
                        subprocess.run(["sudo", "pacman", "-Rdd", "--noconfirm", "intel-ucode"], capture_output=True, timeout=30)
                elif "GenuineIntel" in cpu_vendor or "Intel" in cpu_vendor:
                    if is_deb:
                        subprocess.run(["sudo", "env", "DEBIAN_FRONTEND=noninteractive", "dpkg", "--purge", "--force-all", "amd64-microcode"], capture_output=True, timeout=30)
                    else:
                        subprocess.run(["sudo", "pacman", "-Rdd", "--noconfirm", "amd-ucode"], capture_output=True, timeout=30)

                GLib.idle_add(lambda: btn.set_label(self.tr("✓ Drivers optimized", "✓ Drivers optimizados")))
            except Exception:
                GLib.idle_add(lambda: btn.set_label(self.tr("Optimize Drivers", "Optimizar drivers")))
                GLib.idle_add(lambda: btn.set_sensitive(True))

        threading.Thread(target=_worker, daemon=True).start()

    def on_restart_now_clicked(self, btn):
        btn.set_sensitive(False)
        self.run_final_cleanup(reboot=True)

    def on_copy_log_clicked(self, btn):
        content = ""
        for log_path in ("/var/log/pulsaros/ootb.log", "/tmp/pulsar-ootb.log"):
            if os.path.exists(log_path):
                try:
                    with open(log_path, "r", encoding="utf-8", errors="replace") as f:
                        content = f.read()
                    if content:
                        break
                except Exception:
                    pass
        if not content and hasattr(self, 'log_buffer') and self.log_buffer:
            content = self.log_buffer.get_text(self.log_buffer.get_start_iter(), self.log_buffer.get_end_iter(), True)

        if content:
            try:
                clipboard = self.get_clipboard()
                clipboard.set_text(content)
            except Exception:
                pass
            try:
                subprocess.run(["wl-copy"], input=content.encode("utf-8"), capture_output=True)
            except Exception:
                pass
            btn.set_label("Copied!")
            GLib.timeout_add(2500, lambda: btn.set_label("Copy Setup Log"))
        else:
            btn.set_label("No logs found")
            GLib.timeout_add(2500, lambda: btn.set_label("Copy Setup Log"))

    def load_log_to_view(self):
        log_path = "/var/log/pulsaros/ootb.log"
        if not os.path.exists(log_path):
            log_path = "/tmp/pulsar-ootb.log"
        content = ""
        if os.path.exists(log_path):
            try:
                with open(log_path, "r") as f:
                    content = f.read()
            except Exception as e:
                content = f"Error reading log: {e}"
        else:
            content = "Log file not found."
        
        self.log_buffer.set_text(content)

    def on_back_clicked(self, btn):
        current_page = self.stack.get_visible_child_name()

        if current_page == "quick_setup":
            if not getattr(self, "detection_successful", False):
                self.stack.set_visible_child_name("country_select")
                self.btn_back.set_visible(False)
                self.btn_next.set_sensitive(bool(self.selected_country))
        elif current_page == "country_select":
            if getattr(self, "detection_successful", False):
                self.is_customizing = False
                self.stack.set_visible_child_name("quick_setup")
                self.btn_back.set_visible(False)
                self.btn_next.set_sensitive(True)
        elif current_page == "lang_select":
            self.stack.set_visible_child_name("country_select")
            self.btn_back.set_visible(getattr(self, "detection_successful", False))
            self.btn_next.set_sensitive(bool(self.selected_country))
        elif current_page == "keymap_select":
            if getattr(self, "is_customizing", False):
                self.stack.set_visible_child_name("lang_select")
            else:
                self.stack.set_visible_child_name("country_select")
                if not getattr(self, "detection_successful", False):
                    self.btn_back.set_visible(False)
            self.btn_next.set_sensitive(True)
        elif current_page == "timezone":
            self.stack.set_visible_child_name("keymap_select")
            self.btn_next.set_sensitive(True)
        elif current_page == "wifi_select":
            if getattr(self, "is_customizing", False):
                self.stack.set_visible_child_name("timezone")
            else:
                self.stack.set_visible_child_name("quick_setup")
                self.btn_back.set_visible(False)
            self.btn_next.set_sensitive(True)
        elif current_page == "account":
            if getattr(self, "is_customizing", False):
                if get_active_network():
                    self.stack.set_visible_child_name("timezone")
                else:
                    self.stack.set_visible_child_name("wifi_select")
            else:
                self.stack.set_visible_child_name("quick_setup")
                self.btn_back.set_visible(False)
            self.btn_next.set_sensitive(True)
        elif current_page == "touch_id":
            self.stack.set_visible_child_name("account")
            self.update_nav_buttons()
        elif current_page == "face_id":
            if self.has_fingerprint:
                self.stack.set_visible_child_name("touch_id")
            else:
                self.stack.set_visible_child_name("account")
            self.update_nav_buttons()
        elif current_page == "presence_select":
            if self.has_face_id:
                self.stack.set_visible_child_name("face_id")
            elif self.has_fingerprint:
                self.stack.set_visible_child_name("touch_id")
            else:
                self.stack.set_visible_child_name("account")
            self.update_nav_buttons()
        elif current_page == "theme_select":
            self.btn_next.set_sensitive(True)
            self.set_next_button_arrow()
            if self.has_camera:
                self.stack.set_visible_child_name("presence_select")
            elif self.has_face_id:
                self.stack.set_visible_child_name("face_id")
            elif self.has_fingerprint:
                self.stack.set_visible_child_name("touch_id")
            else:
                self.stack.set_visible_child_name("account")
            self.update_nav_buttons()

    def show_error(self, message):
        dialog = Adw.MessageDialog(
            transient_for=self,
            heading="Setup Error",
            body=message
        )
        dialog.add_response("ok", "OK")
        dialog.add_response("view_log", "View Log")
        dialog.set_default_response("ok")

        def on_response(d, response_id):
            if response_id == "view_log":
                subprocess.Popen(["xdg-open", "/tmp/pulsar-ootb.log"])
            d.destroy()

        dialog.connect("response", on_response)
        dialog.present()


    def preselect_defaults(self):
        if self.selected_country and hasattr(self, 'country_listbox'):
            self.select_listbox_row_by_value(self.country_listbox, "country_name", self.selected_country)

        if self.selected_language and hasattr(self, 'lang_listbox'):
            self.select_listbox_row_by_value(self.lang_listbox, "lang_val", self.selected_language)

        if self.selected_keymap and hasattr(self, 'keymap_listbox'):
            self.select_listbox_row_by_value(self.keymap_listbox, "key_val", self.selected_keymap)

        if self.selected_timezone and hasattr(self, 'tz_listbox'):
            self.select_listbox_row_by_value(self.tz_listbox, "tz_val", self.selected_timezone)

        self.update_nav_buttons()

    def select_listbox_row_by_value(self, listbox, key_attr, target_value):
        row = listbox.get_first_child()
        while row is not None:
            val = getattr(row, key_attr, None)
            if val == target_value:
                listbox.select_row(row)
                break
            row = row.get_next_sibling()

    def select_listbox_row_by_index(self, listbox, index):
        idx = 0
        row = listbox.get_first_child()
        while row is not None:
            if idx == index:
                listbox.select_row(row)
                break
            row = row.get_next_sibling()
            idx += 1

    def on_next_clicked(self, btn):
        current_page = self.stack.get_visible_child_name()

        # Guard: do not allow proceeding if button is not sensitive
        if not self.btn_next.get_sensitive():
            return

        if current_page == "quick_setup":
            # Accepted Express Setup presets -> skip manual timezone/keymap pages
            self.is_customizing = False
            active_net = get_active_network()
            if active_net:
                self.stack.set_visible_child_name("account")
            else:
                self.stack.set_visible_child_name("wifi_select")
            self.update_nav_buttons()

        elif current_page == "country_select":
            if not getattr(self, "selected_country", None) and hasattr(self, "country_listbox"):
                sel_row = self.country_listbox.get_selected_row()
                if sel_row is not None:
                    self.selected_country = sel_row.country_name
            c_def = get_country_defaults(self.selected_country)
            if c_def:
                if c_def.get('locale'):
                    self.selected_language = c_def['locale']
                    if hasattr(self, 'lang_listbox'):
                        self.select_listbox_row_by_value(self.lang_listbox, "lang_val", self.selected_language)
                if c_def.get('layout'):
                    self.selected_keymap = c_def['layout']
                    if hasattr(self, 'keymap_listbox'):
                        self.select_listbox_row_by_value(self.keymap_listbox, "key_val", self.selected_keymap)
                if c_def.get('timezone') and c_def['timezone'] != 'UTC':
                    self.selected_timezone = c_def['timezone']
                    if hasattr(self, 'tz_listbox'):
                        self.select_listbox_row_by_value(self.tz_listbox, "tz_val", self.selected_timezone)
            if getattr(self, "is_customizing", False):
                self.stack.set_visible_child_name("lang_select")
            else:
                self.update_quick_setup_summary()
                self.stack.set_visible_child_name("quick_setup")
            self.update_nav_buttons()

        elif current_page == "lang_select":
            self.stack.set_visible_child_name("keymap_select")
            self.update_nav_buttons()

        elif current_page == "keymap_select":
            if getattr(self, "is_customizing", False):
                self.stack.set_visible_child_name("timezone")
            else:
                self.stack.set_visible_child_name("wifi_select")
                self.refresh_wifi_status()
            self.update_nav_buttons()

        elif current_page == "timezone":
            if get_active_network():
                self.stack.set_visible_child_name("account")
            else:
                self.stack.set_visible_child_name("wifi_select")
                self.refresh_wifi_status()
            self.update_nav_buttons()

        elif current_page == "wifi_select":
            self.stack.set_visible_child_name("account")
            self.update_nav_buttons()

        elif current_page == "account":
            fullname = self.fullname_entry.get_text().strip()
            username = self.username_entry.get_text().strip()
            password = self.password_entry.get_text().strip()
            confirm = self.confirm_entry.get_text().strip()

            if not fullname or not username or not password:
                self.show_error("All fields are required.")
                return
            if password != confirm:
                self.show_error("Passwords do not match.")
                return
            if not re.match(r"^[a-z0-9_-]{3,16}$", username):
                self.show_error("Account name must be 3-16 characters and alphanumeric.")
                return

            # Crear usuario si no existe (para permitir enrolar huella correctamente)
            try:
                import subprocess
                res = subprocess.run(["id", username], capture_output=True, text=True, timeout=2)
                if res.returncode != 0:
                    subprocess.run(["sudo", "useradd", "-m", "-s", "/bin/bash", username], timeout=3)
            except Exception:
                pass

            self.saved_fullname = fullname
            self.saved_username = username
            self.saved_password = password

            self.btn_next.set_sensitive(True)
            self.set_next_button_arrow()

            if self.has_fingerprint:
                self.stack.set_visible_child_name("touch_id")
            elif self.has_face_id:
                self.stack.set_visible_child_name("face_id")
            elif self.has_camera:
                self.stack.set_visible_child_name("presence_select")
            else:
                self.stack.set_visible_child_name("theme_select")

        elif current_page == "touch_id":
            if self.has_face_id:
                self.stack.set_visible_child_name("face_id")
            elif self.has_camera:
                self.stack.set_visible_child_name("presence_select")
            else:
                self.stack.set_visible_child_name("theme_select")

        elif current_page == "face_id":
            self._go_to_presence_or_theme()

        elif current_page == "presence_select":
            self.stack.set_visible_child_name("theme_select")

        elif current_page == "theme_select":
            # Disable navigation buttons to prevent double click/concurrency
            self.btn_next.set_sensitive(False)
            self.btn_back.set_sensitive(False)
            self.btn_header_back.set_sensitive(False)

            # Show progress page
            self.stack.set_visible_child_name("setup_progress")
            if hasattr(self, 'progress_bar') and self.progress_bar:
                self.progress_bar.set_fraction(0.0)
            if hasattr(self, 'progress_label') and self.progress_label:
                self.progress_label.set_text("Starting configuration...")

            # Start configuration in a background thread
            threading.Thread(
                target=self.run_setup_backend,
                args=(getattr(self, 'saved_fullname', ''), getattr(self, 'saved_username', ''), getattr(self, 'saved_password', '')),
                daemon=True
            ).start()

        elif current_page == "finished":
            self.run_final_cleanup()

    def run_setup_backend(self, fullname, username, password):
        try:
            log_dir = "/var/log/pulsaros"
            try:
                os.makedirs(log_dir, exist_ok=True)
                os.chmod(log_dir, 0o755)
            except Exception:
                pass

            main_log_file = "/var/log/pulsaros/ootb.log"
            tmp_log_file = "/tmp/pulsar-ootb.log"
            init_header = f"Pulsar OS OOTB Config Log - {time.ctime()}\n"

            for fpath in (main_log_file, tmp_log_file):
                try:
                    with open(fpath, "w") as log:
                        log.write(init_header)
                    os.chmod(fpath, 0o644)
                except Exception:
                    pass

            def log_msg(msg, fraction=None):
                for fpath in (main_log_file, tmp_log_file):
                    try:
                        with open(fpath, "a") as log:
                            log.write(f"{msg}\n")
                    except Exception:
                        pass
                self.append_log_line(msg, fraction)

            def run_cmd(cmd, check=True, timeout=25):
                cmd_str = ' '.join(cmd) if isinstance(cmd, list) else cmd
                log_msg(f"Executing: {cmd_str}")
                if "TEST_MODE" in os.environ:
                    log_msg("[TEST_MODE] Bypassed.")
                    return subprocess.CompletedProcess(cmd, 0, "", "")
                try:
                    res = subprocess.run(cmd, capture_output=True, text=True, timeout=timeout)
                    log_msg(f"  exit={res.returncode} stdout={res.stdout.strip()} stderr={res.stderr.strip()}")
                    if check and res.returncode != 0:
                        raise Exception(f"Command failed (exit {res.returncode}): {cmd_str}\n{res.stderr.strip()}")
                    return res
                except subprocess.TimeoutExpired:
                    log_msg(f"  TIMEOUT ({timeout}s) exceeded for: {cmd_str}")
                    if check:
                        raise Exception(f"Command timed out after {timeout}s: {cmd_str}")
                    return subprocess.CompletedProcess(cmd, 124, "", f"Timeout after {timeout}s")

            def write_temp_and_move(content, dest):
                if "TEST_MODE" in os.environ:
                    log_msg(f"[TEST_MODE] Bypassed file write to {dest}")
                    return
                tmp = dest + ".tmp"
                with open(tmp, "w") as f:
                    f.write(content)
                os.replace(tmp, dest)

            if "TEST_MODE" in os.environ:
                log_msg("[TEST_MODE] Running in simulated mode. No system changes will be made.")
                time.sleep(2.5)
                log_msg("Pulsar OS setup completed successfully!", fraction=1.0)
                GLib.idle_add(self.on_setup_completed)
                return

            # ── Locale ─────────────────────────────────────────────
            # selected_language is like "es_ES" or "es_ES.UTF-8"; normalize
            # encoding suffix to prevent double suffixes like es_ES.UTF-8.UTF-8.
            locale_code = self.selected_language.replace(".UTF-8", "").replace(".utf8", "")
            locale_full = f"{locale_code}.UTF-8"
            log_msg(f"Configuring system locale to {locale_full}...", fraction=0.10)
            # Make sure the locale is enabled in /etc/locale.gen and generated.
            # Both Debian and Arch read /etc/locale.gen (locale-gen takes no args).
            try:
                locale_gen_path = "/etc/locale.gen"
                with open(locale_gen_path, "r") as f:
                    content = f.read()
                new_lines = []
                found = False
                for line in content.splitlines():
                    stripped = line.strip()
                    cand = stripped.lstrip("#").strip()
                    if cand and cand.split() and cand.split()[0] == locale_full:
                        found = True
                        new_lines.append(f"{locale_full} UTF-8")
                    else:
                        new_lines.append(line)
                if not found:
                    new_lines.append(f"{locale_full} UTF-8")
                write_temp_and_move("\n".join(new_lines) + "\n", locale_gen_path)
                # Speed optimization: skip slow locale-gen if already compiled
                loc_norm = locale_full.lower().replace("utf-8", "utf8").replace("-", "")
                existing_locs = subprocess.run(["locale", "-a"], capture_output=True, text=True).stdout.lower().replace("-", "")
                if loc_norm not in existing_locs:
                    run_cmd(["locale-gen"], check=False)
                else:
                    log_msg(f"Fast-path: locale {locale_full} already generated.")
            except Exception as e:
                log_msg(f"Warning: could not enable locale in /etc/locale.gen: {e}")

            try:
                run_cmd(["localectl", "set-locale", f"LANG={locale_full}"])
            except Exception:
                pass

            if os.path.exists("/etc/debian_version"):
                write_temp_and_move(f'LANG="{locale_full}"\nLC_ALL="{locale_full}"\n', "/etc/default/locale")
                run_cmd(["chown", "root:root", "/etc/default/locale"], check=False)
                run_cmd(["chmod", "644", "/etc/default/locale"], check=False)
                run_cmd(["update-locale", f"LANG={locale_full}", f"LC_ALL={locale_full}"], check=False)
            else:
                write_temp_and_move(f"LANG={locale_full}\n", "/etc/locale.conf")
                run_cmd(["chown", "root:root", "/etc/locale.conf"], check=False)
                run_cmd(["chmod", "644", "/etc/locale.conf"], check=False)

            # Update AccountsService and GNOME locale for active user
            try:
                run_cmd(["gsettings", "set", "org.gnome.system.locale", "region", f"'{locale_full}'"], check=False)
                as_dir = "/var/lib/AccountsService/users"
                if os.path.exists(as_dir):
                    for u_file in os.listdir(as_dir):
                        u_path = os.path.join(as_dir, u_file)
                        if os.path.isfile(u_path):
                            with open(u_path, "r") as f:
                                as_txt = f.read()
                            lines = []
                            has_lang = False
                            for l in as_txt.splitlines():
                                if l.startswith("Language="):
                                    lines.append(f"Language={locale_full}")
                                    has_lang = True
                                elif l.startswith("FormatsLocale="):
                                    lines.append(f"FormatsLocale={locale_full}")
                                else:
                                    lines.append(l)
                            if not has_lang:
                                lines.append(f"Language={locale_full}")
                                lines.append(f"FormatsLocale={locale_full}")
                            write_temp_and_move("\n".join(lines) + "\n", u_path)
            except Exception as e:
                log_msg(f"Warning updating AccountsService locale: {e}")

            # ── OCR & Tesseract Language Pack (Offline pre-baked) ──
            log_msg("Using pre-installed Tesseract OCR language packs.", fraction=0.25)

            # ── Keyboard ──────────────────────────────────────────
            log_msg(f"Configuring keyboard layout: {self.selected_keymap}...", fraction=0.40)
            try:
                run_cmd(["localectl", "set-keymap", self.selected_keymap], timeout=15)
            except Exception:
                log_msg("Fallback: writing /etc/default/keyboard directly")
                kb_content = (
                    'XKBMODEL="pc105"\n'
                    f'XKBLAYOUT="{self.selected_keymap}"\n'
                    'XKBVARIANT=""\n'
                    'XKBOPTIONS=""\n'
                    'BACKSPACE="guess"\n'
                )
                write_temp_and_move(kb_content, "/etc/default/keyboard")

            # ── Timezone ──────────────────────────────────────────
            log_msg(f"Configuring timezone: {self.selected_timezone}...", fraction=0.50)
            try:
                run_cmd(["timedatectl", "set-timezone", self.selected_timezone], timeout=15)
            except Exception:
                log_msg("Fallback: manual timezone symlink")
                run_cmd(["ln", "-sf", f"/usr/share/zoneinfo/{self.selected_timezone}", "/etc/localtime"], check=False)
                write_temp_and_move(f"{self.selected_timezone}\n", "/etc/timezone")
                run_cmd(["chown", "root:root", "/etc/timezone"], check=False)
                run_cmd(["chmod", "644", "/etc/timezone"], check=False)

            if "TEST_MODE" in os.environ:
                log_msg("[TEST_MODE] Skipping user creation.")
            else:
                # ── Lock live user to prevent login ───────────────
                log_msg(f"Locking live user account...")
                run_cmd(["usermod", "-L", "-s", "/usr/sbin/nologin", "live"], check=False)

                # ── Create or configure real user ─────────────────
                user_home = f"/home/{username}"
                # Some groups are distro/package specific (plugdev exists on
                # Debian but not Arch; docker only if docker is installed), so
                # only add secondary groups that actually exist.
                desired_groups = ["sudo", "wheel", "audio", "video", "input", "plugdev", "docker"]
                existing_groups = get_existing_groups()
                extra_groups = ",".join(g for g in desired_groups if g in existing_groups)

                user_check = subprocess.run(["id", username], capture_output=True, text=True)
                if user_check.returncode == 0:
                    log_msg(f"User '{username}' was pre-created during biometric setup, updating profile and groups...")
                    if extra_groups:
                        run_cmd(["usermod", "-aG", extra_groups, username], check=False)
                    run_cmd(["usermod", "-s", "/bin/bash", "-c", fullname, username], check=False)
                    os.makedirs(user_home, exist_ok=True)
                    run_cmd(["chown", "-R", f"{username}:{username}", user_home], check=False)
                else:
                    log_msg(f"Creating user '{username}' via useradd...")
                    u_cmd = ["useradd", "-m", "-d", user_home, "-s", "/bin/bash", "-c", fullname]
                    if extra_groups:
                        u_cmd.extend(["-G", extra_groups])
                    u_cmd.append(username)
                    u_res = run_cmd(u_cmd, check=False)
                    if u_res.returncode == 9:
                        log_msg(f"User '{username}' already exists; updating user configuration...")
                        if extra_groups:
                            run_cmd(["usermod", "-aG", extra_groups, username], check=False)
                        run_cmd(["usermod", "-s", "/bin/bash", "-c", fullname, username], check=False)
                        os.makedirs(user_home, exist_ok=True)
                        run_cmd(["chown", "-R", f"{username}:{username}", user_home], check=False)
                    elif u_res.returncode != 0:
                        raise Exception(f"useradd failed with code {u_res.returncode}: {u_res.stderr}")

                # Verify user was created in /etc/passwd
                res = run_cmd(["grep", f"^{username}:", "/etc/passwd"])
                if f"{username}:" not in res.stdout:
                    raise Exception(f"User '{username}' not found in /etc/passwd after useradd")

                # Verify home directory exists
                if not os.path.isdir(user_home):
                    raise Exception(f"Home directory {user_home} does not exist after useradd")

                # ── Grant sudo to the new user ─────────────────────
                # Debian's sudoers grants %sudo, but Arch's Pulsar sudoers
                # does not grant %wheel or %sudo, so we also drop a sudoers
                # rule for the user. Both distros include /etc/sudoers.d.
                sudoers_user_file = f"/etc/sudoers.d/pulsaros-user-{username}"
                write_temp_and_move(f"{username} ALL=(ALL:ALL) ALL\n", sudoers_user_file)
                run_cmd(["chown", "root:root", sudoers_user_file])
                run_cmd(["chmod", "0440", sudoers_user_file])
                log_msg(f"Granted sudo to '{username}' via {sudoers_user_file}")

                # Allow passwordless execution of the post-login cleanup script for the live user
                try:
                    cleanup_sudoers = "/etc/sudoers.d/pulsar-cleanup-live"
                    write_temp_and_move("ALL ALL=(ALL) NOPASSWD: /usr/libexec/pulsar-cleanup-live.sh\n", cleanup_sudoers)
                    run_cmd(["chown", "root:root", cleanup_sudoers])
                    run_cmd(["chmod", "0440", cleanup_sudoers])
                except Exception as ex_cs:
                    log_msg(f"Notice: creating cleanup sudoers: {ex_cs}")

                log_msg(f"User '{username}' verified in /etc/passwd, home={user_home}")

                # ── Update /etc/hosts ─────────────────────────────
                try:
                    with open("/etc/hosts", "r") as f:
                        hosts = f.read()
                    if "pulsaros" not in hosts:
                        lines = hosts.splitlines()
                        new_lines = []
                        for line in lines:
                            if line.startswith("127.0.0.1"):
                                new_lines.append(line + " pulsaros")
                            else:
                                new_lines.append(line)
                        write_temp_and_move("\n".join(new_lines) + "\n", "/etc/hosts")
                        log_msg("Updated /etc/hosts with 'pulsaros' alias")
                except Exception as e:
                    log_msg(f"Warning: Failed to update /etc/hosts: {e}")

                # ── Initialize XDG user directories & Desktop ─────
                try:
                    run_cmd(["sudo", "-u", username, "xdg-user-dirs-update", "--force"], check=False)
                    user_desktop = os.path.join(user_home, "Desktop")
                    os.makedirs(user_desktop, exist_ok=True)

                    dirs_conf = os.path.join(user_home, ".config", "user-dirs.dirs")
                    if os.path.isfile(dirs_conf):
                        with open(dirs_conf) as f_ud:
                            for ud_line in f_ud:
                                if ud_line.startswith("XDG_DESKTOP_DIR="):
                                    loc_name = ud_line.split("=")[1].strip().strip('"').replace("$HOME/", "")
                                    if loc_name and loc_name != "Desktop":
                                        loc_desktop = os.path.join(user_home, loc_name)
                                        os.makedirs(loc_desktop, exist_ok=True)
                                        if not os.path.islink(user_desktop):
                                            for itm in os.listdir(user_desktop):
                                                src_i = os.path.join(user_desktop, itm)
                                                dst_i = os.path.join(loc_desktop, itm)
                                                if not os.path.exists(dst_i):
                                                    shutil.move(src_i, dst_i)
                                            shutil.rmtree(user_desktop, ignore_errors=True)
                                            os.symlink(loc_desktop, user_desktop)
                                        user_desktop = loc_desktop
                                    break

                    # Clean up any installer shortcuts from the installed user's desktop
                    inst_desktop = os.path.join(user_desktop, "pulsaros-recovery.desktop")
                    if os.path.exists(inst_desktop):
                        try:
                            os.remove(inst_desktop)
                        except Exception:
                            pass

                    run_cmd(["chown", "-R", f"{username}:{username}", user_home], check=False)
                    log_msg(f"Initialized user directories and desktop at {user_desktop}")
                except Exception as ex_dirs:
                    log_msg(f"Notice: xdg user directories setup: {ex_dirs}")

                # ── Set passwords ─────────────────────────────────
                log_msg("Configuring user and system passwords...", fraction=0.75)
                try:
                    res = subprocess.run(
                        ["chpasswd"],
                        input=f"{username}:{password}\n",
                        capture_output=True, text=True,
                        timeout=15
                    )
                    if res.returncode != 0:
                        raise Exception(f"Failed to set user password: {res.stderr}")
                    log_msg("User password set successfully")
                except subprocess.TimeoutExpired:
                    log_msg("Warning: chpasswd for user timed out after 15s")

                try:
                    res = subprocess.run(
                        ["chpasswd"],
                        input=f"root:{password}\n",
                        capture_output=True, text=True,
                        timeout=15
                    )
                    if res.returncode != 0:
                        raise Exception(f"Failed to set root password: {res.stderr}")
                    log_msg("Root password set successfully")
                except subprocess.TimeoutExpired:
                    log_msg("Warning: chpasswd for root timed out after 15s")

                # ── Avatar ────────────────────────────────────────
                as_icon_dest = ""
                if self.selected_avatar_path and os.path.exists(self.selected_avatar_path):
                    if os.path.isdir(user_home):
                        face_dest = os.path.join(user_home, ".face")
                        run_cmd(["cp", self.selected_avatar_path, face_dest])
                        run_cmd(["chown", f"{username}:{username}", face_dest])

                    as_icons_dir = "/var/lib/AccountsService/icons"
                    run_cmd(["mkdir", "-p", as_icons_dir])
                    as_icon_dest = os.path.join(as_icons_dir, username)
                    run_cmd(["cp", self.selected_avatar_path, as_icon_dest])
                    run_cmd(["chown", "root:root", as_icon_dest])

                # ── AccountsService ───────────────────────────────
                log_msg("Configuring AccountsService & user session...", fraction=0.85)
                as_user_file = f"/var/lib/AccountsService/users/{username}"
                as_content = (
                    f"[User]\n"
                    f"Language={self.selected_language}\n"
                    f"Session=gnome\n"
                    f"XSession=gnome\n"
                    f"SystemAccount=false\n"
                )
                if as_icon_dest:
                    as_content += f"Icon={as_icon_dest}\n"

                run_cmd(["mkdir", "-p", "/var/lib/AccountsService/users"])
                write_temp_and_move(as_content, as_user_file)
                run_cmd(["chown", "root:root", as_user_file])
                run_cmd(["chmod", "600", as_user_file])
                log_msg(f"AccountsService config written to {as_user_file}")

                # Restart accounts-daemon so it picks up the new user
                res = run_cmd(["systemctl", "restart", "--no-block", "accounts-daemon.service"], check=False, timeout=10)
                if res.returncode != 0:
                    log_msg("accounts-daemon.service not available, trying accounts-daemon")
                    run_cmd(["systemctl", "restart", "--no-block", "accounts-daemon"], check=False, timeout=10)

                import shlex
                batched_dbus_cmds = []

                # ── GNOME keymap for the new user ─────────────────
                sources_val = f"[('xkb', '{self.selected_keymap}')]"
                batched_dbus_cmds.append(
                    f"gsettings set org.gnome.desktop.input-sources sources {shlex.quote(sources_val)}"
                )

                # ── macOS keybindings + spotlight for the new user ──
                mac_user_settings = [
                    ("org.gnome.desktop.input-sources", "xkb-options",
                     "['ctrl:swap_lwin_lctl', 'ctrl:swap_rwin_rctl']"),
                    ("org.gnome.mutter", "overlay-key", "'Super_R'"),
                    ("org.gnome.desktop.wm.keybindings", "minimize", "['<Primary>m']"),
                    ("org.gnome.desktop.wm.keybindings", "show-desktop", "['<Primary>d']"),
                    ("org.gnome.desktop.wm.keybindings", "switch-applications", "['<Primary>Tab']"),
                    ("org.gnome.desktop.wm.keybindings", "switch-applications-backward", "['<Primary><Shift>Tab']"),
                    ("org.gnome.desktop.wm.keybindings", "switch-group", "['<Primary>grave']"),
                    ("org.gnome.desktop.wm.keybindings", "switch-group-backward", "['<Primary><Shift>grave']"),
                    ("org.gnome.mutter.keybindings", "toggle-tiled-left", "[]"),
                    ("org.gnome.mutter.keybindings", "toggle-tiled-right", "[]"),
                    ("org.gnome.desktop.wm.keybindings", "switch-to-workspace-left", "['<Super>Left']"),
                    ("org.gnome.desktop.wm.keybindings", "switch-to-workspace-right", "['<Super>Right']"),
                    ("org.gnome.shell.keybindings", "toggle-overview", "['<Super>s', '<Control>Up', '<Super>Up', '<Control><Alt>Up', '<Super><Alt>Up']"),
                    ("org.gnome.shell.keybindings", "toggle-application-view", "['<Super>a']"),
                    ("org.gnome.shell.keybindings", "shift-overview-up", "@as []"),
                    ("org.gnome.shell.keybindings", "shift-overview-down", "@as []"),
                    ("org.gnome.shell.keybindings", "toggle-message-tray", "[]"),
                    ("org.gnome.shell.keybindings", "screenshot", "['<Primary><Shift>numbersign']"),
                    ("org.gnome.shell.keybindings", "show-screenshot-ui", "['Print', '<Shift><Control>dollar', '<Shift><Super>4', '<Shift><Super>5']"),
                    ("org.gnome.shell.keybindings", "screenshot-window", "['<Shift><Control>percent']"),
                    ("org.gnome.settings-daemon.plugins.media-keys", "screensaver", "['<Super>l', '<Control>l']"),
                    ("org.gnome.settings-daemon.plugins.media-keys", "custom-keybindings",
                     "['/org/gnome/settings-daemon/plugins/media-keys/custom-keybindings/custom0/', '/org/gnome/settings-daemon/plugins/media-keys/custom-keybindings/custom1/']"),
                ]
                for schema, key, value in mac_user_settings:
                    batched_dbus_cmds.append(f"gsettings set {shlex.quote(schema)} {shlex.quote(key)} {shlex.quote(value)}")

                spotlight_path_ctrl = "/org/gnome/settings-daemon/plugins/media-keys/custom-keybindings/custom0/"
                for key, value in [
                    ("name", "'Spotlight'"),
                    ("command", "'pulsaros-spotlight'"),
                    ("binding", "'<Ctrl>space'"),
                ]:
                    batched_dbus_cmds.append(
                        f"gsettings set {shlex.quote('org.gnome.settings-daemon.plugins.media-keys.custom-keybinding:' + spotlight_path_ctrl)} {shlex.quote(key)} {shlex.quote(value)}"
                    )

                spotlight_path_super = "/org/gnome/settings-daemon/plugins/media-keys/custom-keybindings/custom1/"
                for key, value in [
                    ("name", "'Spotlight'"),
                    ("command", "'pulsaros-spotlight'"),
                    ("binding", "'<Super>space'"),
                ]:
                    batched_dbus_cmds.append(
                        f"gsettings set {shlex.quote('org.gnome.settings-daemon.plugins.media-keys.custom-keybinding:' + spotlight_path_super)} {shlex.quote(key)} {shlex.quote(value)}"
                    )

                # ── Apply chosen appearance theme for user ───────
                log_msg("Applying theme and desktop settings...", fraction=0.95)
                is_dark = (getattr(self, 'selected_theme', 'dark') in ['dark', 'liquid_glass'])
                is_liquid_glass = (getattr(self, 'selected_theme', 'dark') == 'liquid_glass')
                theme_scheme = "'prefer-dark'" if is_dark else "'prefer-light'"
                gtk_theme_name = "'MacTahoe-Dark'" if is_dark else "'MacTahoe-Light'"
                icon_theme_name = "'MacTahoe-blue-dark'" if is_dark else "'MacTahoe-blue-light'"
                shell_theme_name = "'MacTahoe-Dark'" if is_dark else "'MacTahoe-Light'"

                theme_settings = [
                    ("org.gnome.desktop.interface", "color-scheme", theme_scheme),
                    ("org.gnome.desktop.interface", "gtk-theme", gtk_theme_name),
                    ("org.gnome.desktop.interface", "icon-theme", icon_theme_name),
                    ("org.gnome.shell.extensions.user-theme", "name", shell_theme_name),
                    ("org.gnome.desktop.wm.preferences", "theme", gtk_theme_name),
                    ("org.gnome.desktop.wm.preferences", "button-layout", "'close,minimize,maximize:'"),
                ]
                for schema, key, value in theme_settings:
                    batched_dbus_cmds.append(f"gsettings set {shlex.quote(schema)} {shlex.quote(key)} {shlex.quote(value)}")

                if is_liquid_glass:
                    batched_dbus_cmds.append("gnome-extensions enable liquid-glass@thinkingcoding1231.gmail.com")
                    batched_dbus_cmds.append("gnome-extensions disable blur-my-shell@aunetx")
                    for bms_schema, bms_key, bms_val in [
                        ("org.gnome.shell.extensions.blur-my-shell.applications", "blur", "false"),
                        ("org.gnome.shell.extensions.blur-my-shell.overview", "blur", "false"),
                        ("org.gnome.shell.extensions.blur-my-shell.dash-to-dock", "blur", "false"),
                        ("org.gnome.shell.extensions.blur-my-shell.popup", "blur", "false"),
                        ("org.gnome.shell.extensions.blur-my-shell.panel", "blur", "false"),
                    ]:
                        batched_dbus_cmds.append(f"gsettings set {shlex.quote(bms_schema)} {shlex.quote(bms_key)} {shlex.quote(bms_val)}")
                    for d2d_key, d2d_val in [
                        ("apply-custom-theme", "true"),
                        ("transparency-mode", "'FIXED'"),
                        ("background-opacity", "0.0"),
                        ("customize-alphas", "false"),
                        ("custom-theme-shrink", "true"),
                        ("height-fraction", "0.9"),
                    ]:
                        batched_dbus_cmds.append(f"gsettings set org.gnome.shell.extensions.dash-to-dock {shlex.quote(d2d_key)} {shlex.quote(d2d_val)}")
                    lg_dconf = (
                        "dconf write /org/gnome/shell/extensions/liquid-glass/enable-dock-glass 'true' ; "
                        "dconf write /org/gnome/shell/extensions/liquid-glass/dock-corner-radius '16.0' ; "
                        "dconf write /org/gnome/shell/extensions/liquid-glass/dock-glass-expand '3' ; "
                        "dconf write /org/gnome/shell/extensions/liquid-glass/dock-tint-color \"'#000000'\" ; "
                        "dconf write /org/gnome/shell/extensions/liquid-glass/enable-application-glass 'true' ; "
                        "dconf write /org/gnome/shell/extensions/liquid-glass/application-glass-all-windows 'true' ; "
                        "dconf write /org/gnome/shell/extensions/liquid-glass/application-content-opacity '1.0' ; "
                        "dconf write /org/gnome/shell/extensions/liquid-glass/enable-menu-glass 'true' ; "
                        "dconf write /org/gnome/shell/extensions/liquid-glass/enable-notification-glass 'true' ; "
                        "dconf write /org/gnome/shell/extensions/liquid-glass/enable-osd-glass 'true' ; "
                        "dconf write /org/gnome/shell/extensions/liquid-glass/enable-quick-settings-glass 'true' ; "
                        "dconf write /org/gnome/shell/extensions/liquid-glass/menu-corner-radius '14.0' ; "
                        "dconf write /org/gnome/shell/extensions/liquid-glass/menu-glass-expand '4' ; "
                        "dconf write /org/gnome/shell/extensions/liquid-glass/panel-menu-corner-radius '14.0' ; "
                        "dconf write /org/gnome/shell/extensions/liquid-glass/panel-menu-glass-expand '4' ; "
                        "dconf write /org/gnome/shell/extensions/liquid-glass/desktop-menu-corner-radius '14.0' ; "
                        "dconf write /org/gnome/shell/extensions/liquid-glass/notification-corner-radius '16.0' ; "
                        "dconf write /org/gnome/shell/extensions/liquid-glass/osd-corner-radius '16.0' ; "
                        "dconf write /org/gnome/shell/extensions/liquid-glass/quick-settings-corner-radius '18.0' ; "
                        "dconf write /org/gnome/shell/extensions/liquid-glass/glass-chroma-strength '0.0' ; "
                        "dconf write /org/gnome/shell/extensions/liquid-glass/glass-displacement-scale '188.37209302325581' ; "
                        "dconf write /org/gnome/shell/extensions/liquid-glass/glass-edge-smoothing '0.0' ; "
                        "dconf write /org/gnome/shell/extensions/liquid-glass/glass-ior '2.0175438596491229' ; "
                        "dconf write /org/gnome/shell/extensions/liquid-glass/glass-max-z '16.981132075471699' ; "
                        "dconf write /org/gnome/shell/extensions/liquid-glass/glass-profile-shape-n '20.0' ; "
                        "dconf write /org/gnome/shell/extensions/liquid-glass/glass-rim-width '4.8' ; "
                        "dconf write /org/gnome/shell/extensions/liquid-glass/glass-specular-intensity '0.0' ; "
                        "dconf write /org/gnome/shell/extensions/liquid-glass/menu-tint-color \"'#000000'\" ; "
                        "dconf write /org/gnome/shell/extensions/liquid-glass/notification-tint-color \"'#000000'\" ; "
                        "dconf write /org/gnome/shell/extensions/liquid-glass/osd-tint-color \"'#000000'\" ; "
                        "dconf write /org/gnome/shell/extensions/liquid-glass/output-logs 'false'"
                    )
                    batched_dbus_cmds.append(lg_dconf)
                else:
                    batched_dbus_cmds.append("gnome-extensions disable liquid-glass@thinkingcoding1231.gmail.com")
                    batched_dbus_cmds.append("gnome-extensions enable blur-my-shell@aunetx")
                    # Persist disabled-extensions & enabled-extensions explicitly so
                    # pulsaros-reconcile-extensions does NOT re-enable liquid-glass on first login.
                    batched_dbus_cmds.append(
                        "gsettings set org.gnome.shell disabled-extensions \"['liquid-glass@thinkingcoding1231.gmail.com']\""
                    )
                    batched_dbus_cmds.append(
                        "gsettings set org.gnome.shell enabled-extensions \"['user-theme@gnome-shell-extensions.gcampax.github.com', 'pulsar-dock@inled.es', 'compiz-alike-magic-lamp-effect@hermes83.github.com', 'pulsaros-ui-tweaks@inled.es', 'pulsaros-global-menu@inled.es', 'notchnux@adityasah.programs', 'pulsaros-spotlight-launcher@inled.es', 'pulsar-circle-to-search@inled.es', 'pulsaros-focus@inled.es', 'pulsaros-idle-guard@inled.es', 'appindicatorsupport@rgcjonas.gmail.com', 'wiggle@mechtifs', 'no-overview@fthx', 'macos-control-centre-lg@pulsar.local', 'macos-notification-center@pulsar.local', 'blur-my-shell@aunetx', 'pulsar-menu-bar@inled.es', 'flydrop@pulsaros.org', 'pulsar-desktop-icons@inled.es', 'pulsar-trafficlights@local', 'mission-control-overview@pulsar.local']\""
                    )
                    for bms_schema, bms_key, bms_val in [
                        ("org.gnome.shell.extensions.blur-my-shell.applications", "blur", "true"),
                        ("org.gnome.shell.extensions.blur-my-shell.applications", "enable-all", "true"),
                        ("org.gnome.shell.extensions.blur-my-shell.applications", "dynamic-opacity", "false"),
                        ("org.gnome.shell.extensions.blur-my-shell.applications", "opacity", "255"),
                        ("org.gnome.shell.extensions.blur-my-shell.applications", "sigma", "23"),
                        ("org.gnome.shell.extensions.blur-my-shell.applications", "corner-radius", "18"),
                        ("org.gnome.shell.extensions.blur-my-shell.applications", "pipeline", "'pipeline_default_rounded'"),
                        ("org.gnome.shell.extensions.blur-my-shell.overview", "blur", "true"),
                        ("org.gnome.shell.extensions.blur-my-shell.dash-to-dock", "blur", "true"),
                        ("org.gnome.shell.extensions.blur-my-shell.dash-to-dock", "override-background", "true"),
                        ("org.gnome.shell.extensions.blur-my-shell.dash-to-dock", "style-dash-to-dock", "2"),
                        ("org.gnome.shell.extensions.blur-my-shell.dash-to-dock", "sigma", "30"),
                        ("org.gnome.shell.extensions.blur-my-shell.dash-to-dock", "brightness", "0.64"),
                        ("org.gnome.shell.extensions.blur-my-shell.dash-to-dock", "pipeline", "'pipeline_default_rounded'"),
                        ("org.gnome.shell.extensions.blur-my-shell.dash-to-dock", "static-blur", "true"),
                        ("org.gnome.shell.extensions.blur-my-shell.popup", "blur", "true"),
                        ("org.gnome.shell.extensions.blur-my-shell.panel", "blur", "false"),
                    ]:
                        batched_dbus_cmds.append(f"gsettings set {shlex.quote(bms_schema)} {shlex.quote(bms_key)} {shlex.quote(bms_val)}")
                    for d2d_key, d2d_val in [
                        ("apply-custom-theme", "false"),
                        ("transparency-mode", "'FIXED'"),
                        ("background-opacity", "0.15"),
                        ("custom-theme-shrink", "true"),
                        ("customize-alphas", "false"),
                    ]:
                        batched_dbus_cmds.append(f"gsettings set org.gnome.shell.extensions.dash-to-dock {shlex.quote(d2d_key)} {shlex.quote(d2d_val)}")

                try:
                    os.makedirs("/etc/pulsaros", exist_ok=True)
                    with open("/etc/pulsaros/ootb-effect-mode", "w") as ef:
                        ef.write("liquid_glass\n" if is_liquid_glass else "blur\n")
                except Exception:
                    pass

                batched_dbus_cmds.append("sync; sleep 0.5")
                run_cmd([
                    "sudo", "-u", username, "env",
                    f"HOME=/home/{username}",
                    f"XDG_CONFIG_HOME=/home/{username}/.config",
                    f"XDG_DATA_HOME=/home/{username}/.local/share",
                    "dbus-run-session", "bash", "-c", " ; ".join(batched_dbus_cmds)
                ], check=False)

                # Physically copy correct theme files to the newly created user's .config
                user_home = f"/home/{username}"
                user_gtk4 = f"{user_home}/.config/gtk-4.0"
                user_gtk3 = f"{user_home}/.config/gtk-3.0"
                os.makedirs(user_gtk4, exist_ok=True)
                os.makedirs(user_gtk3, exist_ok=True)

                raw_theme = "MacTahoe-Dark" if is_dark else "MacTahoe-Light"
                raw_icon = "MacTahoe-blue-dark" if is_dark else "MacTahoe-blue-light"

                # 1. GTK4 / Libadwaita
                if os.path.isdir(f"/usr/share/themes/{raw_theme}/gtk-4.0"):
                    run_cmd(["cp", "-rf", f"/usr/share/themes/{raw_theme}/gtk-4.0/.", user_gtk4], check=False)
                    if not is_dark and os.path.isfile(f"{user_gtk4}/gtk.css"):
                        run_cmd(["cp", "-f", f"{user_gtk4}/gtk.css", f"{user_gtk4}/gtk-dark.css"], check=False)

                # 2. GTK3
                if os.path.isdir(f"/usr/share/themes/{raw_theme}/gtk-3.0"):
                    if is_dark and os.path.isfile(f"/usr/share/themes/{raw_theme}/gtk-3.0/gtk-dark.css"):
                        run_cmd(["cp", "-rf", f"/usr/share/themes/{raw_theme}/gtk-3.0/gtk-dark.css", f"{user_gtk3}/gtk.css"], check=False)
                    else:
                        run_cmd(["cp", "-rf", f"/usr/share/themes/{raw_theme}/gtk-3.0/gtk.css", f"{user_gtk3}/gtk.css"], check=False)
                    if os.path.isdir(f"/usr/share/themes/{raw_theme}/gtk-3.0/windows-assets"):
                        run_cmd(["ln", "-sfn", f"/usr/share/themes/{raw_theme}/gtk-3.0/windows-assets", f"{user_gtk3}/windows-assets"], check=False)

                # 3. settings.ini
                settings_data = f"[Settings]\ngtk-theme-name={raw_theme}\ngtk-icon-theme-name={raw_icon}\ngtk-application-prefer-dark-theme={1 if is_dark else 0}\ngtk-decoration-layout=close,minimize,maximize:\n"
                for ini_f in [f"{user_gtk3}/settings.ini", f"{user_gtk4}/settings.ini"]:
                    try:
                        with open(ini_f, "w") as f_ini:
                            f_ini.write(settings_data)
                    except Exception:
                        pass

                run_cmd(["chown", "-R", f"{username}:{username}", f"{user_home}/.config"], check=False)

                # ── Presence Detection Configuration ─────────────
                presence_enabled = getattr(self, "selected_presence_enabled", False)
                presence_timeout = getattr(self, "selected_presence_timeout", 30)
                user_presence_cfg = {
                    "enabled": presence_enabled,
                    "timeout_seconds": presence_timeout,
                    "idle_threshold_seconds": 15
                }
                user_cfg_dir = f"{user_home}/.config/pulsaros"
                os.makedirs(user_cfg_dir, exist_ok=True)
                try:
                    with open(f"{user_cfg_dir}/presence.json", "w") as f_pres:
                        json.dump(user_presence_cfg, f_pres, indent=2)
                    with open("/etc/pulsaros/presence.json", "w") as f_pres_sys:
                        json.dump(user_presence_cfg, f_pres_sys, indent=2)
                    run_cmd(["chown", "-R", f"{username}:{username}", user_cfg_dir], check=False)
                    log_msg(f"Presence config saved: enabled={presence_enabled}, timeout={presence_timeout}s")
                except Exception as ex_p:
                    log_msg(f"Notice: presence config write error: {ex_p}")

            log_msg("Pulsar OS setup completed successfully!", fraction=1.0)
            GLib.idle_add(self.on_setup_completed)

        except Exception as err:
            GLib.idle_add(self.on_setup_failed, str(err))

    def on_setup_completed(self):
        if hasattr(self, 'progress_spinner') and self.progress_spinner:
            self.progress_spinner.stop()
        if hasattr(self, 'progress_bar') and self.progress_bar:
            self.progress_bar.set_fraction(1.0)
        if hasattr(self, 'progress_label') and self.progress_label:
            self.progress_label.set_text("Configuration complete!")
        self.load_log_to_view()
        self.stack.set_visible_child_name("finished")
        self.btn_next.set_visible(False)
        self.btn_back.set_visible(False)
        self.btn_header_back.set_visible(False)
        self.preselect_defaults()

    def on_setup_failed(self, error_message):
        if hasattr(self, 'progress_spinner') and self.progress_spinner:
            self.progress_spinner.stop()
        if hasattr(self, 'progress_label') and self.progress_label:
            self.progress_label.set_text(f"Error: {error_message}")
        self.show_error(error_message)
        self.stack.set_visible_child_name("account")
        self.set_next_button_arrow()
        self.btn_next.set_visible(True)
        self.btn_next.set_sensitive(True)
        self.btn_back.set_visible(True)
        self.btn_header_back.set_visible(True)

    def run_final_cleanup(self, reboot=True):
        try:
            if "TEST_MODE" in os.environ:
                print(f"[TEST_MODE] Simulating final system cleanup (reboot={reboot})...")
                self.close()
                sys.exit(0)
            else:
                username = getattr(self, "saved_username", None) or self.username_entry.get_text().strip()
                if not username:
                    try:
                        out = subprocess.check_output(
                            ["awk", "-F:", "$3 >= 1000 && $3 != 65534 && $1 != \"live\" {print $1; exit}", "/etc/passwd"],
                            universal_newlines=True
                        ).strip()
                        if out:
                            username = out
                    except Exception:
                        username = "pulsar"

                log_path = "/tmp/pulsar-ootb.log"

                def log_msg(msg):
                    try:
                        with open(log_path, "a") as log:
                            log.write(f"{msg}\n")
                    except Exception:
                        pass

                # 1. Configure SDDM autologin for the new real user
                os.makedirs("/etc/sddm.conf.d", exist_ok=True)
                with open("/etc/sddm.conf.d/autologin.conf", "w") as f:
                    f.write(f"[Autologin]\nUser={username}\nSession=gnome.desktop\nRelogin=false\n")
                os.chmod("/etc/sddm.conf.d/autologin.conf", 0o644)
                log_msg(f"SDDM autologin configured for '{username}'")

                # 2. Update SDDM state so the greeter also defaults to the new user
                try:
                    os.makedirs("/var/lib/sddm", exist_ok=True)
                    with open("/var/lib/sddm/state.conf", "w") as sf:
                        sf.write(f"[Last]\nSession=/usr/share/wayland-sessions/gnome.desktop\nUser={username}\n")
                    subprocess.run(["chown", "-R", "sddm:sddm", "/var/lib/sddm"], check=False)
                except Exception as ex_sddm_st:
                    log_msg(f"Notice writing sddm state: {ex_sddm_st}")

                # 3. Delete OOTB witness file
                if os.path.exists("/etc/pulsar-need-setup"):
                    try:
                        os.remove("/etc/pulsar-need-setup")
                        log_msg("Removed /etc/pulsar-need-setup")
                    except Exception:
                        pass

                # 4. Create cleanup sentinel and one-time autologin flag for first boot of created user
                try:
                    with open("/etc/pulsar-need-cleanup", "w") as f:
                        f.write(username)
                    with open("/etc/pulsar-autologin-once", "w") as f:
                        f.write(username)
                    log_msg("Created /etc/pulsar-need-cleanup and /etc/pulsar-autologin-once")
                except Exception as ex_sc:
                    log_msg(f"Notice creating cleanup sentinel: {ex_sc}")

                # 5. Disable pulsar-ootb service (no longer needed)
                subprocess.run(
                    ["sudo", "systemctl", "disable", "pulsar-ootb.service"],
                    capture_output=True, check=False
                )
                log_msg("Disabled pulsar-ootb.service")

                # 6. Flush filesystem writes and reboot immediately if requested
                try:
                    os.sync()
                except Exception:
                    pass
                if reboot:
                    log_msg("Rebooting system now as requested by user...")
                    try:
                        subprocess.run(["sudo", "systemctl", "reboot"], capture_output=True)
                    except Exception:
                        pass
                    try:
                        subprocess.run(["systemctl", "reboot"], capture_output=True)
                    except Exception:
                        pass
                    self.close()
                    sys.exit(0)

                # Restart SDDM so it immediately autologs into the new user session
                log_msg("Restarting display manager to enter user session...")
                res = subprocess.run(
                    ["sudo", "systemctl", "restart", "sddm"],
                    capture_output=True, text=True
                )
                if res.returncode != 0:
                    subprocess.run(["sudo", "systemctl", "restart", "display-manager"], capture_output=True)

                self.close()
                sys.exit(0)
        except Exception as e:
            with open("/tmp/pulsar-ootb.log", "a") as log:
                log.write(f"Exception during final cleanup: {e}\n")
            self.show_error(f"Error during cleanup:\n{e}")
        except Exception as e:
            with open("/tmp/pulsar-ootb.log", "a") as log:
                log.write(f"Exception during final cleanup: {e}\n")
            self.show_error(f"Error during cleanup:\n{e}")


class OOTBApp(Adw.Application):
    def __init__(self):
        app_flags = Gio.ApplicationFlags.NON_UNIQUE if "TEST_MODE" in os.environ else Gio.ApplicationFlags.FLAGS_NONE
        app_id = f"es.inled.pulsaros.welcome_ootb.test_{os.getpid()}" if "TEST_MODE" in os.environ else "es.inled.pulsaros.welcome_ootb"
        super().__init__(
            application_id=app_id,
            flags=app_flags
        )

    def do_activate(self):
        try:
            win = OOTBWindow(self)
            win.present()
        except Exception as e:
            import traceback
            # Print full error to stderr so it's visible in console
            traceback.print_exc()
            print(f"FATAL: Failed to start Pulsar OS Setup Assistant:\n{e}", file=sys.stderr)
            # Create a minimal window to anchor the error dialog
            win = Adw.ApplicationWindow(application=self)
            win.set_default_size(480, 240)
            win.present()
            
            dialog = Adw.MessageDialog(
                transient_for=win,
                heading="Initialization Error",
                body=f"Failed to start Pulsar OS Setup Assistant:\n\n{e}\n\nThis setup cannot continue."
            )
            dialog.add_response("exit", "Exit")
            dialog.set_default_response("exit")
            
            def on_response(d, response_id):
                d.destroy()
                win.destroy()
                sys.exit(1)
                
            dialog.connect("response", on_response)
            dialog.present()


if __name__ == "__main__":
    # Strip our custom flags from sys.argv before passing to GTK Application
    # so it doesn't reject them as unknown options
    sys.argv = [a for a in sys.argv if a not in ("--force", "--test")]
    app = OOTBApp()
    sys.exit(app.run(sys.argv))
