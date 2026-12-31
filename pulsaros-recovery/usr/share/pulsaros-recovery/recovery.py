#!/usr/bin/env python3
# -*- coding: utf-8 -*-
# ==============================================================================
# Pulsar OS - Recovery Utility Screen (GTK4 & Libadwaita macOS Sonoma Style)
# ==============================================================================

import sys
import os
import subprocess
import threading
import time
import re
import datetime
import glob
import shutil
import json
import gi

os.environ["PATH"] = "/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin:" + os.environ.get("PATH", "")

# Ensure reliable rendering across all environments (Debian, Arch, VMs, live sessions):
# When running under X11 in minimal WMs (Fluxbox/Openbox) or via sudo, Mesa OpenGL/NGL
# fails to attach to user X11 SHM ("MESA: error: Failed to attach to x11 shm"), causing
# GTK4 windows to render transparent or black. Forcing Cairo ensures pixel-perfect,
# rock-solid rendering without requiring composite managers or GPU hardware acceleration.
if "GSK_RENDERER" not in os.environ:
    os.environ["GSK_RENDERER"] = "cairo"

# If running as root, clean up mismatched XDG_RUNTIME_DIR from the invoking user
# to prevent D-Bus session bus authentication rejections ("The connection is closed").
if os.getuid() == 0 and "XDG_RUNTIME_DIR" in os.environ:
    try:
        if os.stat(os.environ["XDG_RUNTIME_DIR"]).st_uid != 0:
            del os.environ["XDG_RUNTIME_DIR"]
    except Exception:
        del os.environ["XDG_RUNTIME_DIR"]

gi.require_version('Gtk', '4.0')
gi.require_version('Adw', '1')
gi.require_version('GdkPixbuf', '2.0')

from gi.repository import Gtk, Gdk, GLib, Adw, Gio, GdkPixbuf

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import installer_resize as ir


def _safe_console_print(*args, **kwargs):
    """Print to stdout without ever raising.

    The installer runs for many minutes and its stdout can die at any moment:
    a terminal window closed by the user (EPIPE), a hung-up serial console
    (EIO), a closed journal/stdout pipe... An unguarded print() — specially
    one inside an ``except:`` handler — then raises a SECOND exception that
    escapes the error path and aborts a perfectly good installation (observed
    live: "INSTALLATION FAILED: [Errno 5] Input/output error" right after a
    successful system extraction, caused by exactly this). Every print in the
    install path must go through here so console failures can never kill an
    install.
    """
    try:
        print(*args, **kwargs)
    except Exception:
        pass


# Granular catalogs for extra packages and hardware drivers (in English)
#
# The first block ("required") is the Pulsar OS extras: they are deliberately
# NOT shipped on the live ISO, so pulsaros-recovery always installs them on the
# target disk and their checkboxes are locked on in the selection UI.
EXTRA_PACKAGES_ITEMS = [
    {
        "id": "gnome-apps",
        "name": "GNOME System Applications",
        "desc": "Terminal, Text Editor, System Monitor, Disk Utility, Archive Manager, Partition Editor.",
        "required": True,
        "arch_pkgs": ["gnome-terminal", "gnome-text-editor", "gnome-system-monitor", "gnome-disk-utility", "file-roller", "gparted"],
        "debian_pkgs": ["gnome-terminal", "gnome-text-editor", "gnome-system-monitor", "gnome-disk-utility", "file-roller", "gparted"],
    },
    {
        "id": "gnome-tweaks",
        "name": "GNOME Tweaks",
        "desc": "Advanced desktop customization tool.",
        "required": True,
        "arch_pkgs": ["gnome-tweaks"],
        "debian_pkgs": ["gnome-tweaks"],
    },
    {
        "id": "hidamari",
        "name": "Hidamari (Dynamic Wallpapers)",
        "desc": "Video and animated dynamic wallpaper engine.",
        "required": True,
        "is_flatpak_hidamari": True,
        "arch_pkgs": ["flatpak"],
        "debian_pkgs": ["flatpak"],
    },
    {
        "id": "macos",
        "name": "OS VM (KVM)",
        "desc": "macOS virtual machine creator and installer.",
        "required": True,
        "arch_pkgs": ["pulsaros-reims-vgpu"],
        "debian_pkgs": ["pulsaros-reims-vgpu"],
    },
    {
        "id": "biometrics",
        "name": "Fingerprint & Face login",
        "desc": "Fingerprint and presence authentication.",
        "required": True,
        "arch_pkgs": ["fprintd"],
        "debian_pkgs": ["fprintd"],
    },
    {
        "id": "sayri",
        "name": "Sayri AI Assistant",
        "desc": "Intelligent desktop voice and conversational assistant.",
        "required": True,
        "arch_pkgs": ["sayri"],
        "debian_pkgs": ["sayri"],
    },
    {
        "id": "pulsar-windows",
        "name": "Pulsar Windows (App Support)",
        "desc": "Run Windows applications seamlessly on Pulsar OS.",
        "required": True,
        "is_pulsar_windows": True,
        "arch_pkgs": ["pulsar-windows"],
        "debian_pkgs": ["pulsar-windows"],
    },
    {
        "id": "pulsaros-update",
        "name": "Pulsar OS Update Assistant",
        "desc": "System and software update manager.",
        "required": True,
        "arch_pkgs": ["pulsaros-update"],
        "debian_pkgs": ["pulsaros-update"],
    },
    {
        "id": "pulsaros-recovery",
        "name": "Pulsar OS Recovery & Post-install Options",
        "desc": "Recovery tools and optional post-install settings (not pinned to the dock).",
        "required": True,
        "arch_pkgs": ["pulsaros-recovery"],
        "debian_pkgs": ["pulsaros-recovery"],
    },
    {
        "id": "pulsaros-hblock",
        "name": "hblock (ad & tracker blocking)",
        "desc": "Blocks ads and trackers system-wide via a curated hosts file.",
        "required": True,
        "arch_pkgs": ["pulsaros-hblock"],
        "debian_pkgs": ["pulsaros-hblock"],
    },
    {
        "id": "pulsaros-firewall",
        "name": "Pulsar OS Firewall",
        "desc": "Graphical firewall to control incoming and outgoing connections.",
        "required": True,
        "arch_pkgs": ["pulsaros-firewall"],
        "debian_pkgs": ["pulsaros-firewall"],
    },
    {
        "id": "pulsaros-vpn",
        "name": "Pulsar OS VPN",
        "desc": "Pulsar VPN service and phone bridge daemon.",
        "required": True,
        "arch_pkgs": ["pulsaros-vpn"],
        "debian_pkgs": ["pulsaros-vpn"],
    },
    {
        "id": "pulsaros-cloud",
        "name": "Pulsar OS Cloud",
        "desc": "Cloud sync for your Pulsar OS settings and files.",
        "required": True,
        "arch_pkgs": ["pulsaros-cloud"],
        "debian_pkgs": ["pulsaros-cloud"],
    },
    {
        "id": "pulsaros-flashback-machine",
        "name": "Pulsar OS Flashback Machine",
        "desc": "macOS-style incremental backups and restores.",
        "required": True,
        "arch_pkgs": ["pulsaros-flashback-machine"],
        "debian_pkgs": ["pulsaros-flashback-machine"],
    },
    {
        "id": "pulsaros-flydrop",
        "name": "Pulsar OS Flydrop",
        "desc": "File sharing with nearby devices.",
        "required": True,
        "arch_pkgs": ["pulsaros-flydrop"],
        "debian_pkgs": ["pulsaros-flydrop"],
    },
    {
        "id": "pulsaros-feedback",
        "name": "Pulsar OS Feedback",
        "desc": "Report bugs and attach system logs in one click.",
        "required": True,
        "arch_pkgs": ["pulsaros-feedback"],
        "debian_pkgs": ["pulsaros-feedback"],
    },
    {
        "id": "pulsaros-whatsnew",
        "name": "Pulsar OS What's New",
        "desc": "Release notes and the highlights of each Pulsar OS version.",
        "required": True,
        "arch_pkgs": ["pulsaros-whatsnew"],
        "debian_pkgs": ["pulsaros-whatsnew"],
    },
    {
        "id": "driverman",
        "name": "DriverMan",
        "desc": "Detects and installs the hardware drivers your machine needs.",
        "required": True,
        "arch_pkgs": ["driverman"],
        "debian_pkgs": ["driverman"],
    },
    {
        "id": "onlyoffice",
        "name": "ONLYOFFICE Desktop Editors",
        "desc": "Complete office productivity suite for documents, spreadsheets, and presentations.",
        "arch_pkgs": ["flatpak"],
        "debian_pkgs": ["flatpak"],
        "is_flatpak_onlyoffice": True,
    },
    {
        "id": "vlc",
        "name": "VLC Media Player",
        "desc": "Universal multimedia player and streaming framework for audio and video formats.",
        "arch_pkgs": ["vlc"],
        "debian_pkgs": ["vlc"],
    },
    {
        "id": "totem",
        "name": "Totem (GNOME Videos)",
        "desc": "Official GNOME movie and video player with hardware acceleration support.",
        "arch_pkgs": ["totem"],
        "debian_pkgs": ["totem"],
    },
    {
        "id": "geary",
        "name": "Geary Mail",
        "desc": "Modern desktop email client designed for the GNOME desktop environment.",
        "arch_pkgs": ["geary"],
        "debian_pkgs": ["geary"],
    },
    {
        "id": "gnome-music",
        "name": "GNOME Music",
        "desc": "Music playback application and local audio library organizer.",
        "arch_pkgs": ["gnome-music"],
        "debian_pkgs": ["gnome-music"],
    },
    {
        "id": "gnome-weather",
        "name": "GNOME Weather",
        "desc": "Current weather conditions and multi-day forecasts from world meteorological services.",
        "arch_pkgs": ["gnome-weather"],
        "debian_pkgs": ["gnome-weather"],
    },
    {
        "id": "gnome-clocks",
        "name": "GNOME Clocks",
        "desc": "World clocks, multiple alarms, stopwatch with laps, and timers.",
        "arch_pkgs": ["gnome-clocks"],
        "debian_pkgs": ["gnome-clocks"],
    },
    {
        "id": "gnome-contacts",
        "name": "GNOME Contacts",
        "desc": "Address book application to manage local and cloud address books.",
        "arch_pkgs": ["gnome-contacts"],
        "debian_pkgs": ["gnome-contacts"],
    },
    {
        "id": "papers",
        "name": "Papers (Document Viewer)",
        "desc": "Modern GNOME document and PDF viewer with search and print support.",
        "arch_pkgs": ["papers"],
        "debian_pkgs": [],
    },
    {
        "id": "loupe",
        "name": "Loupe (Image Viewer)",
        "desc": "Fast and responsive GNOME image viewer with gesture zooming.",
        "arch_pkgs": ["loupe"],
        "debian_pkgs": [],
    },
    {
        "id": "xournalpp",
        "name": "Xournal++",
        "desc": "Handwriting notetaking, PDF markup, and stylus drawing application.",
        "arch_pkgs": ["xournalpp"],
        "debian_pkgs": [],
    },
    {
        "id": "gnome-disk-utility",
        "name": "GNOME Disks",
        "desc": "Disk management utility to format, inspect, partition, and benchmark drives.",
        "arch_pkgs": ["gnome-disk-utility"],
        "debian_pkgs": ["gnome-disk-utility"],
    },
    {
        "id": "baobab",
        "name": "Disk Usage Analyzer (Baobab)",
        "desc": "Graphical storage visualizer to find large files and reclaim disk space.",
        "arch_pkgs": ["baobab"],
        "debian_pkgs": ["baobab"],
    },
    {
        "id": "gnome-logs",
        "name": "GNOME System Logs",
        "desc": "Event and diagnostic log viewer for the systemd journal.",
        "arch_pkgs": ["gnome-logs"],
        "debian_pkgs": ["gnome-logs"],
    },
    {
        "id": "cups",
        "name": "CUPS Print Server",
        "desc": "Common Unix Printing System for network and USB printer discovery and printing.",
        "arch_pkgs": ["cups"],
        "debian_pkgs": ["cups"],
        "is_cups": True,
    },
    {
        "id": "virt-manager",
        "name": "Virt-Manager (Virtual Machines)",
        "desc": "Desktop GUI management interface for KVM / QEMU virtual machines.",
        "arch_pkgs": ["virt-manager"],
        "debian_pkgs": ["virt-manager"],
    },
    {
        "id": "qemu-kvm",
        "name": "QEMU & Libvirt Hypervisor",
        "desc": "Kernel-based Virtual Machine (KVM), QEMU emulators, OVMF UEFI, and bridge networking.",
        "arch_pkgs": ["qemu-desktop", "libvirt", "edk2-ovmf", "dnsmasq", "python-requests"],
        "debian_pkgs": ["qemu-system-x86", "qemu-utils", "libvirt-daemon-system", "libvirt-clients", "ovmf", "dnsmasq-base", "bridge-utils", "python3-requests", "dmg2img"],
    },
    {
        "id": "docker",
        "name": "Docker Engine",
        "desc": "Industry standard container runtime and CLI tools for containerized applications.",
        "arch_pkgs": ["docker"],
        "debian_pkgs": ["docker.io"],
    },
    {
        "id": "vim",
        "name": "Vim Text Editor",
        "desc": "Powerful terminal modal text editor with syntax highlighting.",
        "arch_pkgs": ["vim"],
        "debian_pkgs": ["vim"],
    },
    {
        "id": "p7zip",
        "name": "7-Zip Compression Tools",
        "desc": "High-ratio file archiver utility with support for 7z, ZIP, TAR, and RAR files.",
        "arch_pkgs": ["p7zip"],
        "debian_pkgs": ["p7zip-full"],
    },
    {
        "id": "inxi",
        "name": "Inxi Hardware Info",
        "desc": "Full-featured CLI system and hardware information tool.",
        "arch_pkgs": ["inxi"],
        "debian_pkgs": ["inxi"],
    },
    {
        "id": "imagemagick",
        "name": "ImageMagick Utilities",
        "desc": "CLI image conversion, composition, and thumbnail generation toolset.",
        "arch_pkgs": ["imagemagick"],
        "debian_pkgs": ["imagemagick"],
    },
    {
        "id": "gvfs",
        "name": "Network Shares & Cameras (GVFS)",
        "desc": "Samba / Windows SMB file shares, Digital camera MTP / GPhoto backends.",
        "arch_pkgs": ["gvfs-smb", "gvfs-gphoto2"],
        "debian_pkgs": ["gvfs-fuse", "gvfs-backends"],
    },
]

# Pulsar OS extras are mandatory: never installable, always installed.
REQUIRED_EXTRA_IDS = frozenset(i["id"] for i in EXTRA_PACKAGES_ITEMS if i.get("required"))
HAS_REQUIRED_EXTRAS = bool(REQUIRED_EXTRA_IDS)

DRIVER_ITEMS = [
    {
        "id": "broadcom",
        "name": "Broadcom Wireless Drivers (broadcom-wl)",
        "desc": "Proprietary broadcom-wl kernel modules for Apple MacBooks and PC Wi-Fi cards.",
        "arch_pkgs": ["broadcom-wl-dkms", "linux-headers", "dkms"],
        "debian_pkgs": ["broadcom-sta-dkms", "linux-headers-amd64", "dkms"],
    },
    {
        "id": "nvidia",
        "name": "NVIDIA Graphics Drivers & DKMS",
        "desc": "Proprietary NVIDIA graphics driver, DKMS kernel support, and settings panel.",
        "arch_pkgs": ["nvidia-open", "nvidia-settings", "dkms", "linux-headers"],
        "debian_pkgs": ["nvidia-driver", "dkms", "linux-headers-amd64"],
    },
    {
        "id": "linux-firmware",
        "name": "Linux Kernel Hardware Firmware",
        "desc": "Complete official Linux firmware binaries for wireless, Bluetooth, and SoC devices.",
        "arch_pkgs": ["linux-firmware"],
        "debian_pkgs": ["firmware-linux", "firmware-misc-nonfree"],
    },
    {
        "id": "sof-firmware",
        "name": "Intel Sound Open Firmware (SOF)",
        "desc": "DSP audio firmware for modern Intel Core and laptop microphone/speaker arrays.",
        "arch_pkgs": ["sof-firmware"],
        "debian_pkgs": ["firmware-sof-signed"],
    },
    {
        "id": "alsa-firmware",
        "name": "ALSA Audio Hardware Firmware",
        "desc": "Advanced Linux Sound Architecture firmware for dedicated DSP soundcards.",
        "arch_pkgs": ["alsa-firmware"],
        "debian_pkgs": [],
    },
    {
        "id": "open-vm-tools",
        "name": "VMware Guest Integration (open-vm-tools)",
        "desc": "Auto-resize, shared clipboard, and time synchronization for VMware guests.",
        "arch_pkgs": ["open-vm-tools"],
        "debian_pkgs": ["open-vm-tools"],
    },
    {
        "id": "virtualbox-guest",
        "name": "VirtualBox Guest Utilities",
        "desc": "Integration services and seamless display drivers for Oracle VirtualBox VMs.",
        "arch_pkgs": ["virtualbox-guest-utils"],
        "debian_pkgs": [],
    },
    {
        "id": "xf86-video-qxl",
        "name": "QXL Video Driver",
        "desc": "Fast accelerated 2D/3D video driver for SPICE and KVM virtual machines.",
        "arch_pkgs": ["xf86-video-qxl"],
        "debian_pkgs": ["xserver-xorg-video-qxl"],
    },
    {
        "id": "xf86-video-ati",
        "name": "Legacy AMD / Radeon Video Driver",
        "desc": "X.Org open-source video driver for older pre-GCN AMD / ATI graphics cards.",
        "arch_pkgs": ["xf86-video-ati"],
        "debian_pkgs": [],
    },
    {
        "id": "apple-macbook",
        "name": "Apple Intel MacBook Hardware Drivers",
        "desc": "FaceTime HD camera, audio/mic DSP array, Bluetooth, Wi-Fi, and trackpad for Intel MacBooks.",
        "arch_pkgs": [
            "sof-firmware",
            "alsa-firmware",
            "alsa-utils",
            "alsa-ucm-conf",
            "bluez",
            "bluez-utils",
            "linux-firmware-broadcom",
            "v4l-utils",
            "brightnessctl",
        ],
        "debian_pkgs": [
            "firmware-sof-signed",
            "alsa-utils",
            "bluez",
            "bluez-firmware",
            "firmware-brcm80211",
            "firmware-misc-nonfree",
            "v4l-utils",
            "brightnessctl",
        ],
    },
]

# Custom CSS for Apple macOS Recovery and Installer Look-and-Feel
CSS_DATA = """
@define-color window_bg_color #1e1e1e;
@define-color window_fg_color #ffffff;
@define-color view_bg_color #2a2a2a;
@define-color view_fg_color #ffffff;
@define-color headerbar_bg_color #2a2a2a;
@define-color headerbar_fg_color #ffffff;
@define-color card_bg_color #2a2a2a;
@define-color card_fg_color #ffffff;
@define-color popover_bg_color #2a2a2a;
@define-color popover_fg_color #ffffff;
@define-color dialog_bg_color #2a2a2a;
@define-color dialog_fg_color #ffffff;
@define-color accent_color #0071e3;
@define-color accent_bg_color #0071e3;
@define-color accent_fg_color #ffffff;

.accent-icon {
    color: #0071e3;
    margin-bottom: 4px;
}

window, .root-container {
    background-color: transparent;
    color: #1d1d1f;
}
window, .root-container, * {
    font-family: 'Inter', sans-serif;
}
label {
    color: #1d1d1f;
}
entry, password-entry {
    background-color: #ffffff;
    color: #1d1d1f;
    border: 1px solid rgba(0, 0, 0, 0.16);
    border-radius: 10px;
}
entry:focus, password-entry:focus {
    border-color: #0071e3;
}
checkbutton check {
    border-radius: 4px;
    border: 1.5px solid #86868b;
    background-color: #ffffff;
    min-width: 18px;
    min-height: 18px;
    transition: all 0.12s ease-in-out;
}
checkbutton:hover check {
    border-color: #0071e3;
    background-color: #f5f5f7;
}
checkbutton:checked check {
    background-color: #0071e3;
    border-color: #0071e3;
    color: #ffffff;
}
checkbutton:checked:hover check {
    background-color: #0077ed;
    border-color: #0077ed;
}
.welcome-title {
    font-size: 24px;
    font-weight: 700;
    color: #1d1d1f;
    margin-top: 8px;
    margin-bottom: 4px;
}
.welcome-subtitle {
    font-size: 13px;
    color: #6e6e73;
    margin-bottom: 18px;
}
.apple-box {
    background-color: #ffffff;
    border: 1px solid rgba(0, 0, 0, 0.08);
    border-radius: 26px;
    padding: 30px 36px 24px 36px;
    box-shadow: 0 24px 64px rgba(0, 0, 0, 0.24);
}
window.modal-white-window {
    background-color: #ffffff;
}
.suggested-action, button.suggested-action {
    background-color: #0071e3;
    color: #ffffff;
    border-radius: 9999px;
    font-size: 13px;
    font-weight: 600;
    padding: 6px 22px;
    min-height: 30px;
    border: none;
    box-shadow: 0 2px 8px rgba(0, 113, 227, 0.30);
}
.suggested-action label, button.suggested-action label {
    color: #ffffff;
}
.suggested-action:hover, button.suggested-action:hover {
    background-color: #007bf5;
}
.suggested-action:active, button.suggested-action:active {
    background-color: #0063c6;
}
.suggested-action:disabled, button.suggested-action:disabled {
    background-color: rgba(142, 142, 147, 0.22);
    color: #86868b;
    box-shadow: none;
}
.suggested-action:disabled label, button.suggested-action:disabled label {
    color: #86868b;
}
.secondary-action, button.secondary-action {
    background-color: #f5f5f7;
    color: #1d1d1f;
    border-radius: 9999px;
    font-size: 13px;
    font-weight: 500;
    padding: 6px 20px;
    min-height: 30px;
    border: 1px solid rgba(0, 0, 0, 0.10);
    box-shadow: none;
}
.secondary-action:hover, button.secondary-action:hover {
    background-color: #e8e8ed;
}
.secondary-action:active, button.secondary-action:active {
    background-color: #dcdce2;
}
.progress-bar-thin {
    min-height: 6px;
    margin-top: 12px;
    margin-bottom: 12px;
}
progressbar.progress-bar-thin trough,
.progress-bar-thin trough {
    min-height: 6px;
    border-radius: 9999px;
    background-color: rgba(0, 0, 0, 0.08);
    border: none;
}
progressbar.progress-bar-thin progress,
.progress-bar-thin progress {
    min-height: 6px;
    border-radius: 9999px;
    background-color: #0071e3;
    border: none;
}
.progress-text {
    font-size: 12px;
    color: #6e6e73;
}
.net-status {
    font-size: 15px;
    font-weight: bold;
    margin-top: 6px;
}
.net-status.ok {
    color: #248a3d;
}
.net-status.warn {
    color: #c93400;
}
.net-status.error {
    color: #d70015;
}
.net-detail {
    font-size: 12px;
    color: #6e6e73;
}
list, listbox, listview {
    background-color: transparent;
    border: none;
    color: #1d1d1f;
}
listrow, listboxrow, row {
    background-color: #f5f5f7;
    color: #1d1d1f;
    border: 1px solid transparent;
    border-radius: 12px;
    margin: 2px 0;
    transition: background-color 0.15s ease;
}
listrow:hover, listboxrow:hover, row:hover {
    background-color: #ebebf0;
}
listrow:selected, listboxrow:selected, row:selected {
    background-color: rgba(0, 113, 227, 0.12);
    border-color: rgba(0, 113, 227, 0.35);
    color: #1d1d1f;
}
.utility-row-box {
    padding: 10px 12px;
    border-bottom: none;
}
.utility-title-lbl {
    font-size: 13.5px;
    font-weight: 600;
    color: #1d1d1f;
}
.utility-desc-lbl {
    font-size: 11px;
    color: #6e6e73;
}
.disk-card {
    background-color: #f5f5f7;
    border: 1px solid rgba(0, 0, 0, 0.08);
    border-radius: 14px;
    padding: 18px;
    min-width: 140px;
    margin: 8px;
    transition: all 0.15s ease;
}
.disk-card:hover {
    background-color: #ebebf0;
}
.disk-card.selected {
    background-color: rgba(0, 113, 227, 0.08);
    border-color: #0071e3;
    box-shadow: 0 0 0 2px #0071e3;
}
.disk-name {
    font-size: 13px;
    font-weight: 700;
    color: #1d1d1f;
    margin-top: 6px;
}
.disk-info {
    font-size: 10.5px;
    color: #6e6e73;
}
.mode-card {
    background-color: #f5f5f7;
    border: 1px solid rgba(0, 0, 0, 0.08);
    border-radius: 14px;
    padding: 14px 18px;
    margin: 5px 0;
    transition: all 0.15s ease;
}
.mode-card:hover {
    background-color: #ebebf0;
}
.mode-card.selected {
    background-color: rgba(0, 113, 227, 0.08);
    border-color: #0071e3;
    box-shadow: 0 0 0 2px #0071e3;
}
.mode-title {
    font-size: 14px;
    font-weight: 700;
    color: #1d1d1f;
}
.mode-desc {
    font-size: 11.5px;
    color: #6e6e73;
    margin-top: 2px;
}
.options-group {
    background-color: #f5f5f7;
    border: 1px solid rgba(0, 0, 0, 0.08);
    border-radius: 14px;
    padding: 6px 14px;
    margin: 6px 0;
}
.option-row {
    padding: 10px 4px;
}
.option-title {
    font-size: 13px;
    font-weight: 600;
    color: #1d1d1f;
}
.option-desc {
    font-size: 11px;
    color: #6e6e73;
}
.encryption-box {
    background-color: #ffffff;
    border: 1px solid rgba(0, 0, 0, 0.10);
    border-radius: 10px;
    padding: 10px 14px;
    margin-top: 6px;
    margin-bottom: 4px;
}
.validation-error {
    font-size: 11px;
    color: #d70015;
    font-weight: 600;
}
.uefi-notice-card {
    background-color: rgba(215, 0, 21, 0.08);
    border: 1px solid rgba(215, 0, 21, 0.30);
    border-radius: 10px;
    padding: 10px 14px;
    margin-top: 8px;
}
.uefi-notice-text {
    font-size: 11px;
    color: #a30010;
}
.summary-box {
    background-color: #f5f5f7;
    border: 1px solid rgba(0, 0, 0, 0.08);
    border-radius: 14px;
    padding: 16px 20px;
    margin: 10px 0;
    min-width: 380px;
}
.summary-line {
    font-size: 12.5px;
    color: #1d1d1f;
    padding: 4px 0;
}
.summary-warning {
    font-size: 11.5px;
    color: #b25000;
    margin-top: 8px;
}
.partition-card {
    background-color: #f5f5f7;
    border: 1px solid rgba(0, 0, 0, 0.08);
    border-radius: 12px;
    padding: 10px 14px;
    margin: 3px 0;
    transition: all 0.15s ease;
}
.partition-card:hover {
    background-color: #ebebf0;
}
.partition-card.selected {
    background-color: rgba(0, 113, 227, 0.08);
    border-color: #0071e3;
    box-shadow: 0 0 0 2px #0071e3;
}
.partition-name {
    font-size: 13px;
    font-weight: 700;
    color: #1d1d1f;
}
.partition-desc {
    font-size: 11px;
    color: #6e6e73;
}
.partition-badge {
    background-color: rgba(36, 138, 61, 0.12);
    color: #248a3d;
    border-radius: 6px;
    padding: 2px 8px;
    font-size: 10px;
    font-weight: bold;
}
.partition-badge-win {
    background-color: rgba(0, 113, 227, 0.12);
    color: #0071e3;
    border-radius: 6px;
    padding: 2px 8px;
    font-size: 10px;
    font-weight: bold;
}
.partition-badge-efi {
    background-color: rgba(178, 80, 0, 0.12);
    color: #b25000;
    border-radius: 6px;
    padding: 2px 8px;
    font-size: 10px;
    font-weight: bold;
}
.efi-info-box {
    background-color: #f5f5f7;
    border: 1px solid rgba(0, 0, 0, 0.08);
    border-radius: 10px;
    padding: 8px 14px;
    margin-top: 6px;
}
.efi-info-text {
    font-size: 11px;
    color: #30d158;
}
.error-icon {
    color: #ff453a;
}
.error-log-view {
    background-color: #ffffff;
    border: 1px solid rgba(0, 0, 0, 0.12);
    border-radius: 8px;
    padding: 8px;
}
textview.error-log-text {
    background-color: #ffffff;
    color: #1d1d1f;
}
textview.error-log-text text {
    background-color: #ffffff;
    color: #1d1d1f;
    font-size: 11px;
}
.target-disk-box {
    margin-top: 6px;
    margin-bottom: 6px;
}
.target-disk-name {
    font-size: 12px;
    font-weight: 600;
    color: #e5e5ea;
}
.terminal-btn {
    background-color: transparent;
    border: none;
    border-radius: 8px;
    padding: 8px 10px;
    color: #8e8e93;
    opacity: 0.7;
    transition: all 0.2s ease;
}
.terminal-btn:hover {
    background-color: rgba(255, 255, 255, 0.12);
    color: #ffffff;
    opacity: 1.0;
}
.log-window {
    background-color: #1a1a1a;
}
.live-log-view {
    background-color: #121212;
    border: 1px solid #333333;
    border-radius: 8px;
    padding: 10px;
}
textview.live-log-text {
    background-color: #ffffff;
    color: #1d1d1f;
}
textview.live-log-text text {
    background-color: #ffffff;
    color: #1d1d1f;
    font-family: 'JetBrains Mono', 'Fira Code', monospace;
    font-size: 11px;
}
.demo-banner {
    background-color: #ff9f0a;
    color: #000000;
    border-radius: 8px;
    padding: 8px 16px;
    font-size: 13px;
    font-weight: bold;
    margin-bottom: 4px;
}
.live-log-view-flat {
    background-color: transparent;
    border: none;
    border-radius: 0;
    padding: 0;
}
.btn-customize-pill {
    padding: 2px 10px;
    font-size: 11px;
    font-weight: 600;
    min-height: 22px;
    min-width: 0;
    border-radius: 12px;
    background-color: rgba(255, 255, 255, 0.08);
    color: #0a84ff;
    border: 1px solid rgba(10, 132, 255, 0.35);
}
.btn-customize-pill:hover {
    background-color: rgba(10, 132, 255, 0.25);
    color: #ffffff;
    border-color: #0a84ff;
}
/* Unified Transparent macOS Top Bar */
.unified-top-bar {
    background: linear-gradient(to bottom, rgba(28, 28, 34, 0.34), rgba(28, 28, 34, 0.24));
    border: none;
    border-bottom: 1px solid rgba(255, 255, 255, 0.10);
    box-shadow: none;
    padding: 0 8px;
    min-height: 24px;
}
.unified-app-name {
    font-family: 'Inter', 'SF Pro Text', 'Cantarell', sans-serif;
    font-size: 13px;
    font-weight: 700;
    color: #ffffff;
    margin-left: 4px;
    margin-right: 6px;
}
.unified-top-bar > menubutton > button label,
.unified-top-bar > box > menubutton > button label,
.unified-top-bar-text {
    font-family: 'Inter', 'SF Pro Text', 'Cantarell', sans-serif;
    font-size: 13px;
    font-weight: 500;
    color: #ffffff;
}
.unified-top-btn,
.unified-top-btn > button {
    background: transparent;
    background-color: transparent;
    border: none;
    box-shadow: none;
    border-radius: 5px;
    padding: 0 8px;
    min-height: 20px;
    color: #ffffff;
}
.unified-top-bar button:focus, .unified-top-bar menubutton:focus, .unified-top-bar *:focus {
    outline: none;
    box-shadow: none;
}
.unified-top-btn:hover {
    background: transparent;
    background-color: transparent;
}
.unified-top-btn > button:hover {
    background-color: rgba(255, 255, 255, 0.20);
}
.unified-kb-btn,
.unified-kb-btn > button {
    background: transparent;
    background-color: transparent;
    border: none;
    box-shadow: none;
    border-radius: 5px;
    padding: 0 8px;
    min-height: 20px;
    color: #ffffff;
}
.unified-kb-btn:hover {
    background: transparent;
    background-color: transparent;
}
.unified-kb-btn > button:hover {
    background-color: rgba(255, 255, 255, 0.20);
}
.unified-popover-list row {
    padding: 4px 8px;
    border-radius: 6px;
}
.unified-popover-list row:hover {
    background-color: rgba(0, 113, 227, 0.10);
}
popover,
popover.background {
    background: transparent;
    background-color: transparent;
    border: none;
    box-shadow: none;
}
popover > contents {
    background-color: rgba(255, 255, 255, 0.96);
    color: #1d1d1f;
    border-radius: 12px;
    border: 1px solid rgba(0, 0, 0, 0.10);
    padding: 6px;
    box-shadow: 0 8px 24px rgba(0, 0, 0, 0.22);
}
popover label,
popover button,
popover button label,
.unified-top-bar popover label,
.unified-top-bar popover button label {
    color: #1d1d1f;
    text-shadow: none;
}
popover button.suggested-action,
popover button.suggested-action label {
    color: #ffffff;
}
"""

def get_system_disks():
    disks = []
    try:
        out = subprocess.check_output(
            ["lsblk", "-dno", "NAME,SIZE,MODEL,TYPE"], text=True
        )
        for line in out.strip().split("\n"):
            if not line:
                continue
            parts = [p for p in line.split() if p]
            if len(parts) >= 2:
                name = parts[0]
                size = parts[1]
                model = " ".join(parts[2:-1]) if len(parts) > 3 else "Generic Disk"
                dev_type = parts[-1]
                
                if (dev_type == "disk" 
                    and not name.startswith("loop") 
                    and not name.startswith("sr") 
                    and not name.startswith("zram")
                    and not name.startswith("ram")
                    and not name.startswith("dm-")):
                    disks.append({
                        "path": f"/dev/{name}",
                        "name": f"/dev/{name} - {model} ({size})"
                    })
    except Exception as e:
        _safe_console_print(f"Error parsing lsblk: {e}")
        try:
            with open("/proc/partitions", "r") as f:
                for line in f:
                    parts = line.split()
                    if len(parts) == 4:
                        name = parts[3]
                        if re.match(r"^(sd[a-z]|nvme[0-9]n[0-9]|vd[a-z]|mmcblk[0-9])$", name):
                            disks.append({
                                "path": f"/dev/{name}",
                                "name": f"/dev/{name} (Unknown)"
                            })
        except Exception as ex:
            _safe_console_print(f"Fallback reading /proc/partitions failed: {ex}")
            
    if not disks:
        disks.append({"path": "/dev/sda", "name": "/dev/sda - Simulated Disk (30 GB)"})
        
    return disks


def get_system_partitions(disk_path):
    partitions = []
    try:
        out = subprocess.check_output(
            ["lsblk", "-J", "-o", "NAME,PATH,SIZE,TYPE,FSTYPE,LABEL,PARTLABEL,MOUNTPOINT,UUID", disk_path],
            text=True, stderr=subprocess.DEVNULL
        )
        data = json.loads(out)
        devices = data.get("blockdevices", [])
        
        def collect_parts(dev_list):
            for dev in dev_list:
                dtype = dev.get("type", "")
                if dtype in ("part", "lvm"):
                    partitions.append(dev)
                if "children" in dev and dev["children"]:
                    collect_parts(dev["children"])
                    
        collect_parts(devices)
    except Exception as e:
        _safe_console_print(f"Error parsing partitions with lsblk for {disk_path}: {e}")
        try:
            disk_base = os.path.basename(disk_path)
            with open("/proc/partitions", "r") as f:
                for line in f:
                    parts = line.split()
                    if len(parts) == 4:
                        pname = parts[3]
                        if pname.startswith(disk_base) and pname != disk_base:
                            partitions.append({
                                "name": pname,
                                "path": f"/dev/{pname}",
                                "size": f"{int(parts[2]) // 1024}M",
                                "type": "part",
                                "fstype": "",
                                "label": "",
                                "partlabel": "",
                                "mountpoint": None,
                                "uuid": None
                            })
        except Exception as ex:
            _safe_console_print(f"Fallback reading /proc/partitions failed: {ex}")

    return partitions


def detect_target_is_arch():
    """Detect whether the target OS being installed/configured is Arch or Debian."""
    if os.path.exists("/mnt/etc/pacman.conf"):
        return True
    for distro_file in (
        "/run/live/medium/images/distro",
        "/lib/live/mount/medium/images/distro",
        "/run/archiso/bootmnt/images/distro",
        "/images/distro",
    ):
        try:
            if os.path.isfile(distro_file):
                val = open(distro_file, "r", encoding="utf-8").read().strip().lower()
                if val == "arch":
                    return True
                if val == "debian":
                    return False
        except Exception:
            pass
    try:
        cmdline = open("/proc/cmdline", "r", encoding="utf-8").read()
        if "pulsar.distro=arch" in cmdline or "archisobasedir=" in cmdline:
            return True
        if "pulsar.distro=debian" in cmdline:
            return False
    except Exception:
        pass
    return os.path.exists("/etc/pacman.conf")


def detect_largest_free_region(disk_path, min_bytes=25 * 1024 * 1024 * 1024):
    """Return (start_b, end_b, size_b) of the largest unallocated free region >= min_bytes, or None."""
    try:
        out = subprocess.check_output(
            ["parted", "-m", "-s", disk_path, "unit", "B", "print", "free"],
            text=True, stderr=subprocess.DEVNULL, timeout=5
        )
        best = None
        for line in out.splitlines():
            parts = line.strip().rstrip(";").split(":")
            if len(parts) >= 5 and parts[4] == "free":
                start_b = int(parts[1].rstrip("B"))
                end_b = int(parts[2].rstrip("B"))
                size_b = int(parts[3].rstrip("B"))
                if size_b >= min_bytes and (best is None or size_b > best[2]):
                    best = (start_b, end_b, size_b)
        return best
    except Exception:
        return None


def detect_efi_partition(disk_path=None):
    """Find the EFI System Partition (ESP) on a given disk, or across the whole system."""
    candidate_parts = []
    try:
        cmd = ["lsblk", "-J", "-o", "NAME,PATH,SIZE,TYPE,FSTYPE,LABEL,PARTLABEL,PARTTYPE,PARTTYPENAME,MOUNTPOINT,UUID"]
        if disk_path:
            cmd.append(disk_path)
        out = subprocess.check_output(cmd, text=True, stderr=subprocess.DEVNULL)
        data = json.loads(out)
        
        def collect_parts(dev_list):
            for dev in dev_list:
                if dev.get("type") in ("part", "lvm"):
                    candidate_parts.append(dev)
                if "children" in dev and dev["children"]:
                    collect_parts(dev["children"])
                    
        collect_parts(data.get("blockdevices", []))
    except Exception as e:
        _safe_console_print(f"Error detecting EFI partition: {e}")
        
    def is_live_usb(p):
        lbl = (p.get("label") or "").upper()
        mp = (p.get("mountpoint") or "")
        return "PULSAR_ISO" in lbl or "ARCHISO" in lbl or "/run/archiso" in mp or "/run/live" in mp

    # First pass: explicit EFI typecode, GUID, label, partlabel or mountpoint
    for p in candidate_parts:
        if is_live_usb(p):
            continue
        fstype = (p.get("fstype") or "").lower()
        label = (p.get("label") or "").lower()
        partlabel = (p.get("partlabel") or "").lower()
        parttype = (p.get("parttype") or "").lower()
        parttypename = (p.get("parttypename") or "").lower()
        mountpoint = (p.get("mountpoint") or "").lower()
        
        if "c12a7328" in parttype or parttype in ("ef00", "0xef") or "efi" in parttypename:
            return p.get("path") or f"/dev/{p.get('name')}"
            
        if fstype in ("vfat", "fat32", "fat16"):
            if "efi" in label or "efi" in partlabel or "boot" in mountpoint or "efi" in mountpoint or "system" in label:
                return p.get("path") or f"/dev/{p.get('name')}"
                
    # Second pass: any vfat partition on internal target disk
    for p in candidate_parts:
        if is_live_usb(p):
            continue
        fstype = (p.get("fstype") or "").lower()
        if fstype in ("vfat", "fat32", "fat16"):
            return p.get("path") or f"/dev/{p.get('name')}"
            
    if disk_path:
        return detect_efi_partition(None)
        
    return None


def resolve_recovery_boot_paths(esp_root="/mnt/boot/efi", target="/mnt",
                                rec_label="PULSAR_RECOVERY",
                                os_label="PULSAR_OS",
                                boot_label="PULSAR_BOOT"):
    """Localiza el kernel/initramfs de recovery realmente desplegado y devuelve
    (volume, loader, initrd, found) para escribir la entrada de recovery en
    refind.conf. `found` es False si no se encontró ningún kernel desplegado
    (entonces la entrada será inválida y el instalador lo avisa en el log).

    POR QUÉ: el instalador copia el kernel de recovery a la partición
    PULSAR_RECOVERY, a PULSAR_BOOT (/recovery/) o a ESP/EFI/recovery, y deliberadamente
    NO a /boot del rootfs instalado (deploy_kernel_to_recovery, para que
    grub-mkconfig/10_linux no lo tome como kernel por defecto — Bug #1). Por tanto
    una entrada rEFInd hardcodeada a /@/boot/vmlinuz-recovery apunta a un archivo
    inexistente y rEFInd aborta con "Invalid loader file! / Not Found while loading
    vmlinuz-recovery" (la ISO live sí funciona porque allí el kernel SÍ está en
    EFI/BOOT/).

    Orden de preferencia (el primero que exista en el host gana):
      1. ESP: /EFI/recovery/vmlinuz-recovery (o .efi) — MISMO volumen que refind.conf,
         por lo que no depende de resolver otro volumen.
      2. partición PULSAR_BOOT (/recovery/vmlinuz-recovery): en dual-boot con cifrado
         o partición /boot separada, rEFInd usa el driver ext4_x64.efi en PULSAR_BOOT.
      3. partición PULSAR_RECOVERY (o /@/recovery si dual boot sin partición dedicada):
         /boot/vmlinuz-recovery (o /@/recovery/boot/vmlinuz-recovery)
      4. partición PULSAR_RECOVERY (o /@/recovery si dual boot): raíz /vmlinuz-recovery
      5. rootfs instalado: /@/boot/vmlinuz-recovery (instalaciones antiguas)
    """
    rec_is_mounted = False
    try:
        rec_dir = os.path.join(target, "recovery")
        rec_is_mounted = os.path.ismount(rec_dir)
    except Exception:
        rec_is_mounted = False

    boot_is_mounted = False
    try:
        boot_dir = os.path.join(target, "boot")
        boot_is_mounted = os.path.ismount(boot_dir)
    except Exception:
        boot_is_mounted = False

    rec_vol = rec_label if rec_is_mounted else os_label
    rec_prefix = "" if rec_is_mounted else "/@"

    # (volume, loader en refind.conf, initrd en refind.conf, kernel en host, initrd en host)
    candidates = []
    # 1. ESP (FAT32 nativo UEFI, sin depender de ext4_x64.efi): volumen de la propia ESP (None)
    candidates.extend([
        (None, "/EFI/recovery/vmlinuz-recovery", "/EFI/recovery/initramfs-recovery.img",
         os.path.join(esp_root, "EFI", "recovery", "vmlinuz-recovery"),
         os.path.join(esp_root, "EFI", "recovery", "initramfs-recovery.img")),
        (None, "/EFI/recovery/vmlinuz-recovery.efi", "/EFI/recovery/initramfs-recovery.img",
         os.path.join(esp_root, "EFI", "recovery", "vmlinuz-recovery.efi"),
         os.path.join(esp_root, "EFI", "recovery", "initramfs-recovery.img")),
    ])

    # 2. Partición dedicada PULSAR_RECOVERY (fallback si no cupo en la ESP)
    if rec_is_mounted:
        candidates.extend([
            (rec_vol, "/boot/vmlinuz-recovery", "/boot/initramfs-recovery.img",
             os.path.join(target, "recovery", "boot", "vmlinuz-recovery"),
             os.path.join(target, "recovery", "boot", "initramfs-recovery.img")),
            (rec_vol, "/vmlinuz-recovery", "/initramfs-recovery.img",
             os.path.join(target, "recovery", "vmlinuz-recovery"),
             os.path.join(target, "recovery", "initramfs-recovery.img")),
        ])

    # 3. En dual-boot o con /boot separado (PULSAR_BOOT), rEFInd carga mediante ext4_x64.efi
    if boot_is_mounted:
        candidates.extend([
            (boot_label, "/recovery/vmlinuz-recovery", "/recovery/initramfs-recovery.img",
             os.path.join(target, "boot", "recovery", "vmlinuz-recovery"),
             os.path.join(target, "boot", "recovery", "initramfs-recovery.img")),
            (boot_label, "/vmlinuz-recovery", "/initramfs-recovery.img",
             os.path.join(target, "boot", "vmlinuz-recovery"),
             os.path.join(target, "boot", "initramfs-recovery.img")),
        ])

    # 4. Partición PULSAR_OS (@/recovery si dual boot sin partición boot ni recovery dedicada)
    if not rec_is_mounted:
        candidates.extend([
            (os_label, "/@/recovery/boot/vmlinuz-recovery", "/@/recovery/boot/initramfs-recovery.img",
             os.path.join(target, "recovery", "boot", "vmlinuz-recovery"),
             os.path.join(target, "recovery", "boot", "initramfs-recovery.img")),
            (os_label, "/@/recovery/vmlinuz-recovery", "/@/recovery/initramfs-recovery.img",
             os.path.join(target, "recovery", "vmlinuz-recovery"),
             os.path.join(target, "recovery", "initramfs-recovery.img")),
            (os_label, "/@/boot/vmlinuz-recovery", "/@/boot/initramfs-recovery.img",
             os.path.join(target, "boot", "vmlinuz-recovery"),
             os.path.join(target, "boot", "initramfs-recovery.img")),
        ])
    for volume, loader, initrd, host_k, host_i in candidates:
        try:
            k_ok = os.path.isfile(host_k) and os.path.getsize(host_k) > 1024 * 1024
            i_ok = os.path.isfile(host_i) and os.path.getsize(host_i) > 1024 * 1024
        except Exception:
            k_ok = i_ok = False
        if k_ok and i_ok:
            return volume, loader, initrd, True

    # Nada desplegado: fallback con aviso explícito en el log del instalador.
    if boot_is_mounted:
        _safe_console_print(f"WARNING: recovery kernel/initramfs not found for rEFInd entry; "
              f"falling back to {boot_label} /recovery/vmlinuz-recovery")
        return boot_label, "/recovery/vmlinuz-recovery", "/recovery/initramfs-recovery.img", False
    _safe_console_print("WARNING: recovery kernel/initramfs not found for rEFInd entry; "
          "falling back to /@/boot/vmlinuz-recovery")
    return os_label, "/@/boot/vmlinuz-recovery", "/@/boot/initramfs-recovery.img", False


class PartitionSplitFatalError(RuntimeError):
    """El split de la partición objetivo ya modificó (o pudo modificar) la
    tabla de particiones, por lo que NO es seguro volver al estado anterior
    (la partición original puede haber desaparecido). La instalación debe
    abortar con un mensaje claro en lugar de 'seguir con la partición original',
    que apuntaría a un nodo inexistente o a la partición equivocada."""


def ensure_device_node(dev_path, disk_path=None, log_fn=None, attempts=12):
    """Espera a que el nodo de dispositivo de una partición exista y sea un
    bloque accesible.

    POR QUÉ: tras reparticionar (parted rm/mkpart, sgdisk, sfdisk o partprobe)
    el kernel re-registra las particiones y devtmpfs/udev pueden eliminar y
    recrear los nodos de forma transitoria y desordenada. En esa ventana,
    wipefs / cryptsetup / mkfs fallan con ENOENT ("probing initialization
    failed: No such file or directory") aunque la partición SÍ exista en la
    tabla. Eso abortaba instalaciones perfectamente válidas (p.ej. dual boot
    con cifrado justo después de partir la partición objetivo).

    Qué hace: si el nodo no aparece, fuerza la re-lectura de la tabla
    (partprobe / BLKRRPART) y re-dispara los uevents (udevadm trigger --add)
    para que el kernel y udev reconstruyan el nodo, hasta `attempts` veces.

    Devuelve True si el nodo existe y es un dispositivo de bloque."""
    import stat as _stat

    log = log_fn or (lambda msg: print(msg))
    if not dev_path:
        return False

    if "TEST_MODE" in os.environ:
        # Demo/test flow: simulated devices (e.g. /dev/vda99) never exist on
        # the host; pretend the node is fine so the simulated install proceeds.
        log(f"[TEST_MODE] Simulating: ensure device node {dev_path}")
        return True

    for attempt in range(attempts):
        try:
            if os.path.exists(dev_path) and _stat.S_ISBLK(os.stat(dev_path).st_mode):
                return True
        except OSError:
            pass

        if attempt == 0 and attempts > 1:
            log(f"Device node {dev_path} not present yet; forcing partition table re-read...")

        # Releer la tabla de particiones (BLKRRPART) y re-disparar uevents de
        # disco + particiones para que devtmpfs/udev reconstruyan los nodos.
        try:
            if disk_path and os.path.exists(disk_path):
                subprocess.run(["udevadm", "settle"], capture_output=True, timeout=30)
                subprocess.run(["partprobe", disk_path], capture_output=True, timeout=60)
                subprocess.run(["blockdev", "--rereadpt", disk_path], capture_output=True, timeout=60)
                try:
                    subprocess.run(
                        ["udevadm", "trigger", "--action=add", f"--sysname-match={os.path.basename(disk_path)}*"],
                        capture_output=True, timeout=30,
                    )
                except Exception:
                    pass
                subprocess.run(["udevadm", "settle"], capture_output=True, timeout=30)
            else:
                subprocess.run(["udevadm", "settle"], capture_output=True, timeout=30)
        except Exception:
            # udevadm/partprobe timeouts or missing binaries must not abort
            # the wait loop; the final existence check decides the outcome.
            pass
        time.sleep(0.5)

    try:
        return os.path.exists(dev_path) and _stat.S_ISBLK(os.stat(dev_path).st_mode)
    except OSError:
        return False


def wipefs_partition_safe(part, disk_path=None, log_fn=None, exec_fn=None):
    """wipefs -a -f sobre una partición, tolerante a la carrera de re-registro
    de nodos tras reparticionar (ver ensure_device_node).

    - Reintenta con re-trigger de udev si falla con ENOENT.
    - NO es fatal: si el wipe definitivamente no puede ejecutarse, se registra
      un aviso y se continúa. Los mkfs.* de este instalador siempre se lanzan
      con -f, y en el flujo dual boot las firmas de la partición original ya se
      borraron antes de partir la tabla, así que un wipefs fallido no deja
      estado inconsistente. Antes, un ENOENT transitorio abortaba toda la
      instalación en un paso puramente cosmético.
    """
    log = log_fn or (lambda msg: print(msg))
    if "TEST_MODE" in os.environ:
        log(f"[TEST_MODE] Simulating: wipefs -a -f {part}")
        return

    if not ensure_device_node(part, disk_path, log):
        log(f"Warning: {part} node not present after retries; skipping signature wipe (mkfs -F will overwrite).")
        return

    last_err = ""
    for attempt in range(3):
        try:
            res = subprocess.run(["wipefs", "-a", "-f", part], capture_output=True, text=True, timeout=120)
        except Exception as wipefs_err:
            last_err = str(wipefs_err)
            break
        if res.returncode == 0:
            return
        last_err = ((res.stderr or "") + (res.stdout or "")).strip()
        # ENOENT transitorio: el nodo desapareció entre el open() de wipefs y
        # el probe. Re-forzar la creación del nodo y reintentar.
        ensure_device_node(part, disk_path, log)
        try:
            subprocess.run(["udevadm", "settle"], capture_output=True, timeout=30)
        except Exception:
            pass

    log(f"Warning: wipefs on {part} failed (non-fatal): {last_err[:200]}")


def format_partition_display(part):
    name = part.get("name", "")
    path = part.get("path") or f"/dev/{name}"
    size = part.get("size", "Unknown")
    fstype = part.get("fstype") or "unformatted"
    label = part.get("label") or ""
    partlabel = part.get("partlabel") or ""
    mountpoint = part.get("mountpoint") or ""
    
    fstype_lower = fstype.lower()
    label_lower = label.lower()
    partlabel_lower = partlabel.lower()
    
    is_efi = False
    is_recovery = False
    is_windows = False
    is_linux = False
    
    if "efi" in label_lower or "efi" in partlabel_lower or (fstype_lower in ("vfat", "fat32", "fat16") and ("boot" in mountpoint or "efi" in mountpoint)):
        is_efi = True
        os_desc = "EFI System Partition"
    elif "recovery" in label_lower or "recovery" in partlabel_lower or label == "PULSAR_RECOVERY":
        is_recovery = True
        os_desc = "Recovery Partition"
    elif fstype_lower in ("ntfs", "exfat") or "msftdata" in partlabel_lower or "windows" in label_lower:
        is_windows = True
        os_desc = f"Windows ({fstype.upper()})"
    elif fstype_lower in ("ext4", "ext3", "ext2", "btrfs", "xfs", "f2fs"):
        is_linux = True
        if label == "PULSAR_OS":
            os_desc = "Pulsar OS (Btrfs)"
        else:
            os_desc = f"Linux ({fstype.upper()})"
    elif fstype_lower == "swap":
        os_desc = "Linux Swap"
    elif fstype_lower in ("apfs", "hfsplus"):
        os_desc = "macOS (APFS/HFS+)"
    else:
        os_desc = f"{fstype.upper()}" if fstype != "unformatted" else "Unformatted / Free Space"

    title = f"{path} ({size})"
    detail = os_desc
    if label and label != os_desc and label != "PULSAR_OS":
        detail += f" • {label}"
    if mountpoint and mountpoint not in ("None", ""):
        detail += f" • {mountpoint}"

    return {
        "path": path,
        "name": name,
        "size": size,
        "fstype": fstype,
        "label": label,
        "partlabel": partlabel,
        "mountpoint": mountpoint,
        "os_desc": os_desc,
        "title": title,
        "detail": detail,
        "is_efi": is_efi,
        "is_recovery": is_recovery,
        "is_windows": is_windows,
        "is_linux": is_linux,
    }


def _make_disk_image(filename, fallback_icon, pixel_size):
    script_dir = os.path.dirname(os.path.abspath(__file__))
    for base in (script_dir, "/usr/share/pulsaros-recovery"):
        p = os.path.join(base, filename)
        if os.path.exists(p):
            img = Gtk.Image.new_from_file(p)
            img.set_pixel_size(pixel_size)
            return img
    img = Gtk.Image.new_from_icon_name(fallback_icon)
    img.set_pixel_size(pixel_size)
    return img


class DiskCard(Gtk.Box):
    def __init__(self, disk_info, select_callback):
        super().__init__(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        self.disk_info = disk_info
        self.select_callback = select_callback
        self.add_css_class("disk-card")
        self.set_valign(Gtk.Align.CENTER)
        self.set_halign(Gtk.Align.CENTER)
        
        icon = _make_disk_image("drive-harddisk.svg", "drive-harddisk", 48)
        self.append(icon)
        
        name_lbl = Gtk.Label(label=disk_info["path"].replace("/dev/", ""))
        name_lbl.add_css_class("disk-name")
        self.append(name_lbl)
        
        size_match = re.search(r"\(([^)]+)\)", disk_info["name"])
        size_str = size_match.group(1) if size_match else "Unknown"
        
        details_lbl = Gtk.Label(label=f"{size_str} total\nAvailable")
        details_lbl.add_css_class("disk-info")
        self.append(details_lbl)
        
        gesture = Gtk.GestureClick()
        gesture.connect("released", self.on_clicked)
        self.add_controller(gesture)
        
    def on_clicked(self, gesture, n_press, x, y):
        self.select_callback(self)


class InstallModeCard(Gtk.Box):
    def __init__(self, mode_id, title, desc, icon_name, select_callback):
        super().__init__(orientation=Gtk.Orientation.HORIZONTAL, spacing=14)
        self.mode_id = mode_id
        self.select_callback = select_callback
        self.add_css_class("mode-card")
        
        if icon_name:
            if icon_name == "dual-disks":
                icon = Gtk.Overlay()
                icon.set_size_request(38, 36)
                d1 = _make_disk_image("drive-harddisk.svg", "drive-harddisk", 24)
                d1.set_halign(Gtk.Align.START)
                d1.set_valign(Gtk.Align.START)
                d2 = _make_disk_image("drive-harddisk.svg", "drive-harddisk", 24)
                d2.set_halign(Gtk.Align.END)
                d2.set_valign(Gtk.Align.END)
                icon.set_child(d1)
                icon.add_overlay(d2)
            elif icon_name in ("erase-disk", "disk-shield"):
                # the disk with a small badge (broom = erase everything, shield = encrypted)
                icon = Gtk.Overlay()
                icon.set_size_request(44, 40)
                d1 = _make_disk_image("drive-harddisk.svg", "drive-harddisk", 34)
                d1.set_halign(Gtk.Align.START)
                d1.set_valign(Gtk.Align.CENTER)
                badge = _make_disk_image("broom.png" if icon_name == "erase-disk" else "shield.png", "edit-clear", 20)
                badge.set_halign(Gtk.Align.END)
                badge.set_valign(Gtk.Align.END)
                icon.set_child(d1)
                icon.add_overlay(badge)
            elif icon_name.endswith((".svg", ".png")):
                icon = _make_disk_image(icon_name, "drive-harddisk", 36)
            else:
                icon = Gtk.Image.new_from_icon_name(icon_name)
                icon.set_pixel_size(36)
            icon.set_valign(Gtk.Align.CENTER)
            self.append(icon)
        
        text_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=2)
        text_box.set_valign(Gtk.Align.CENTER)
        text_box.set_hexpand(True)
        
        title_lbl = Gtk.Label(label=title)
        self.title_lbl = title_lbl
        title_lbl.add_css_class("mode-title")
        title_lbl.set_halign(Gtk.Align.START)
        text_box.append(title_lbl)
        
        desc_lbl = Gtk.Label(label=desc)
        self.desc_lbl = desc_lbl
        desc_lbl.add_css_class("mode-desc")
        desc_lbl.set_halign(Gtk.Align.START)
        desc_lbl.set_wrap(True)
        desc_lbl.set_max_width_chars(38)
        text_box.append(desc_lbl)
        
        self.append(text_box)
        
        gesture = Gtk.GestureClick()
        gesture.connect("released", lambda g, n, x, y: self.select_callback(self))
        self.add_controller(gesture)


class PartitionCardRow(Gtk.ListBoxRow):
    def __init__(self, part_info):
        super().__init__()
        self.part_info = part_info
        
        row_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=12)
        row_box.add_css_class("partition-card")
        
        icon_name = "drive-harddisk"
        if part_info["is_efi"]:
            icon_name = "emblem-system-symbolic"
        elif part_info["is_windows"]:
            icon_name = "preferences-system-windows"
        elif part_info["is_linux"]:
            icon_name = "system-software-install"
            
        icon = Gtk.Image.new_from_icon_name(icon_name)
        icon.set_pixel_size(28)
        icon.set_valign(Gtk.Align.CENTER)
        row_box.append(icon)
        
        text_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=2)
        text_box.set_valign(Gtk.Align.CENTER)
        text_box.set_hexpand(True)
        
        header_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)
        name_lbl = Gtk.Label(label=part_info["title"])
        name_lbl.add_css_class("partition-name")
        name_lbl.set_halign(Gtk.Align.START)
        header_box.append(name_lbl)
        
        if part_info["is_efi"]:
            badge = Gtk.Label(label="EFI")
            badge.add_css_class("partition-badge-efi")
            header_box.append(badge)
        elif part_info["is_windows"]:
            badge = Gtk.Label(label="WINDOWS")
            badge.add_css_class("partition-badge-win")
            header_box.append(badge)
        elif part_info["label"] == "PULSAR_OS":
            badge = Gtk.Label(label="PULSAR OS")
            badge.add_css_class("partition-badge")
            header_box.append(badge)
            
        text_box.append(header_box)
        
        desc_lbl = Gtk.Label(label=part_info["detail"])
        desc_lbl.add_css_class("partition-desc")
        desc_lbl.set_halign(Gtk.Align.START)
        text_box.append(desc_lbl)
        
        row_box.append(text_box)
        self.set_child(row_box)



class WizardRow(Gtk.ListBoxRow):
    """One candidate in the dual-boot wizard: a partition we can shrink, one we cannot, or free space."""
    def __init__(self, kind, title, detail, analysis=None, part_info=None):
        super().__init__()
        self.kind = kind                  # "shrink" | "free" | "blocked"
        self.analysis = analysis or {}
        self.part_info = part_info or {}
        ok = kind in ("shrink", "free")
        row_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=12)
        row_box.add_css_class("partition-card")
        icon = _make_disk_image("drive-harddisk.svg", "drive-harddisk", 30)
        icon.set_valign(Gtk.Align.CENTER)
        row_box.append(icon)
        text_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=2)
        text_box.set_hexpand(True)
        text_box.set_valign(Gtk.Align.CENTER)
        t = Gtk.Label(label=title)
        t.add_css_class("partition-name")
        t.set_halign(Gtk.Align.START)
        text_box.append(t)
        d = Gtk.Label(label=detail)
        d.add_css_class("partition-desc")
        d.set_halign(Gtk.Align.START)
        d.set_wrap(True)
        d.set_max_width_chars(46)
        d.set_xalign(0)
        text_box.append(d)
        row_box.append(text_box)
        self.set_child(row_box)
        if not ok:
            self.set_selectable(False)
            self.set_activatable(False)
            row_box.set_opacity(0.55)


class RecoveryWindow(Adw.ApplicationWindow):
    def __init__(self, app):
        super().__init__(application=app)
        title = "Pulsar OS Recovery"
        if "DEMO_MODE" in os.environ:
            title += " [DEMO MODE]"
        self.set_title(title)
        self.set_default_size(720, 560)
        self.set_resizable(True)
        
        # Enforce macOS dark mode look regardless of host/live theme
        try:
            Adw.StyleManager.get_default().set_color_scheme(Adw.ColorScheme.FORCE_DARK)
        except Exception:
            pass
        
        Adw.StyleManager.get_default().set_color_scheme(Adw.ColorScheme.FORCE_LIGHT)
        self.apply_css()
        
        # Always fullscreen (except in test mode)
        if "TEST_MODE" not in os.environ:
            self.fullscreen()
            
        # Root layout with blurred Tahoe wallpaper behind the white OOTB-style card
        root_overlay = Gtk.Overlay()
        root_overlay.set_hexpand(True)
        root_overlay.set_vexpand(True)

        bg_pic = Gtk.Picture()
        for wp in (
            "/usr/share/backgrounds/pulsar-os-default-blurred.jpeg",
            "/usr/share/backgrounds/pulsar-os-default.jpeg",
            "/usr/share/pulsaros-recovery/wallpaper.png",
            "/usr/share/pulsaros-recovery/background.png",
        ):
            if os.path.exists(wp):
                bg_pic.set_file(Gio.File.new_for_path(wp))
                break
        bg_pic.set_content_fit(Gtk.ContentFit.COVER)
        bg_pic.set_hexpand(True)
        bg_pic.set_vexpand(True)
        root_overlay.set_child(bg_pic)

        # Vertical layout: compact unified top bar at top + centered card below
        root_vbox = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=0)
        root_vbox.add_css_class("root-container")
        root_vbox.set_hexpand(True)
        root_vbox.set_vexpand(True)

        top_bar = self.build_unified_top_bar()
        top_bar.set_halign(Gtk.Align.FILL)
        top_bar.set_valign(Gtk.Align.START)
        root_vbox.append(top_bar)

        center_container = Gtk.CenterBox()
        center_container.set_hexpand(True)
        center_container.set_vexpand(True)
        
        self.center_container = center_container

        self.card_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=0)
        self.card_box.add_css_class("apple-box")
        self.card_box.set_size_request(540, 440)
        self.card_box.set_valign(Gtk.Align.CENTER)
        self.card_box.set_halign(Gtk.Align.CENTER)
        
        # Crossfade transition Gtk.Stack (macos styled crossfade transition)
        self.stack = Gtk.Stack()
        self.stack.set_transition_type(Gtk.StackTransitionType.CROSSFADE)
        self.stack.set_transition_duration(500)
        self.card_box.append(self.stack)
        
        center_container.set_center_widget(self.card_box)
        root_vbox.append(center_container)
        root_overlay.add_overlay(root_vbox)
        self.set_content(root_overlay)
        
        # State variables
        self.install_mode = "clean"  # "clean" or "dualboot"
        self.pending_disk_path = None
        self.pending_disk_name = None
        self.target_partition = None
        self.target_partition_info = None
        self.target_efi_partition = None
        self.install_broadcom = False
        self.install_extra_packages = False
        self.install_hibernation = True
        self.install_encryption = False
        self.encryption_passphrase = ""
        self.is_offline_install = False
        self.selected_action = None
        self.selected_disk_card = None
        self.selected_install_mode = None
        self.selected_bootloader = "refind"
        self.selected_app_suite = "pulsar_next"
        
        # Package & Driver selection state
        self.packages_selected = {item["id"]: True for item in EXTRA_PACKAGES_ITEMS}
        self.drivers_selected = {
            item["id"]: (self._is_intel_mac() if item["id"] == "apple-macbook" else True)
            for item in DRIVER_ITEMS
        }
        self.packages_select_return_screen = "install_options"
        self.drivers_select_return_screen = "install_options"
        self._updating_master_checkbox = False
        self._updating_selection_ui = False

        # Build views
        self.build_utilities_screen()
        self.build_network_check_screen()
        self.build_install_welcome_screen()
        self.build_install_disk_select_screen()
        self.build_install_mode_select_screen()
        self.build_install_partition_select_screen()
        self.build_install_dual_wizard_screen()
        self.build_install_apps_screen()
        self.build_install_options_screen()
        self.build_install_filevault_screen()
        self.build_packages_selection_screen()
        self.build_drivers_selection_screen()
        self.build_install_confirm_screen()
        self.build_install_progress_screen()
        self.build_install_error_screen()
        self.build_install_uefi_incompatible_screen()
        
        initial_screen = os.environ.get("INITIAL_SCREEN", "utilities")
        self.stack.set_visible_child_name(initial_screen)

    def apply_css(self):
        provider = Gtk.CssProvider()
        provider.load_from_data(CSS_DATA.encode('utf-8'))
        Gtk.StyleContext.add_provider_for_display(
            Gdk.Display.get_default(),
            provider,
            Gtk.STYLE_PROVIDER_PRIORITY_USER
        )

    def create_row_icon(self, icon_name):
        img = Gtk.Image()
        img.set_pixel_size(42)
        
        script_dir = os.path.dirname(os.path.abspath(__file__))
        
        def get_path(filename):
            for base in (script_dir, "/usr/share/pulsaros-recovery"):
                p = os.path.join(base, filename)
                if os.path.exists(p):
                    return p
            return None

        def try_set_from_file(path):
            if not path:
                return False
            try:
                gfile = Gio.File.new_for_path(path)
                texture = Gdk.Texture.new_from_file(gfile)
                img.set_from_paintable(texture)
                return True
            except Exception as e:
                _safe_console_print(f"Failed to load icon {path}: {e}")
                return False

        if icon_name == "wifi-symbolic":
            icon_path = get_path("wifi-blue.png")
            if not try_set_from_file(icon_path):
                img.set_from_icon_name("network-wireless-symbolic")
        elif icon_name == "installer":
            icon_path = get_path("installer-download.png") or get_path("installer-logo.png")
            if not try_set_from_file(icon_path):
                img.set_from_icon_name("system-software-install")
        elif icon_name == "logo":
            icon_path = get_path("installer-logo.png") or get_path("logo.png")
            if not try_set_from_file(icon_path):
                img.set_from_icon_name("system-software-install")
        elif icon_name == "timemachine":
            icon_path = get_path("timemachine.png")
            if not try_set_from_file(icon_path):
                icon_path = get_path("org.gnome.DejaDup.svg")
                if not try_set_from_file(icon_path):
                    img.set_from_icon_name("document-revert")
        elif icon_name == "safari":
            icon_path = get_path("safari.png")
            if not icon_path or not os.path.exists(icon_path) or os.path.getsize(icon_path) < 100:
                for candidate in [
                    "/usr/share/icons/safari.png",
                    "/usr/share/pixmaps/safari.png",
                    "/usr/share/icons/hicolor/scalable/apps/org.gnome.Epiphany.svg",
                    "/usr/share/icons/hicolor/48x48/apps/safari.png",
                ]:
                    if os.path.exists(candidate):
                        icon_path = candidate
                        break
            if not try_set_from_file(icon_path):
                img.set_from_icon_name("web-browser")
        elif icon_name == "disk":
            icon_path = get_path("diskutility.png")
            if not try_set_from_file(icon_path):
                img.set_from_icon_name("drive-harddisk")
        elif icon_name == "terminal":
            icon_path = get_path("terminal.png")
            if not try_set_from_file(icon_path):
                img.set_from_icon_name("utilities-terminal")
        elif icon_name in ("wifi-symbolic", "network-wireless-symbolic"):
            sf_wifi = "/usr/share/icons/PulsarSymbols/symbolic/status/wifi-symbolic.svg"
            display = Gdk.Display.get_default()
            theme = Gtk.IconTheme.get_for_display(display) if display else None
            if theme and theme.has_icon("wifi-symbolic"):
                img.set_from_icon_name("wifi-symbolic")
            elif os.path.exists(sf_wifi):
                img.set_from_file(sf_wifi)
            else:
                img.set_from_icon_name("network-wireless-symbolic")
        elif icon_name.endswith("-symbolic"):
            img.set_from_icon_name(icon_name)
        else:
            img.set_from_icon_name("drive-harddisk")
            
        return img

    def get_logo_image(self, pixel_size, is_installer=True):
        """The official Pulsar OS horizontal logo (353:84). pixel_size is the old square size; the logo is wider."""
        width = min(int(pixel_size * 2.0), 240)
        height = int(width * 84 / 353)
        script_dir = os.path.dirname(os.path.abspath(__file__))
        for base in (script_dir, "/usr/share/pulsaros-recovery"):
            p = os.path.join(base, "pulsar-logo-full.png")
            if os.path.exists(p):
                try:
                    pb = GdkPixbuf.Pixbuf.new_from_file_at_scale(p, width * 2, height * 2, True)   # 2x for HiDPI
                    pic = Gtk.Picture.new_for_paintable(Gdk.Texture.new_for_pixbuf(pb))
                    pic.set_can_shrink(False)
                    pic.set_content_fit(Gtk.ContentFit.SCALE_DOWN)
                    pic.set_size_request(width, height)
                    pic.set_halign(Gtk.Align.CENTER)
                    pic.set_hexpand(False)
                    pic.set_vexpand(False)
                    return pic
                except Exception as e:
                    _safe_console_print(f"Failed to load logo {p}: {e}")
        img = Gtk.Image.new_from_icon_name("system-software-install")
        img.set_pixel_size(pixel_size)
        return img

    def build_unified_top_bar(self):
        """Compact transparent macOS-style top bar shared across Live OS & Recovery OS."""
        top_bar = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)
        top_bar.add_css_class("unified-top-bar")
        top_bar.set_hexpand(True)

        # Left: Pulsar OS logo button -> Popover with Restart & Shut Down
        apple_btn = Gtk.MenuButton()
        apple_btn.add_css_class("unified-top-btn")
        apple_btn.set_focusable(False)
        apple_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=6)
        apple_box.set_valign(Gtk.Align.CENTER)
        logo_icon_path = next(
            (p for p in (
                "/usr/share/pulsaros-recovery/pulsar-white-sf.png",
                os.path.join(os.path.dirname(os.path.abspath(__file__)), "pulsar-white-sf.png"),
            ) if os.path.exists(p)),
            None,
        )
        if logo_icon_path:
            logo_img = Gtk.Image.new_from_file(logo_icon_path)
            logo_img.set_pixel_size(15)
        else:
            logo_img = Gtk.Image.new_from_icon_name("start-here-symbolic")
            logo_img.set_pixel_size(15)
        apple_box.append(logo_img)
        apple_btn.set_child(apple_box)

        apple_pop = Gtk.Popover()
        apple_pop.set_has_arrow(False)
        apple_pop_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=4)
        apple_pop_box.set_margin_top(6)
        apple_pop_box.set_margin_bottom(6)
        apple_pop_box.set_margin_start(6)
        apple_pop_box.set_margin_end(6)

        btn_restart = Gtk.Button(label="Restart…")
        btn_restart.add_css_class("flat")
        btn_restart.connect("clicked", lambda *_: (
            apple_pop.popdown(),
            _safe_console_print("[TEST_MODE] Restart ignored") if "TEST_MODE" in os.environ else
            subprocess.Popen(["sh", "-c", "sync && (sudo -n systemctl --no-wall -i -f reboot || sudo -n reboot -f || systemctl --no-wall -i -f reboot || reboot -f)"])
        ))
        btn_shutdown = Gtk.Button(label="Shut Down…")
        btn_shutdown.add_css_class("flat")
        btn_shutdown.connect("clicked", lambda *_: (
            apple_pop.popdown(),
            _safe_console_print("[TEST_MODE] Shut Down ignored") if "TEST_MODE" in os.environ else
            subprocess.Popen(["sh", "-c", "sync && (sudo -n systemctl --no-wall -i -f poweroff || sudo -n poweroff -f || systemctl --no-wall -i -f poweroff || poweroff -f)"])
        ))
        apple_pop_box.append(btn_restart)
        apple_pop_box.append(btn_shutdown)
        apple_pop.set_child(apple_pop_box)
        apple_btn.set_popover(apple_pop)
        top_bar.append(apple_btn)
        app_name = Gtk.Label(label="Pulsar OS Installer")
        app_name.add_css_class("unified-app-name")
        top_bar.append(app_name)

        spacer = Gtk.Box()
        spacer.set_hexpand(True)
        top_bar.append(spacer)

        # Right controls
        right_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=10)
        right_box.set_valign(Gtk.Align.CENTER)

        # Wi-Fi / Ethernet MenuButton with GNOME-style scrollable popover
        net_btn = Gtk.MenuButton()
        net_btn.add_css_class("unified-top-btn")
        net_btn.set_focusable(False)
        net_btn.set_tooltip_text("Network & Wi-Fi")
        def _top_icon(name):
            for base in (os.path.dirname(os.path.abspath(__file__)), "/usr/share/pulsaros-recovery"):
                pth = os.path.join(base, name)
                if os.path.exists(pth):
                    return pth
            return None
        net_icon = Gtk.Image()
        net_icon.set_pixel_size(16)
        def net_set(kind):
            f = _top_icon({"wifi": "top-wifi.png", "off": "top-wifi-off.png", "wired": "top-wired.png"}[kind])
            if f:
                net_icon.set_from_file(f)
        net_set("wifi")
        net_btn.set_child(net_icon)

        net_pop = Gtk.Popover()
        net_pop.set_has_arrow(False)
        net_pop_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        net_pop_box.set_size_request(280, -1)
        net_pop_box.set_margin_top(10)
        net_pop_box.set_margin_bottom(10)
        net_pop_box.set_margin_start(12)
        net_pop_box.set_margin_end(12)

        eth_status_lbl = Gtk.Label(label="Ethernet — Connected")
        eth_status_lbl.set_halign(Gtk.Align.START)
        eth_status_lbl.set_visible(False)
        net_pop_box.append(eth_status_lbl)

        wifi_hdr = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)
        wifi_hdr_lbl = Gtk.Label(label="Wi-Fi")
        wifi_hdr_lbl.set_halign(Gtk.Align.START)
        wifi_hdr_lbl.set_hexpand(True)
        wifi_switch = Gtk.Switch()
        wifi_switch.set_valign(Gtk.Align.CENTER)
        wifi_hdr.append(wifi_hdr_lbl)
        wifi_hdr.append(wifi_switch)
        net_pop_box.append(wifi_hdr)

        net_scroll = Gtk.ScrolledWindow()
        net_scroll.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)
        net_scroll.set_max_content_height(220)
        net_scroll.set_propagate_natural_height(True)
        wifi_list = Gtk.ListBox()
        wifi_list.add_css_class("unified-popover-list")
        wifi_list.set_selection_mode(Gtk.SelectionMode.NONE)
        net_scroll.set_child(wifi_list)
        net_pop_box.append(net_scroll)

        btn_hidden = Gtk.Button(label="Connect to Hidden Network…")
        btn_hidden.add_css_class("flat")
        net_pop_box.append(btn_hidden)

        net_pop.set_child(net_pop_box)
        net_btn.set_popover(net_pop)

        def prompt_wifi_dialog(ssid_prefill="", hidden=False):
            net_pop.popdown()
            dlg = Gtk.Window(transient_for=self, modal=True, title="Connect to Hidden Network" if hidden else f"Join \"{ssid_prefill}\"")
            dlg.set_default_size(340, -1)
            vbox = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=10)
            vbox.set_margin_top(16)
            vbox.set_margin_bottom(16)
            vbox.set_margin_start(18)
            vbox.set_margin_end(18)
            ssid_entry = Gtk.Entry()
            ssid_entry.set_placeholder_text("Network Name (SSID)")
            ssid_entry.set_text(ssid_prefill)
            if hidden:
                vbox.append(Gtk.Label(label="Network Name (SSID):", halign=Gtk.Align.START))
                vbox.append(ssid_entry)
            pwd_entry = Gtk.PasswordEntry()
            pwd_entry.set_show_peek_icon(True)
            pwd_entry.set_property("placeholder-text", "Password (leave blank if open)")
            vbox.append(Gtk.Label(label="Password:", halign=Gtk.Align.START))
            vbox.append(pwd_entry)
            btn_row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8, halign=Gtk.Align.END)
            btn_c = Gtk.Button(label="Cancel")
            btn_c.add_css_class("secondary-action")
            btn_c.connect("clicked", lambda *_: dlg.close())
            btn_j = Gtk.Button(label="Connect")
            btn_j.add_css_class("suggested-action")
            def do_connect(*_):
                s = ssid_entry.get_text().strip()
                p = pwd_entry.get_text()
                dlg.close()
                if not s:
                    return
                def run_nm():
                    cmd = ["nmcli", "dev", "wifi", "connect", s]
                    if p:
                        cmd.extend(["password", p])
                    if hidden:
                        cmd.extend(["hidden", "yes"])
                    subprocess.run(cmd, capture_output=True)
                    GLib.idle_add(refresh_net_icon)
                threading.Thread(target=run_nm, daemon=True).start()
            btn_j.connect("clicked", do_connect)
            pwd_entry.connect("activate", do_connect)
            btn_row.append(btn_c)
            btn_row.append(btn_j)
            vbox.append(btn_row)
            dlg.set_child(vbox)
            dlg.present()

        btn_hidden.connect("clicked", lambda *_: prompt_wifi_dialog("", True))

        def _sync_wifi_switch(*_):
            if getattr(wifi_switch, "_syncing", False):
                return
            state = "on" if wifi_switch.get_active() else "off"
            subprocess.Popen(["nmcli", "radio", "wifi", state])
            GLib.timeout_add(800, lambda: (populate_wifi_popover(), False)[1])

        wifi_switch.connect("notify::active", _sync_wifi_switch)

        def refresh_net_icon():
            try:
                out = subprocess.check_output(["nmcli", "-t", "-f", "TYPE,STATE,CONNECTION", "dev", "status"], text=True, timeout=2)
                eth_conn = False
                wifi_conn = False
                for line in out.splitlines():
                    parts = line.split(":")
                    if len(parts) >= 2:
                        if parts[0] == "ethernet" and parts[1] == "connected":
                            eth_conn = True
                        elif parts[0] == "wifi" and parts[1] == "connected":
                            wifi_conn = True
                if eth_conn:
                    net_set("wired")
                elif wifi_conn:
                    net_set("wifi")
                else:
                    net_set("off")
            except Exception:
                pass
            return True

        def populate_wifi_popover():
            while True:
                c = wifi_list.get_first_child()
                if not c:
                    break
                wifi_list.remove(c)
            try:
                d_out = subprocess.check_output(["nmcli", "-t", "-f", "TYPE,STATE,CONNECTION", "dev", "status"], text=True, timeout=2)
                eth_name = ""
                for line in d_out.splitlines():
                    p = line.split(":")
                    if len(p) >= 3 and p[0] == "ethernet" and p[1] == "connected":
                        eth_name = p[2] or "Connected"
                        break
                eth_status_lbl.set_visible(bool(eth_name))
                if eth_name:
                    eth_status_lbl.set_text(f"Ethernet — {eth_name}")
            except Exception:
                eth_status_lbl.set_visible(False)

            try:
                r_out = subprocess.check_output(["nmcli", "radio", "wifi"], text=True, timeout=2).strip()
                wifi_switch._syncing = True
                wifi_switch.set_active(r_out == "enabled")
                wifi_switch._syncing = False
            except Exception:
                pass

            try:
                w_out = subprocess.check_output(["nmcli", "-t", "-f", "IN-USE,SSID,SIGNAL,SECURITY", "dev", "wifi", "list"], text=True, timeout=4)
                seen = set()
                for line in w_out.splitlines():
                    parts = line.split(":")
                    if len(parts) < 4:
                        continue
                    in_use = parts[0].strip() == "*"
                    ssid = parts[1].strip()
                    sig = parts[2].strip()
                    sec = parts[3].strip()
                    if not ssid or ssid in seen:
                        continue
                    seen.add(ssid)
                    row_btn = Gtk.Button()
                    row_btn.add_css_class("flat")
                    rbox = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)
                    w_ico = Gtk.Image.new_from_icon_name("network-wireless-signal-excellent-symbolic" if int(sig or 0) > 60 else "network-wireless-signal-ok-symbolic")
                    w_ico.set_pixel_size(14)
                    rbox.append(w_ico)
                    lbl = Gtk.Label(label=ssid, halign=Gtk.Align.START, hexpand=True)
                    rbox.append(lbl)
                    if sec and sec != "--":
                        l_ico = Gtk.Image.new_from_icon_name("network-wireless-encrypted-symbolic")
                        l_ico.set_pixel_size(12)
                        rbox.append(l_ico)
                    if in_use:
                        c_ico = Gtk.Image.new_from_icon_name("object-select-symbolic")
                        c_ico.set_pixel_size(14)
                        rbox.append(c_ico)
                    row_btn.set_child(rbox)
                    def on_net_click(_b, s=ssid, secured=bool(sec and sec != "--"), active=in_use):
                        if active:
                            net_pop.popdown()
                            return
                        if not secured:
                            net_pop.popdown()
                            threading.Thread(target=lambda: (subprocess.run(["nmcli", "dev", "wifi", "connect", s], capture_output=True), GLib.idle_add(refresh_net_icon)), daemon=True).start()
                        else:
                            # Try saved connection first, else ask password
                            res = subprocess.run(["nmcli", "con", "up", s], capture_output=True)
                            if res.returncode == 0:
                                net_pop.popdown()
                                refresh_net_icon()
                            else:
                                prompt_wifi_dialog(s, False)
                    row_btn.connect("clicked", on_net_click)
                    wifi_list.append(row_btn)
            except Exception:
                wifi_list.append(Gtk.Label(label="Scanning networks…"))

        net_pop.connect("show", lambda *_: populate_wifi_popover())
        refresh_net_icon()
        GLib.timeout_add_seconds(5, refresh_net_icon)
        right_box.append(net_btn)

        # Keyboard selector (NO pill, icon + text only, opens popup)
        kb_btn = Gtk.MenuButton()
        kb_btn.add_css_class("unified-kb-btn")
        kb_btn.set_focusable(False)
        kb_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=4)
        kb_lbl = Gtk.Label(label="ES")
        kb_lbl.add_css_class("unified-top-bar-text")
        kb_box.append(kb_lbl)
        kb_btn.set_child(kb_box)

        kb_pop = Gtk.Popover()
        kb_pop.set_has_arrow(False)
        kb_pop_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=2)
        kb_pop_box.set_margin_top(6)
        kb_pop_box.set_margin_bottom(6)
        kb_pop_box.set_margin_start(6)
        kb_pop_box.set_margin_end(6)
        for code, title in [
            ("es", "Spanish (ES)"),
            ("us", "English (US)"),
            ("latam", "Spanish (LatAm)"),
            ("gb", "English (UK)"),
            ("fr", "French (FR)"),
            ("de", "German (DE)"),
            ("it", "Italian (IT)"),
            ("pt", "Portuguese (PT)"),
        ]:
            k_item = Gtk.Button(label=title)
            k_item.add_css_class("flat")
            k_item.connect("clicked", lambda _b, c=code: (
                kb_lbl.set_text(c.upper()),
                subprocess.Popen(["setxkbmap", c]),
                kb_pop.popdown(),
            ))
            kb_pop_box.append(k_item)
        kb_pop.set_child(kb_pop_box)
        kb_btn.set_popover(kb_pop)
        right_box.append(kb_btn)

        # Live Clock
        clock_lbl = Gtk.Label()
        clock_lbl.add_css_class("unified-top-bar-text")
        def update_clock():
            clock_lbl.set_text(time.strftime("%a %e %b  %H:%M"))
            return True
        update_clock()
        GLib.timeout_add_seconds(15, update_clock)
        right_box.append(clock_lbl)

        top_bar.append(right_box)
        return top_bar

    def add_utility_row(self, listbox, action_id, title, desc, icon_name):
        row = Gtk.ListBoxRow()
        row.action_id = action_id
        
        row_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=16)
        row_box.add_css_class("utility-row-box")
        
        icon_img = self.create_row_icon(icon_name)
        row_box.append(icon_img)
        
        text_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=2)
        text_box.set_valign(Gtk.Align.CENTER)
        
        title_lbl = Gtk.Label(label=title)
        title_lbl.add_css_class("utility-title-lbl")
        title_lbl.set_halign(Gtk.Align.START)
        text_box.append(title_lbl)
        
        desc_lbl = Gtk.Label(label=desc)
        desc_lbl.add_css_class("utility-desc-lbl")
        desc_lbl.set_halign(Gtk.Align.START)
        desc_lbl.set_wrap(True)
        text_box.append(desc_lbl)
        
        row_box.append(text_box)
        row.set_child(row_box)
        listbox.append(row)

    def build_utilities_screen(self):
        screen_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=12)
        screen_box.set_valign(Gtk.Align.CENTER)
        
        # DEMO MODE banner (visible on the first screen)
        if "DEMO_MODE" in os.environ:
            demo_banner = Gtk.Label(label="⚠ DEMO MODE — No changes will be made to your system")
            demo_banner.add_css_class("demo-banner")
            demo_banner.set_halign(Gtk.Align.CENTER)
            screen_box.append(demo_banner)
        
        self.listbox = Gtk.ListBox()
        self.listbox.set_selection_mode(Gtk.SelectionMode.SINGLE)
        self.listbox.connect("row-selected", self.on_utility_row_selected)
        screen_box.append(self.listbox)
        
        self.add_utility_row(self.listbox, "install", "Install Pulsar OS", 
                             "Install a fresh copy of Pulsar OS onto your computer.", "installer")
        self.add_utility_row(self.listbox, "wifi", "Configure Wi-Fi",
                             "Connect to a wireless network or manage network settings.", "wifi-symbolic")
        self.add_utility_row(self.listbox, "safari", "Seafari", 
                             "Browse the web to get help with your computer.", "safari")
        self.add_utility_row(self.listbox, "disk", "Disk Utility", 
                             "Repair or manage storage drives using Disk Utility.", "disk")
        self.add_utility_row(self.listbox, "root_terminal", "Root Terminal",
                             "Open an elevated root terminal shell for advanced tasks.", "terminal")
                             
        bottom_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL)
        bottom_box.set_margin_top(12)
        
        spacer = Gtk.Box()
        spacer.set_hexpand(True)
        bottom_box.append(spacer)
        
        self.btn_continue = Gtk.Button(label="Continue")
        self.btn_continue.add_css_class("suggested-action")
        self.btn_continue.set_sensitive(False)
        self.btn_continue.connect("clicked", self.on_utility_continue_clicked)
        bottom_box.append(self.btn_continue)
        
        screen_box.append(bottom_box)
        # Installing is the main action: preselected (highlighted) so the user only has to press Continue
        self.listbox.select_row(self.listbox.get_row_at_index(0))
        self.stack.add_named(screen_box, "utilities")

    def on_utility_row_selected(self, listbox, row):
        if row is not None:
            self.selected_action = row.action_id
            self.btn_continue.set_sensitive(True)

    def _get_real_user(self):
        import pwd

        # 1. Check environment variables set by pkexec/sudo
        for var in ("SUDO_USER", "PKEXEC_UID"):
            val = os.environ.get(var)
            if val:
                if var == "PKEXEC_UID":
                    try:
                        return pwd.getpwuid(int(val)).pw_name
                    except (KeyError, ValueError):
                        pass
                elif val != "root":
                    return val

        # 2. Check active systemd runtime sessions (/run/user/<uid>)
        if os.path.exists("/run/user"):
            try:
                for entry in sorted(os.listdir("/run/user")):
                    if entry.isdigit() and int(entry) >= 1000:
                        try:
                            return pwd.getpwuid(int(entry)).pw_name
                        except Exception:
                            pass
            except Exception:
                pass

        # 3. Walk /proc to find the first non-root, non-this-process UID
        my_pid = os.getpid()
        my_uid = os.getuid()
        try:
            for entry in sorted(os.listdir("/proc")):
                if not entry.isdigit() or int(entry) == my_pid:
                    continue
                try:
                    with open(f"/proc/{entry}/status") as f:
                        for line in f:
                            if line.startswith("Uid:"):
                                uid = int(line.split()[1])
                                if uid >= 1000 and uid != my_uid:
                                    return pwd.getpwuid(uid).pw_name
                                break
                except (FileNotFoundError, PermissionError, IndexError):
                    continue
        except FileNotFoundError:
            pass

        # 4. Fallback: owner of the XDG_RUNTIME_DIR
        xdg = os.environ.get("XDG_RUNTIME_DIR", "")
        if xdg and xdg.startswith("/run/user/"):
            try:
                uid = int(xdg.split("/")[3])
                if uid >= 1000:
                    return pwd.getpwuid(uid).pw_name
            except (KeyError, ValueError, IndexError):
                pass

        # 5. Fallback: check /home for users
        try:
            for u in ("live", "pulsar", "pepe"):
                if os.path.isdir(f"/home/{u}"):
                    return u
        except Exception:
            pass

        return None

    def _popen_as_user(self, cmd):
        user = self._get_real_user()
        if user:
            import pwd
            try:
                user_info = pwd.getpwnam(user)
                uid = user_info.pw_uid
                gid = user_info.pw_gid
                home = user_info.pw_dir
            except Exception:
                uid = 1000
                gid = 1000
                home = f"/home/{user}"

            user_runtime = f"/run/user/{uid}"
            if not os.path.exists(user_runtime):
                try:
                    os.makedirs(user_runtime, mode=0o700, exist_ok=True)
                    os.chown(user_runtime, uid, gid)
                except Exception:
                    pass
            display = os.environ.get("DISPLAY", ":0")
            wayland = os.environ.get("WAYLAND_DISPLAY", "")
            xauth = os.environ.get("XAUTHORITY", "")

            env_parts = [
                f"HOME={home}",
                f"USER={user}",
                f"LOGNAME={user}",
                f"DISPLAY={display}",
            ]
            if os.path.exists(user_runtime):
                env_parts.append(f"XDG_RUNTIME_DIR={user_runtime}")
                bus_path = f"{user_runtime}/bus"
                if os.path.exists(bus_path):
                    env_parts.append(f"DBUS_SESSION_BUS_ADDRESS=unix:path={bus_path}")
            elif os.environ.get("XDG_RUNTIME_DIR"):
                env_parts.append(f"XDG_RUNTIME_DIR={os.environ.get('XDG_RUNTIME_DIR')}")

            if wayland:
                env_parts.append(f"WAYLAND_DISPLAY={wayland}")
            if xauth:
                env_parts.append(f"XAUTHORITY={xauth}")

            # Allow local connections in X11/XWayland
            try:
                subprocess.run(["xhost", f"+SI:localuser:{user}"], capture_output=True, timeout=1)
                subprocess.run(["xhost", "+local:"], capture_output=True, timeout=1)
            except Exception:
                pass

            env_str = " ".join(env_parts)
            escaped_cmd = cmd.replace("'", "'\\''")
            full_cmd = f"sudo -u {user} env {env_str} bash -c '{escaped_cmd}'"
            subprocess.Popen(full_cmd, shell=True)
        else:
            subprocess.Popen(cmd, shell=True)

    def on_utility_continue_clicked(self, btn):
        if not self.selected_action:
            return
            
        if self.selected_action == "backup":
            subprocess.Popen("pulsaros-flashback-machine gui || pulsaros-flashback-machine || python3 /usr/share/pulsaros-flashback-machine/cli.py gui", shell=True)
        elif self.selected_action == "try_live":
            self.on_try_live_clicked(btn)
        elif self.selected_action == "install":
            if self._is_uefi_grub_incompatible():
                self.stack.set_visible_child_name("install_uefi_incompatible")
            else:
                self.stack.set_visible_child_name("install_welcome")
        elif self.selected_action == "wifi":
            self._popen_as_user("nm-connection-editor || x-terminal-emulator -e nmtui || gnome-control-center wifi")
        elif self.selected_action == "safari":
            self._popen_as_user("MOZ_DISABLE_CONTENT_SANDBOX=1 seafari || seafari")
        elif self.selected_action == "disk":
            subprocess.Popen("gparted || pkexec gparted || gnome-disks || gnome-disk-utility", shell=True)
        elif self.selected_action in ("manage_app_suites", "upgrade_next_apps"):
            self._show_manage_app_suites_dialog()
        elif self.selected_action == "packages":
            self.install_extra_packages = True
            self.install_broadcom = False
            self._show_packages_selection_screen(return_screen="utilities")
        elif self.selected_action == "drivers":
            self.install_extra_packages = False
            self.install_broadcom = True
            self._show_drivers_selection_screen(return_screen="utilities")
        elif self.selected_action == "root_terminal":
            subprocess.Popen(["/usr/bin/lxterminal", "-t", "Root Terminal", "-e", "/bin/bash"])
        elif self.selected_action == "logs":
            self._open_logs_viewer()

    def _show_manage_app_suites_dialog(self):
        """Show a clean OOTB-style modal to select desktop app suite or coexistence."""
        dlg = Gtk.Window(
            transient_for=self,
            modal=True,
            title="Manage Desktop Apps & Packs",
            resizable=False,
        )
        dlg.set_default_size(480, -1)
        dlg.add_css_class("modal-white-window")

        card = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=14)
        card.add_css_class("apple-box")
        card.set_margin_top(20)
        card.set_margin_bottom(20)
        card.set_margin_start(22)
        card.set_margin_end(22)

        hdr = Gtk.Label(label="Manage Desktop Apps & Packs")
        hdr.add_css_class("welcome-title")
        hdr.set_halign(Gtk.Align.START)
        card.append(hdr)

        sub = Gtk.Label(label="Choose which desktop application experience to configure:")
        sub.add_css_class("welcome-subtitle")
        sub.set_halign(Gtk.Align.START)
        sub.set_wrap(True)
        card.append(sub)

        list_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        suites = [
            ("pulsar_next", "Pulsar Next Suite", "Files, System Settings, and Activity Monitor (Default)", True),
            ("standard_gnome", "Standard GNOME Suite", "Nautilus, GNOME Settings, and System Monitor", False),
            ("both", "Keep Both Suites", "Pulsar Next and Standard GNOME side-by-side", False),
            ("reinstall", "Repair Current Suite", "Reinstall and repair the active desktop suite", False),
        ]

        check_group_leader = None
        suite_checks = {}

        for suite_id, suite_title, suite_desc, is_default in suites:
            row_btn = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=12)
            row_btn.add_css_class("mode-card")

            check = Gtk.CheckButton()
            if check_group_leader is None:
                check_group_leader = check
            else:
                check.set_group(check_group_leader)
            check.set_active(is_default)
            check.set_valign(Gtk.Align.CENTER)
            row_btn.append(check)

            txt_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=2)
            txt_box.set_hexpand(True)
            t_lbl = Gtk.Label(label=suite_title, halign=Gtk.Align.START)
            t_lbl.add_css_class("mode-title")
            d_lbl = Gtk.Label(label=suite_desc, halign=Gtk.Align.START, wrap=True)
            d_lbl.add_css_class("mode-desc")
            txt_box.append(t_lbl)
            txt_box.append(d_lbl)
            row_btn.append(txt_box)

            gesture = Gtk.GestureClick()
            gesture.connect("released", lambda _g, _n, _x, _y, chk=check: chk.set_active(True))
            row_btn.add_controller(gesture)

            list_box.append(row_btn)
            suite_checks[suite_id] = check

        card.append(list_box)

        btn_row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=10)
        btn_row.set_halign(Gtk.Align.END)
        btn_row.set_margin_top(6)

        btn_cancel = Gtk.Button(label="Cancel")
        btn_cancel.add_css_class("secondary-action")
        btn_cancel.connect("clicked", lambda *_: dlg.destroy())

        btn_apply = Gtk.Button(label="Apply Changes")
        btn_apply.add_css_class("suggested-action")

        def on_apply(*_):
            selected_suite = "pulsar_next"
            for s_id, chk in suite_checks.items():
                if chk.get_active():
                    selected_suite = s_id
                    break
            dlg.destroy()
            self.progress_subtitle.set_label(f"Configuring desktop suite ({selected_suite})...")
            self.target_disk_name_lbl.set_label("Pulsar Desktop Experience")
            self.image.set_visible(True)
            self.title_label.set_visible(True)
            self.stack.set_visible_child_name("install_progress")
            threading.Thread(target=self._manage_app_suites_backend, args=(selected_suite,), daemon=True).start()

        btn_apply.connect("clicked", on_apply)
        btn_row.append(btn_cancel)
        btn_row.append(btn_apply)
        card.append(btn_row)

        dlg.set_child(card)
        dlg.present()

    def _manage_app_suites_backend(self, suite_mode="pulsar_next"):
        """Install or reconfigure desktop app suites on an existing system or running installation."""
        import datetime
        os.makedirs("/var/log/pulsaros", exist_ok=True)
        log_file = "/var/log/pulsaros/app_suites.log"
        try:
            with open(log_file, "w") as lf:
                lf.write(f"{datetime.datetime.now()} - Desktop suite configuration started (suite={suite_mode})\n")

            def log_msg(msg):
                ts = datetime.datetime.now().strftime("%H:%M:%S")
                line = f"[{ts}] {msg}"
                with open(log_file, "a") as lf:
                    lf.write(line + "\n")
                _safe_console_print(msg)
                GLib.idle_add(self.append_log, line)

            GLib.idle_add(self.update_progress, 0.05, "Detecting target system...")

            # Check if running in live ISO or directly on installed system
            is_live = os.path.exists("/run/archiso") or os.path.exists("/live") or os.path.exists("/opt/pulsar-pkgs")
            target_root = ""
            mounted_here = False

            if is_live:
                candidate_parts = []
                for p in ["/dev/disk/by-label/PULSAR_OS", "/dev/disk/by-label/root"]:
                    if os.path.exists(p):
                        candidate_parts.append(os.path.realpath(p))
                if not candidate_parts:
                    res = subprocess.run(["lsblk", "-rno", "PATH,FSTYPE,LABEL"], capture_output=True, text=True)
                    for line in res.stdout.splitlines():
                        parts = line.split()
                        if len(parts) >= 2 and parts[1] in ("ext4", "btrfs", "xfs"):
                            if "PULSAR" in line.upper() or "ARCH" in line.upper() or len(parts) < 3:
                                candidate_parts.append(parts[0])

                if candidate_parts:
                    target_part = candidate_parts[0]
                    log_msg(f"Target system partition found: {target_part}")
                    os.makedirs("/mnt", exist_ok=True)
                    if not os.path.ismount("/mnt"):
                        subprocess.run(["mount", target_part, "/mnt"], check=True)
                        mounted_here = True
                    target_root = "/mnt"
                else:
                    log_msg("Running directly on host system.")
                    target_root = ""
            else:
                target_root = ""

            prefix = ["chroot", target_root] if target_root else []

            is_arch = os.path.exists(os.path.join(target_root, "etc/pacman.conf")) if target_root else os.path.exists("/etc/pacman.conf")
            is_debian = os.path.exists(os.path.join(target_root, "etc/apt/sources.list")) if target_root else os.path.exists("/etc/apt/sources.list")

            next_pkgs = ["pulsar-files", "video-player", "system-settings", "system-monitor", "calculator"]
            gnome_pkgs = ["nautilus", "totem", "gnome-control-center", "gnome-system-monitor"]

            if is_arch:
                if suite_mode == "pulsar_next":
                    log_msg("Switching to Pulsar Next suite...")
                    GLib.idle_add(self.update_progress, 0.20, "Removing conflicting classic apps if needed...")
                    subprocess.run(prefix + ["pacman", "-Rdd", "--noconfirm"] + gnome_pkgs, capture_output=True)
                    to_install = next_pkgs
                elif suite_mode == "standard_gnome":
                    log_msg("Switching to Standard GNOME suite...")
                    GLib.idle_add(self.update_progress, 0.20, "Removing Pulsar Next apps...")
                    subprocess.run(prefix + ["pacman", "-Rdd", "--noconfirm"] + next_pkgs, capture_output=True)
                    to_install = gnome_pkgs
                elif suite_mode == "both":
                    log_msg("Installing both Pulsar Next and Standard GNOME suites side-by-side...")
                    GLib.idle_add(self.update_progress, 0.20, "Configuring dual desktop suites...")
                    to_install = next_pkgs + gnome_pkgs
                else:  # reinstall
                    log_msg("Reinstalling and repairing desktop packages...")
                    to_install = next_pkgs + gnome_pkgs

                GLib.idle_add(self.update_progress, 0.40, "Checking for local packages...")
                candidate_dirs = [
                    "/run/archiso/bootmnt/packages",
                    "/opt/pulsar-pkgs",
                    "/live/image/packages",
                    "/tmp/packages",
                    "/var/cache/pacman/pkg",
                ]
                local_files = []
                for cd in candidate_dirs:
                    if os.path.isdir(cd):
                        for f in glob.glob(f"{cd}/*.pkg.tar.zst"):
                            bname = os.path.basename(f)
                            for np in to_install:
                                if bname.startswith(f"{np}-"):
                                    local_files.append(f)

                if local_files:
                    GLib.idle_add(self.update_progress, 0.60, f"Installing {len(local_files)} local package(s)...")
                    if target_root:
                        staged_dir = "/mnt/tmp/pulsar-desktop-pkgs"
                        os.makedirs(staged_dir, exist_ok=True)
                        chroot_paths = []
                        for lf in local_files:
                            dst = os.path.join(staged_dir, os.path.basename(lf))
                            shutil.copy2(lf, dst)
                            chroot_paths.append(f"/tmp/pulsar-desktop-pkgs/{os.path.basename(lf)}")
                        subprocess.run(["chroot", "/mnt", "pacman", "-U", "--noconfirm", "--needed", "--overwrite", "*"] + chroot_paths, capture_output=True)
                        shutil.rmtree(staged_dir, ignore_errors=True)
                    else:
                        subprocess.run(["pacman", "-U", "--noconfirm", "--needed", "--overwrite", "*"] + local_files, capture_output=True)

                GLib.idle_add(self.update_progress, 0.80, "Ensuring all packages installed from repository...")
                subprocess.run(prefix + ["pacman", "-Sy", "--noconfirm", "--needed", "--overwrite", "*"] + to_install, capture_output=True)

            elif is_debian:
                if suite_mode == "pulsar_next":
                    log_msg("Removing classic GNOME applications via apt...")
                    GLib.idle_add(self.update_progress, 0.20, "Configuring Next suite...")
                    subprocess.run(prefix + ["apt-get", "remove", "-y", "--purge"] + gnome_pkgs, capture_output=True)
                    to_install = next_pkgs
                elif suite_mode == "standard_gnome":
                    log_msg("Configuring GNOME suite via apt...")
                    GLib.idle_add(self.update_progress, 0.20, "Removing Next applications...")
                    subprocess.run(prefix + ["apt-get", "remove", "-y", "--purge"] + next_pkgs, capture_output=True)
                    to_install = gnome_pkgs
                else:
                    to_install = next_pkgs + gnome_pkgs

                GLib.idle_add(self.update_progress, 0.60, "Installing packages via apt...")
                subprocess.run(prefix + ["apt-get", "update"], capture_output=True)
                subprocess.run(prefix + ["apt-get", "install", "-y", "--reinstall"] + to_install, capture_output=True)

            # Ensure portal environment variables
            log_msg("Configuring GTK_USE_PORTAL=1...")
            env_file = os.path.join(target_root, "etc/environment") if target_root else "/etc/environment"
            try:
                content = ""
                if os.path.exists(env_file):
                    with open(env_file, "r") as ef:
                        content = ef.read()
                if "GTK_USE_PORTAL=1" not in content:
                    with open(env_file, "a") as ef:
                        ef.write("\nGTK_USE_PORTAL=1\n")
            except Exception as e:
                log_msg(f"Notice: {e}")

            if mounted_here:
                log_msg("Unmounting target system...")
                subprocess.run(["sync"])
                subprocess.run(["umount", "-R", "/mnt"], capture_output=True)

            log_msg("✅ Desktop configuration completed successfully!")
            GLib.idle_add(self.update_progress, 1.0, "Configuration completed successfully!")
            GLib.idle_add(self.on_installation_completed)

        except Exception as err:
            log_msg(f"ERROR: Configuration failed: {err}")
            GLib.idle_add(self.on_installation_failed, f"Configuration failed: {err}")

    def _show_install_packages_dialog(self):
        """Show a confirmation dialog before installing extra packages."""
        dialog = Adw.MessageDialog(
            transient_for=self,
            heading="Install Extra Packages",                body=(
                    "This will install the full set of packages that were excluded\n"
                    "from the minimal ISO:\n\n"
                    "• Pulsar OS components (always installed): hblock, Firewall, VPN,\n"
                    "  Cloud, Flashback Machine, Flydrop, Feedback, What's New, DriverMan\n"
                    "• Docker\n• Full firmware (GPU, audio)\n• VM guest tools\n"
                    "• Multimedia apps (VLC, Totem)\n• NVIDIA drivers\n• GNOME apps\n\n"
                    "⚠️ <b>Internet connection required</b> (WiFi or Ethernet).\n"
                    "The system will be mounted and packages installed via pacman."
                ),
        )
        dialog.set_body_use_markup(True)
        dialog.add_response("cancel", "Cancel")
        dialog.add_response("install", "Install Packages")
        dialog.set_response_appearance("install", Adw.ResponseAppearance.SUGGESTED)
        dialog.set_response_appearance("cancel", Adw.ResponseAppearance.DEFAULT)

        def on_response(d, resp):
            d.destroy()
            if resp == "install":
                self._start_package_installation()

        dialog.connect("response", on_response)
        dialog.present()

    def _get_selected_packages_info(self, is_arch=True):
        if getattr(self, "is_offline_install", False):
            return {
                "pkgs": [],
                "aur_pkgs": [],
                "install_onlyoffice": False,
                "install_hidamari": False,
                "install_macos": False,
                "install_cups": False,
                "install_pulsar_windows": False,
            }

        pkgs = []
        aur_pkgs = []
        install_onlyoffice = False
        install_hidamari = False
        install_cups = False
        install_pulsar_windows = False

        for item in EXTRA_PACKAGES_ITEMS:
            item_id = item["id"]
            if self.packages_selected.get(item_id, False):
                if item.get("is_flatpak_onlyoffice"):
                    install_onlyoffice = True
                if item.get("is_flatpak_hidamari"):
                    install_hidamari = True
                if item.get("is_cups"):
                    install_cups = True
                if item.get("is_pulsar_windows"):
                    install_pulsar_windows = True

                if is_arch:
                    for p in item.get("arch_pkgs", []):
                        if item.get("is_pulsar_windows"):
                            continue
                        if p not in pkgs:
                            pkgs.append(p)
                    for ap in item.get("arch_aur_pkgs", []):
                        if ap not in aur_pkgs:
                            aur_pkgs.append(ap)
                else:
                    for p in item.get("debian_pkgs", []):
                        if item.get("is_pulsar_windows"):
                            continue
                        if p not in pkgs:
                            pkgs.append(p)

        # Desktop Application Suite selection:
        suite = getattr(self, "selected_app_suite", "pulsar_next")
        if suite == "pulsar_next":
            for next_app in ["pulsar-files", "video-player", "system-settings", "system-monitor", "calculator"]:
                if next_app not in pkgs:
                    pkgs.append(next_app)
            for gnome_app in ["gnome-system-monitor", "totem", "nautilus", "gnome-control-center"]:
                if gnome_app in pkgs:
                    pkgs.remove(gnome_app)
        elif suite == "gnome_classic":
            for next_app in ["pulsar-files", "video-player", "system-settings", "system-monitor", "calculator"]:
                if next_app in pkgs:
                    pkgs.remove(next_app)
            for gnome_app in ["gnome-control-center", "nautilus", "totem", "gnome-system-monitor"]:
                if gnome_app not in pkgs:
                    pkgs.append(gnome_app)

        return {
            "pkgs": pkgs,
            "aur_pkgs": aur_pkgs,
            "install_onlyoffice": install_onlyoffice,
            "install_hidamari": install_hidamari,
            "install_cups": install_cups,
            "install_pulsar_windows": install_pulsar_windows,
        }

    def _get_selected_drivers_info(self, is_arch=True):
        pkgs = []
        for item in DRIVER_ITEMS:
            item_id = item["id"]
            if self.drivers_selected.get(item_id, True):
                if is_arch:
                    for p in item.get("arch_pkgs", []):
                        if p not in pkgs:
                            pkgs.append(p)
                else:
                    for p in item.get("debian_pkgs", []):
                        if p not in pkgs:
                            pkgs.append(p)
        return {
            "pkgs": pkgs,
            "broadcom": self.drivers_selected.get("broadcom", False),
            "nvidia": self.drivers_selected.get("nvidia", False),
            "firmware": self.drivers_selected.get("firmware", False),
            "vm_tools": self.drivers_selected.get("vm_tools", False),
        }

    def _start_package_installation(self):
        """Switch to the progress screen and install extra packages in a thread."""
        self.progress_subtitle.set_label("Installing extra packages on the installed system.")
        self.target_disk_name_lbl.set_label("Extra Packages")
        self.image.set_visible(True)
        self.title_label.set_visible(True)
        self.stack.set_visible_child_name("install_progress")
        threading.Thread(target=self._packages_installation_backend, daemon=True).start()

    def _start_driver_installation(self):
        """Switch to the progress screen and install hardware drivers in a thread."""
        self.progress_subtitle.set_label("Installing hardware drivers on the installed system.")
        self.target_disk_name_lbl.set_label("Hardware Drivers")
        self.image.set_visible(True)
        self.title_label.set_visible(True)
        self.stack.set_visible_child_name("install_progress")
        threading.Thread(target=self._driver_installation_backend, daemon=True).start()

    def _driver_installation_backend(self):
        """Install hardware drivers directly on the running system."""
        import datetime
        os.makedirs("/var/log/pulsaros", exist_ok=True)
        try:
            os.chmod("/var/log/pulsaros", 0o755)
        except Exception:
            pass
        log_file = "/var/log/pulsaros/drivers.log"
        try:
            with open(log_file, "w") as lf:
                lf.write(f"{datetime.datetime.now()} - Hardware driver installation started\n")

            def log_msg(msg):
                ts = datetime.datetime.now().strftime("%H:%M:%S")
                line = f"[{ts}] {msg}"
                with open(log_file, "a") as lf:
                    lf.write(line + "\n")
                try:
                    with open("/tmp/pulsaros-drivers.log", "a") as tf:
                        tf.write(line + "\n")
                except Exception:
                    pass
                _safe_console_print(msg)
                GLib.idle_add(self.append_log, line)

            # ── Detect distro ──
            GLib.idle_add(self.update_progress, 0.05, "Detecting system type...")
            is_arch = detect_target_is_arch()
            is_debian = (not is_arch) and (os.path.exists("/etc/apt/sources.list") or os.path.exists("/etc/apt/sources.list.d"))

            if is_arch:
                log_msg("Detected Arch Linux system — using pacman")
            elif is_debian:
                log_msg("Detected Debian system — using apt")
            else:
                log_msg("ERROR: Cannot detect system type (no pacman.conf or apt sources)")
                GLib.idle_add(self.on_installation_failed, "Cannot detect system type. Is Pulsar OS installed?")
                return

            driver_info = self._get_selected_drivers_info(is_arch=is_arch)
            packages = driver_info["pkgs"]

            if not packages:
                log_msg("No drivers selected for installation.")
                GLib.idle_add(self.update_progress, 1.0, "No drivers selected.")
                GLib.idle_add(self.on_installation_completed)
                return

            if is_arch:
                GLib.idle_add(self.update_progress, 0.15, "Syncing package databases...")
                log_msg("Syncing package databases...")
                subprocess.run(["pkexec", "pacman", "-Sy", "--noconfirm"], capture_output=True, text=True)

                GLib.idle_add(self.update_progress, 0.30, f"Installing {len(packages)} driver packages...")
                log_msg(f"Installing {len(packages)} driver packages via pacman: {', '.join(packages)}")
                install_cmd = ["pkexec", "pacman", "-S", "--noconfirm", "--needed"] + packages
                proc = subprocess.Popen(install_cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, bufsize=1)
                _buf = ""
                while True:
                    ch = proc.stdout.read(1)
                    if not ch:
                        break
                    if ch in ('\r', '\n'):
                        line = _buf.strip()
                        _buf = ""
                        if not line:
                            continue
                        log_msg(f"  pacman: {line}")
                        m_dl = re.search(r"(\d+)%", line)
                        if m_dl and '[#' in line:
                            pct = int(m_dl.group(1))
                            frac = 0.30 + (pct / 100.0) * 0.35
                            GLib.idle_add(self.update_progress, frac, f"Downloading drivers: {pct}%")
                        m_inst = re.search(r"\((\d+)/(\d+)\)\s+installing\s+", line)
                        if m_inst:
                            cur, total = int(m_inst.group(1)), int(m_inst.group(2))
                            frac = 0.65 + (cur / total) * 0.30
                            GLib.idle_add(self.update_progress, frac, f"Installing driver {cur}/{total}")
                    else:
                        _buf += ch
                proc.wait()
                if proc.returncode != 0:
                    log_msg(f"WARNING: pacman finished with code {proc.returncode}")
                else:
                    log_msg("All selected driver packages installed successfully.")

            elif is_debian:
                GLib.idle_add(self.update_progress, 0.10, "Updating package lists...")
                log_msg("Running apt-get update...")
                subprocess.run(["pkexec", "apt-get", "update"], capture_output=True, text=True)

                GLib.idle_add(self.update_progress, 0.30, f"Installing {len(packages)} driver packages...")
                log_msg(f"Installing {len(packages)} driver packages via apt: {', '.join(packages)}")
                install_cmd = ["pkexec", "apt-get", "install", "-y", "--no-install-recommends"] + packages
                proc = subprocess.Popen(install_cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, bufsize=1)
                _buf = ""
                while True:
                    ch = proc.stdout.read(1)
                    if not ch:
                        break
                    if ch in ('\r', '\n'):
                        line = _buf.strip()
                        _buf = ""
                        if not line:
                            continue
                        log_msg(f"  apt: {line}")
                        m_inst = re.search(r"(\d+)/(\d+)", line)
                        if m_inst:
                            cur, total = int(m_inst.group(1)), int(m_inst.group(2))
                            frac = 0.30 + (cur / total) * 0.65
                            GLib.idle_add(self.update_progress, frac, f"Installing driver {cur}/{total}")
                    else:
                        _buf += ch
                proc.wait()
                if proc.returncode != 0:
                    log_msg(f"WARNING: apt finished with code {proc.returncode}")
                else:
                    log_msg("All selected driver packages installed successfully.")

            if self._is_intel_mac() and self.drivers_selected.get("apple-macbook", False):
                try:
                    log_msg("Configuring Apple Intel MacBook kernel modules and audio/input quirks...")
                    os.makedirs("/etc/modules-load.d", exist_ok=True)
                    os.makedirs("/etc/modprobe.d", exist_ok=True)
                    mac_modules = (
                        "# Apple Intel MacBook core hardware modules\n"
                        "facetimehd\nuvcvideo\nvideobuf2_core\nvideobuf2_v4l2\nvideobuf2_dma_sg\n"
                        "snd-hda-intel\nsnd-hda-codec-cirrus\nsnd-hda-codec-realtek\n"
                        "btusb\nbcm203x\n"
                        "applesmc\nbcm5974\napplespi\nspi_pxa2xx_platform\nintel_lpss_pci\napple-gmux\n"
                    )
                    with open("/etc/modules-load.d/apple-macbook.conf", "w") as f:
                        f.write(mac_modules)
                    with open("/etc/modprobe.d/50-apple-audio.conf", "w") as f:
                        f.write("options snd-hda-intel model=auto\noptions snd-hda-intel power_save=0\noptions snd-hda-intel power_save_controller=N\noptions snd-hda-intel probe_mask=1\n")
                    with open("/etc/modprobe.d/50-apple-bluetooth.conf", "w") as f:
                        f.write("options btusb enable_autosuspend=0\n")
                    with open("/etc/modprobe.d/50-apple-input.conf", "w") as f:
                        f.write("options hid_apple fnmode=2\noptions hid_apple swap_opt_cmd=1\noptions applespi fnmode=2\n")
                    with open("/etc/modprobe.d/50-apple-camera.conf", "w") as f:
                        f.write("options facetimehd\n")
                    subprocess.run(["systemctl", "enable", "bluetooth.service"], capture_output=True)
                    log_msg("Apple MacBook hardware configuration written.")
                except Exception as m_err:
                    log_msg(f"Notice: Apple MacBook configuration notice: {m_err}")

            GLib.idle_add(self.update_progress, 1.0, "Hardware drivers installed successfully!")
            log_msg("Done! Hardware drivers have been installed.")
            GLib.idle_add(self.on_installation_completed)

        except Exception as err:
            # Report failures without ever raising from the handler itself
            # (an unwritable console/log must not mask the real error).
            try:
                log_msg(f"FAILED: {err}")
            except Exception:
                pass
            GLib.idle_add(self.on_installation_failed, str(err))

    def _packages_installation_backend(self):
        """Install extra packages directly on the running system.

        Detects whether the system is Arch (pacman) or Debian (apt) and
        runs the appropriate package manager.  The app is already running
        on the installed system, so no chroot or mounting is needed.
        pkexec is used for root privileges.
        """
        import datetime
        os.makedirs("/var/log/pulsaros", exist_ok=True)
        try:
            os.chmod("/var/log/pulsaros", 0o755)
        except Exception:
            pass
        log_file = "/var/log/pulsaros/packages.log"
        try:
            with open(log_file, "w") as lf:
                lf.write(f"{datetime.datetime.now()} - Extra package installation started\n")

            def log_msg(msg):
                ts = datetime.datetime.now().strftime("%H:%M:%S")
                line = f"[{ts}] {msg}"
                with open(log_file, "a") as lf:
                    lf.write(line + "\n")
                try:
                    with open("/tmp/pulsaros-packages.log", "a") as tf:
                        tf.write(line + "\n")
                except Exception:
                    pass
                _safe_console_print(msg)
                GLib.idle_add(self.append_log, line)

            # ── Detect distro ──
            GLib.idle_add(self.update_progress, 0.05, "Detecting system type...")
            is_arch = detect_target_is_arch()
            is_debian = (not is_arch) and (os.path.exists("/etc/apt/sources.list") or os.path.exists("/etc/apt/sources.list.d"))

            if is_arch:
                log_msg("Detected Arch Linux system — using pacman")
            elif is_debian:
                log_msg("Detected Debian system — using apt")
            else:
                log_msg("ERROR: Cannot detect system type (no pacman.conf or apt sources)")
                GLib.idle_add(self.on_installation_failed, "Cannot detect system type. Is Pulsar OS installed?")
                return

            pkg_info = self._get_selected_packages_info(is_arch=is_arch)
            packages = pkg_info["pkgs"]
            arch_aur_packages = pkg_info["aur_pkgs"] if is_arch else []

            if is_arch:
                # Ensure Inled repo key is imported
                GLib.idle_add(self.update_progress, 0.10, "Setting up package manager...")
                log_msg("Importing Inled repository key...")
                keyring_cmd = (
                    "mkdir -p /etc/pacman.d/gnupg && "
                    "pacman-key --init 2>/dev/null; "
                    "pacman-key --populate archlinux 2>/dev/null; "
                    "curl -s https://apt.inled.es/archive.key | pacman-key -a - 2>/dev/null; "
                    "pacman-key --lsign-key 89F828A9675B63CD0077CE9965AA57CF36E2018F 2>/dev/null"
                )
                subprocess.run(["pkexec", "bash", "-c", keyring_cmd], capture_output=True, text=True)

                # Sync databases
                GLib.idle_add(self.update_progress, 0.15, "Syncing package databases...")
                log_msg("Syncing package databases...")
                subprocess.run(["pkexec", "pacman", "-Sy", "--noconfirm"], capture_output=True, text=True)

                # Install AUR packages (not in official/Inled repos).
                if arch_aur_packages:
                    log_msg(f"Installing {len(arch_aur_packages)} AUR package(s)...")
                    GLib.idle_add(self.update_progress, 0.18, f"Installing {len(arch_aur_packages)} AUR packages...")
                    aur_helper = None
                    for helper in ("yay", "paru"):
                        if subprocess.run(["which", helper], capture_output=True).returncode == 0:
                            aur_helper = helper
                            break
                    if aur_helper:
                        aur_cmd = [aur_helper, "-S", "--noconfirm", "--needed"] + arch_aur_packages
                        aur_res = subprocess.run(aur_cmd, capture_output=True, text=True, timeout=300)
                        if aur_res.returncode != 0:
                            log_msg(f"WARNING: {aur_helper} failed: {aur_res.stderr.strip()}")
                        else:
                            log_msg(f"AUR packages installed successfully via {aur_helper}.")
                    else:
                        real_user = self._get_real_user() or "root"
                        aur_tmp = "/tmp/pulsaros-aur-build"
                        os.makedirs(aur_tmp, exist_ok=True)
                        for pkg in arch_aur_packages:
                            log_msg(f"Building {pkg} from AUR (no helper available)...")
                            pkg_dir = os.path.join(aur_tmp, pkg)
                            shutil.rmtree(pkg_dir, ignore_errors=True)
                            clone_res = subprocess.run(
                                ["git", "clone", "--depth", "1",
                                 f"https://aur.archlinux.org/{pkg}.git", pkg_dir],
                                 capture_output=True, text=True, timeout=60,
                            )
                            if clone_res.returncode != 0:
                                log_msg(f"WARNING: Could not clone AUR repo for {pkg}: {clone_res.stderr.strip()}")
                                continue
                            build_res = subprocess.run(
                                ["sudo", "-u", real_user, "makepkg", "-s", "--noconfirm",
                                 "--skippgpcheck", "--nocheck"],
                                cwd=pkg_dir, capture_output=True, text=True, timeout=600,
                            )
                            if build_res.returncode != 0:
                                log_msg(f"WARNING: makepkg failed for {pkg}: {build_res.stdout[-200:]}")
                                continue
                            import glob as glob_mod
                            built = glob_mod.glob(os.path.join(pkg_dir, "*.pkg.tar.zst"))
                            if not built:
                                log_msg(f"WARNING: No .pkg.tar.zst found for {pkg} after build.")
                                continue
                            install_res = subprocess.run(
                                ["pkexec", "pacman", "-U", "--noconfirm", built[0]],
                                capture_output=True, text=True, timeout=120,
                            )
                            if install_res.returncode != 0:
                                log_msg(f"WARNING: pacman -U failed for {pkg}: {install_res.stderr.strip()}")
                            else:
                                log_msg(f"{pkg} installed successfully from AUR.")
                        shutil.rmtree(aur_tmp, ignore_errors=True)

                # Install packages with streaming progress
                if packages:
                    GLib.idle_add(self.update_progress, 0.20, f"Installing {len(packages)} packages...")
                    log_msg(f"Installing {len(packages)} extra packages via pacman...")
                    install_cmd = ["pkexec", "pacman", "-S", "--noconfirm", "--needed"] + packages
                    proc = subprocess.Popen(install_cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, bufsize=1)
                    _buf = ""
                    while True:
                        ch = proc.stdout.read(1)
                        if not ch:
                            break
                        if ch in ('\r', '\n'):
                            line = _buf.strip()
                            _buf = ""
                            if not line:
                                continue
                            log_msg(f"  pacman: {line}")
                            m_dl = re.search(r"(\d+)%", line)
                            if m_dl and '[#' in line:
                                pct = int(m_dl.group(1))
                                frac = 0.20 + (pct / 100.0) * 0.40
                                GLib.idle_add(self.update_progress, frac, f"Downloading: {pct}%")
                            m_inst = re.search(r"\((\d+)/(\d+)\)\s+installing\s+", line)
                            if m_inst:
                                cur, total = int(m_inst.group(1)), int(m_inst.group(2))
                                frac = 0.60 + (cur / total) * 0.30
                                GLib.idle_add(self.update_progress, frac, f"Installing {cur}/{total}: {line.split('installing ')[-1]}")
                        else:
                            _buf += ch
                    proc.wait()
                    if proc.returncode != 0:
                        log_msg(f"WARNING: pacman finished with code {proc.returncode}")
                    else:
                        log_msg("Selected extra packages installed successfully.")

                if pkg_info.get("install_pulsar_windows") and not os.path.isfile("/usr/bin/pulsar-windows"):
                    self._install_pulsar_windows_arch(
                        log_msg,
                        ["pkexec", "pacman"],
                        "/tmp/pulsar-windows.pkg.tar.zst",
                    )

            elif is_debian:
                # Update and install with streaming progress
                GLib.idle_add(self.update_progress, 0.10, "Updating package lists...")
                log_msg("Running apt-get update...")
                subprocess.run(["pkexec", "apt-get", "update"], capture_output=True, text=True)

                if packages:
                    GLib.idle_add(self.update_progress, 0.20, f"Installing {len(packages)} packages...")
                    log_msg(f"Installing {len(packages)} extra packages via apt...")
                    install_cmd = ["pkexec", "apt-get", "install", "-y", "--no-install-recommends"] + packages
                    proc = subprocess.Popen(install_cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, bufsize=1)
                    _buf = ""
                    while True:
                        ch = proc.stdout.read(1)
                        if not ch:
                            break
                        if ch in ('\r', '\n'):
                            line = _buf.strip()
                            _buf = ""
                            if not line:
                                continue
                            log_msg(f"  apt: {line}")
                            m_inst = re.search(r"(\d+)/(\d+)", line)
                            if m_inst:
                                cur, total = int(m_inst.group(1)), int(m_inst.group(2))
                                frac = 0.20 + (cur / total) * 0.70
                                GLib.idle_add(self.update_progress, frac, f"Installing {cur}/{total}")
                        else:
                            _buf += ch
                    proc.wait()
                    if proc.returncode != 0:
                        log_msg(f"WARNING: apt finished with code {proc.returncode}")
                    else:
                        log_msg("Selected extra packages installed successfully.")

                if pkg_info.get("install_pulsar_windows") and not os.path.isfile("/usr/bin/pulsar-windows"):
                    self._install_pulsar_windows_debian(
                        log_msg,
                        ["pkexec", "apt-get"],
                        "/tmp/pulsar-windows.deb",
                    )

            if pkg_info["install_cups"]:
                GLib.idle_add(self.update_progress, 0.95, "Enabling print service (CUPS)...")
                try:
                    subprocess.run(
                        ["pkexec", "systemctl", "enable", "--now", "cups.service"],
                        capture_output=True, text=True,
                    )
                    log_msg("CUPS print service enabled.")
                except Exception as cups_err:
                    log_msg(f"WARNING: could not enable CUPS: {cups_err}")

            if pkg_info["install_onlyoffice"]:
                self._install_onlyoffice_flatpak(log_msg, chroot_target=None)
            if pkg_info.get("install_hidamari"):
                self._install_hidamari_flatpak(log_msg, chroot_target=None)
            GLib.idle_add(self.update_progress, 1.0, "Selected packages installed successfully!")
            log_msg("Done! All selected packages have been installed.")
            GLib.idle_add(self.on_installation_completed)

        except Exception as err:
            # Report failures without ever raising from the handler itself
            # (an unwritable console/log must not mask the real error).
            try:
                log_msg(f"FAILED: {err}")
            except Exception:
                pass
            GLib.idle_add(self.on_installation_failed, str(err))

    def _install_onlyoffice_flatpak(self, log_msg, chroot_target=None):
        """Install ONLYOFFICE Desktop Editors from Flathub via Flatpak (best-effort)."""
        mounts_to_clean = []
        if chroot_target:
            prefix = ["chroot", chroot_target]
            # Flatpak strictly requires /proc, /sys, /dev, and /etc/resolv.conf inside the chroot
            for src, tgt in [
                ("/proc", f"{chroot_target}/proc"),
                ("/sys", f"{chroot_target}/sys"),
                ("/dev", f"{chroot_target}/dev"),
                ("/dev/pts", f"{chroot_target}/dev/pts"),
                ("/etc/resolv.conf", f"{chroot_target}/etc/resolv.conf"),
            ]:
                if os.path.exists(src) and os.path.exists(tgt):
                    try:
                        res = subprocess.run(["mountpoint", "-q", tgt])
                        if res.returncode != 0:
                            subprocess.run(["mount", "--bind", src, tgt], check=True)
                            mounts_to_clean.append(tgt)
                    except Exception as m_err:
                        log_msg(f"Notice: bind mount {tgt}: {m_err}")
        else:
            prefix = [] if os.geteuid() == 0 else ["pkexec"]

        flatpak_ok = False
        try:
            log_msg("Configuring Flathub repository...")
            GLib.idle_add(self.update_progress, 0.90, "Setting up Flathub for ONLYOFFICE...")
            subprocess.run(
                prefix + ["flatpak", "remote-add", "--if-not-exists", "--system", "flathub", "https://dl.flathub.org/repo/flathub.flatpakrepo"],
                capture_output=True, text=True, timeout=60,
            )
            log_msg("Installing ONLYOFFICE Desktop Editors from Flathub (Flatpak)...")
            GLib.idle_add(self.update_progress, 0.91, "Installing ONLYOFFICE from Flathub...")
            res = subprocess.run(
                prefix + ["flatpak", "install", "-y", "--noninteractive", "--system", "flathub", "org.onlyoffice.desktopeditors"],
                capture_output=True, text=True, timeout=900,
            )
            if res.returncode != 0:
                log_msg(f"WARNING: ONLYOFFICE flatpak install returned {res.returncode}: {res.stderr.strip()}")
            else:
                log_msg("ONLYOFFICE Desktop Editors installed successfully via Flathub.")
                flatpak_ok = True
        except Exception as e:
            log_msg(f"WARNING: could not install ONLYOFFICE from Flathub: {e}")
        finally:
            for tgt in reversed(mounts_to_clean):
                try:
                    subprocess.run(["umount", "-l", tgt], capture_output=True)
                except Exception:
                    pass

        # If Flatpak succeeded, we are done
        if flatpak_ok:
            return

        # ── Debian native fallback (APT repository & standalone .deb) ──
        is_debian = False
        if chroot_target:
            is_debian = os.path.exists(f"{chroot_target}/etc/debian_version")
        else:
            is_debian = os.path.exists("/etc/debian_version")

        if is_debian:
            log_msg("Debian detected: attempting ONLYOFFICE installation via official APT repository...")
            GLib.idle_add(self.update_progress, 0.91, "Configuring ONLYOFFICE APT repository...")
            apt_pref = ["chroot", chroot_target, "apt-get"] if chroot_target else ([] if os.geteuid() == 0 else ["pkexec", "apt-get"])
            try:
                repo_dir = f"{chroot_target}/etc/apt/sources.list.d" if chroot_target else "/etc/apt/sources.list.d"
                os.makedirs(repo_dir, exist_ok=True)
                repo_file = os.path.join(repo_dir, "onlyoffice.list")
                with open(repo_file, "w") as rf:
                    rf.write("deb [trusted=yes] https://download.onlyoffice.com/repo/debian squeeze main\n")

                subprocess.run(apt_pref + ["update"], capture_output=True, timeout=120)
                GLib.idle_add(self.update_progress, 0.92, "Installing ONLYOFFICE via APT...")
                res_apt = subprocess.run(
                    apt_pref + ["install", "-y", "--no-install-recommends", "onlyoffice-desktopeditors"],
                    capture_output=True, text=True, timeout=900,
                )
                if res_apt.returncode == 0:
                    log_msg("ONLYOFFICE Desktop Editors installed successfully via APT.")
                    return
                else:
                    log_msg(f"Notice: APT onlyoffice-desktopeditors returned {res_apt.returncode}: {res_apt.stderr.strip()[:200]}")
            except Exception as apt_err:
                log_msg(f"Notice: APT repo for ONLYOFFICE failed: {apt_err}")

            # Fallback: direct deb download
            try:
                import urllib.request
                log_msg("Attempting ONLYOFFICE installation via standalone .deb...")
                GLib.idle_add(self.update_progress, 0.91, "Downloading ONLYOFFICE .deb...")
                deb_host = f"{chroot_target}/tmp/onlyoffice-desktopeditors_amd64.deb" if chroot_target else "/tmp/onlyoffice-desktopeditors_amd64.deb"
                deb_in_chroot = "/tmp/onlyoffice-desktopeditors_amd64.deb"
                deb_url = "https://download.onlyoffice.com/install/desktop/editors/linux/onlyoffice-desktopeditors_amd64.deb"
                urllib.request.urlretrieve(deb_url, deb_host)
                if os.path.isfile(deb_host) and os.path.getsize(deb_host) > 1000000:
                    GLib.idle_add(self.update_progress, 0.92, "Installing ONLYOFFICE .deb...")
                    res_deb = subprocess.run(
                        apt_pref + ["install", "-y", "./" + deb_in_chroot],
                        capture_output=True, text=True, timeout=900,
                    )
                    if res_deb.returncode == 0:
                        log_msg("ONLYOFFICE Desktop Editors installed successfully from .deb.")
                        try:
                            os.remove(deb_host)
                        except Exception:
                            pass
                        return
                    else:
                        log_msg(f"WARNING: ONLYOFFICE standalone deb install returned {res_deb.returncode}: {res_deb.stderr.strip()[:200]}")
            except Exception as deb_err:
                log_msg(f"WARNING: could not install ONLYOFFICE standalone deb: {deb_err}")

    def _install_hidamari_flatpak(self, log_msg, chroot_target=None):
        """Install Hidamari dynamic wallpaper engine from Flathub via Flatpak."""
        mounts_to_clean = []
        if chroot_target:
            prefix = ["chroot", chroot_target]
            for src, tgt in [
                ("/proc", f"{chroot_target}/proc"),
                ("/sys", f"{chroot_target}/sys"),
                ("/dev", f"{chroot_target}/dev"),
                ("/dev/pts", f"{chroot_target}/dev/pts"),
                ("/etc/resolv.conf", f"{chroot_target}/etc/resolv.conf"),
            ]:
                if os.path.exists(src) and os.path.exists(tgt):
                    try:
                        res = subprocess.run(["mountpoint", "-q", tgt])
                        if res.returncode != 0:
                            subprocess.run(["mount", "--bind", src, tgt], check=True)
                            mounts_to_clean.append(tgt)
                    except Exception as m_err:
                        log_msg(f"Notice: bind mount {tgt}: {m_err}")
        else:
            prefix = [] if os.geteuid() == 0 else ["pkexec"]

        try:
            log_msg("Configuring Flathub and installing Hidamari dynamic wallpapers...")
            GLib.idle_add(self.update_progress, 0.93, "Installing Hidamari Flatpak...")
            subprocess.run(
                prefix + ["flatpak", "remote-add", "--if-not-exists", "--system", "flathub", "https://dl.flathub.org/repo/flathub.flatpakrepo"],
                capture_output=True, text=True, timeout=60,
            )
            res = subprocess.run(
                prefix + ["flatpak", "install", "-y", "--noninteractive", "--system", "flathub", "io.github.jeffshee.Hidamari"],
                capture_output=True, text=True, timeout=600,
            )
            if res.returncode == 0:
                log_msg("Hidamari installed successfully via Flathub.")
            else:
                log_msg(f"Notice: Hidamari install output: {res.stderr or res.stdout}")
        except Exception as e:
            log_msg(f"Notice: could not install Hidamari: {e}")
        finally:
            for tgt in reversed(mounts_to_clean):
                try:
                    subprocess.run(["umount", "-l", tgt], capture_output=True)
                except Exception:
                    pass

    def _install_pulsar_windows_debian(self, log_msg, apt_prefix, deb_install_path, deb_host_path=None):
        """Install Pulsar Windows from its official x86-64 .deb (best-effort)."""
        import urllib.request
        if deb_host_path is None:
            deb_host_path = deb_install_path
        deb_url = "https://github.com/Inled-Pulsar-OS/pulsar-windows/releases/download/v1.0.0/pulsar-windows-1.0.0-amd64.deb"
        try:
            os.makedirs(os.path.dirname(deb_host_path) or "/tmp", exist_ok=True)
            log_msg("Downloading Pulsar Windows (Windows container support) .deb from GitHub...")
            req = urllib.request.Request(
                deb_url,
                headers={"User-Agent": "PulsarOS-Recovery/1.0"},
            )
            with urllib.request.urlopen(req, timeout=180) as resp, open(deb_host_path, "wb") as f_out:
                shutil.copyfileobj(resp, f_out)
            if not os.path.isfile(deb_host_path) or os.path.getsize(deb_host_path) == 0:
                raise RuntimeError("Downloaded pulsar-windows .deb is missing or empty")
            log_msg("Installing Pulsar Windows...")
            res = subprocess.run(
                apt_prefix + ["install", "-y", "./" + deb_install_path],
                capture_output=True, text=True,
            )
            if res.returncode != 0:
                log_msg(f"WARNING: Pulsar Windows install failed: {res.stderr.strip() or res.stdout.strip()}")
            else:
                log_msg("Pulsar Windows installed successfully.")
        except Exception as pw_err:
            log_msg(f"WARNING: could not install Pulsar Windows: {pw_err}")
        finally:
            if os.path.exists(deb_host_path):
                try:
                    os.remove(deb_host_path)
                except Exception:
                    pass

    def _install_pulsar_windows_arch(self, log_msg, pacman_prefix, pkg_install_path, pkg_host_path=None):
        """Install Pulsar Windows from its official x86-64 Arch package (best-effort)."""
        import urllib.request
        if pkg_host_path is None:
            pkg_host_path = pkg_install_path
        pkg_url = "https://github.com/Inled-Pulsar-OS/pulsar-windows/releases/download/v1.0.0/pulsar-windows-1.0.0-1-x86_64.pkg.tar.zst"
        try:
            os.makedirs(os.path.dirname(pkg_host_path) or "/tmp", exist_ok=True)
            log_msg("Downloading Pulsar Windows (Windows container support) package from GitHub...")
            req = urllib.request.Request(
                pkg_url,
                headers={"User-Agent": "PulsarOS-Recovery/1.0"},
            )
            with urllib.request.urlopen(req, timeout=180) as resp, open(pkg_host_path, "wb") as f_out:
                shutil.copyfileobj(resp, f_out)
            if not os.path.isfile(pkg_host_path) or os.path.getsize(pkg_host_path) == 0:
                raise RuntimeError("Downloaded pulsar-windows package is missing or empty")
            log_msg("Installing Pulsar Windows via pacman -U...")
            res = subprocess.run(
                pacman_prefix + ["-U", "--noconfirm", "--needed", "--overwrite", "*", pkg_install_path],
                capture_output=True, text=True,
            )
            if res.returncode != 0:
                log_msg(f"WARNING: Pulsar Windows install failed: {res.stderr.strip() or res.stdout.strip()}")
            else:
                log_msg("Pulsar Windows installed successfully.")
        except Exception as pw_err:
            log_msg(f"WARNING: could not install Pulsar Windows: {pw_err}")
        finally:
            if os.path.exists(pkg_host_path):
                try:
                    os.remove(pkg_host_path)
                except Exception:
                    pass

    def build_install_welcome_screen(self):
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=12)
        box.set_valign(Gtk.Align.CENTER)
        box.set_halign(Gtk.Align.CENTER)
        
        if "DEMO_MODE" in os.environ:
            demo_banner = Gtk.Label(label="⚠ DEMO MODE — No changes will be made to your system")
            demo_banner.add_css_class("demo-banner")
            box.append(demo_banner)
        
        if os.environ.get("PULSAR_DEV_MODE") == "1":
            dev_banner = Gtk.Label(label="⚙ DEV MODE — Edition/hardware compatibility checks disabled")
            dev_banner.add_css_class("demo-banner")
            box.append(dev_banner)
        
        # Large Pulsar OS Logo (160px size)
        image = self.get_logo_image(160, is_installer=False)
        box.append(image)
        
        subtext = Gtk.Label(label="To set up the installation of Pulsar OS, click Continue.")
        subtext.add_css_class("welcome-subtitle")
        subtext.set_margin_top(4)
        subtext.set_margin_bottom(12)
        box.append(subtext)
        
        nav_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=16)
        nav_box.set_halign(Gtk.Align.CENTER)
        
        btn_back = Gtk.Button(label="Back")
        btn_back.add_css_class("secondary-action")
        btn_back.connect("clicked", lambda x: self.stack.set_visible_child_name("utilities"))
        nav_box.append(btn_back)
        
        btn_continue = Gtk.Button(label="Continue")
        btn_continue.add_css_class("suggested-action")
        btn_continue.connect("clicked", self.on_welcome_continue_clicked)
        nav_box.append(btn_continue)
        
        box.append(nav_box)
        self.stack.add_named(box, "install_welcome")

    def on_try_live_clicked(self, btn):
        dialog = Adw.MessageDialog(
            transient_for=self,
            heading="Explore Live Session?",
            body="This Live session is a minimal environment for testing and installation. Most default applications and productivity tools are not bundled here—they will be fully installed onto your disk during installation.\n\nDo you want to exit the installer to test the live desktop?"
        )
        dialog.add_response("cancel", "Stay in Installer")
        dialog.add_response("exit", "Explore Live Session")
        dialog.set_response_appearance("exit", Adw.ResponseAppearance.DESTRUCTIVE)
        dialog.set_default_response("cancel")
        dialog.set_close_response("cancel")

        def on_response(d, response):
            if response == "exit":
                self.close()

        dialog.connect("response", on_response)
        dialog.present()

    def _is_uefi_grub_incompatible(self):
        """GRUB install on UEFI is fully supported (tested on HP Tiger Lake UEFI).

        The installer ships the UEFI recovery entries itself (grub-install
        --target=x86_64-efi + 15_pulsar_recovery), so the old "GRUB edition is
        BIOS-only" gate is no longer needed: it only harassed users whose boot
        failures came from other causes. Kept as a function so the call sites
        stay unchanged; only FORCE_UEFI_GRUB_INCOMPATIBLE can still block.
        """
        if os.environ.get("FORCE_UEFI_GRUB_INCOMPATIBLE") == "1":
            return True
        return False

    def build_install_uefi_incompatible_screen(self):
        """Slide shown inside the main central window when UEFI hardware is detected on the GRUB ISO."""
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        box.set_valign(Gtk.Align.CENTER)
        box.set_halign(Gtk.Align.CENTER)

        if "DEMO_MODE" in os.environ:
            demo_banner = Gtk.Label(label="⚠ DEMO MODE — No changes will be made to your system")
            demo_banner.add_css_class("demo-banner")
            box.append(demo_banner)

        # Warning Icon
        icon_img = Gtk.Image.new_from_icon_name("dialog-warning-symbolic")
        icon_img.set_pixel_size(56)
        box.append(icon_img)

        # Title
        title = Gtk.Label()
        title.set_markup("<span font_weight='bold' size='18000'>UEFI System Detected</span>")
        box.append(title)

        subtitle = Gtk.Label(label="Incompatible Pulsar OS Edition for this computer")
        subtitle.add_css_class("welcome-subtitle")
        subtitle.set_margin_bottom(4)
        box.append(subtitle)

        # Card Container
        card = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        card.add_css_class("summary-box")
        card.set_size_request(560, -1)

        desc_lbl = Gtk.Label()
        desc_lbl.set_markup(
            "This computer booted in <b>UEFI mode</b>, but you are currently running the <b>Pulsar OS GRUB Edition</b>.\n"
            "The GRUB edition is designed exclusively for Legacy BIOS / MBR systems and cannot configure boot on modern UEFI hardware.\n\n"
            "Please download and install the <b>Pulsar OS rEFInd Edition (UEFI)</b> instead."
        )
        desc_lbl.set_wrap(True)
        desc_lbl.set_max_width_chars(62)
        desc_lbl.set_xalign(0.0)
        card.append(desc_lbl)

        steps_title = Gtk.Label()
        steps_title.set_markup("<b>💡 How to flash it directly from this live session:</b>")
        steps_title.set_xalign(0.0)
        steps_title.set_margin_top(2)
        card.append(steps_title)

        steps_lbl = Gtk.Label()
        steps_lbl.set_markup(
            "<b>1.</b> Click <b>Download rEFInd Edition</b> to open <b>downloads-os.inled.es</b> in Seafari.\n"
            "<b>2.</b> Insert a USB flash drive of <b>8 GB</b> (or at least 6 GB).\n"
            "<b>3.</b> Open <b>Disks</b> (GNOME Disks), select your USB drive, and choose <i>Restore Disk Image...</i> to flash the downloaded ISO.\n"
            "<b>4.</b> Restart your computer and boot the new USB drive in UEFI mode."
        )
        steps_lbl.set_wrap(True)
        steps_lbl.set_max_width_chars(62)
        steps_lbl.set_xalign(0.0)
        card.append(steps_lbl)

        box.append(card)

        # Navigation row
        nav_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=12)
        nav_box.set_halign(Gtk.Align.CENTER)
        nav_box.set_margin_top(8)

        btn_back = Gtk.Button(label="Back to Utilities")
        btn_back.add_css_class("secondary-action")
        btn_back.connect("clicked", lambda x: self.stack.set_visible_child_name("utilities"))
        nav_box.append(btn_back)

        btn_disks = Gtk.Button(label="Open Disks")
        btn_disks.add_css_class("secondary-action")
        btn_disks.connect("clicked", lambda x: subprocess.Popen("gnome-disks || gnome-disk-utility || gparted", shell=True))
        nav_box.append(btn_disks)

        btn_download = Gtk.Button(label="Download rEFInd Edition")
        btn_download.add_css_class("suggested-action")
        btn_download.connect("clicked", lambda x: self._popen_as_user("MOZ_DISABLE_CONTENT_SANDBOX=1 seafari https://downloads-os.inled.es || xdg-open https://downloads-os.inled.es"))
        nav_box.append(btn_download)

        box.append(nav_box)
        self.stack.add_named(box, "install_uefi_incompatible")

    def on_welcome_continue_clicked(self, btn):
        if self._is_uefi_grub_incompatible():
            self.stack.set_visible_child_name("install_uefi_incompatible")
            return
        self.refresh_disk_cards()
        self.stack.set_visible_child_name("install_disk_select")

    def build_install_disk_select_screen(self):
        self.disk_select_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=12)
        self.disk_select_box.set_valign(Gtk.Align.CENTER)
        self.disk_select_box.set_halign(Gtk.Align.CENTER)
        
        if "DEMO_MODE" in os.environ:
            demo_banner = Gtk.Label(label="⚠ DEMO MODE — No changes will be made to your system")
            demo_banner.add_css_class("demo-banner")
            self.disk_select_box.append(demo_banner)
        
        image = self.get_logo_image(100, is_installer=True)
        self.disk_select_box.append(image)
        
        self.DISK_SELECT_INTRO = ("Select the disk where you want to install Pulsar OS. Next, we will offer the "
                                  "operations you can perform to install it, such as dual boot or a full installation.")
        self.disk_select_subtitle = Gtk.Label(label=self.DISK_SELECT_INTRO)
        self.disk_select_subtitle.set_wrap(True)
        self.disk_select_subtitle.set_max_width_chars(48)
        self.disk_select_subtitle.set_justify(Gtk.Justification.CENTER)
        self.disk_select_subtitle.add_css_class("welcome-subtitle")
        self.disk_select_box.append(self.disk_select_subtitle)
        
        self.disk_cards_flow = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=10)
        self.disk_cards_flow.set_halign(Gtk.Align.CENTER)
        self.disk_select_box.append(self.disk_cards_flow)
        
        nav_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=16)
        nav_box.set_halign(Gtk.Align.CENTER)
        nav_box.set_margin_top(12)
        
        btn_back = Gtk.Button(label="Back")
        btn_back.add_css_class("secondary-action")
        btn_back.connect("clicked", lambda x: self.stack.set_visible_child_name("install_welcome"))
        nav_box.append(btn_back)
        
        self.btn_disk_continue = Gtk.Button(label="Continue")
        self.btn_disk_continue.add_css_class("suggested-action")
        self.btn_disk_continue.set_sensitive(False)
        self.btn_disk_continue.connect("clicked", self.on_disk_continue_clicked)
        nav_box.append(self.btn_disk_continue)
        
        self.disk_select_box.append(nav_box)
        self.stack.add_named(self.disk_select_box, "install_disk_select")

    def refresh_disk_cards(self):
        while (child := self.disk_cards_flow.get_first_child()):
            self.disk_cards_flow.remove(child)
            
        self.disk_cards = []
        self.selected_disk_card = None
        self.btn_disk_continue.set_sensitive(False)
        
        disks = get_system_disks()
        for disk_info in disks:
            card = DiskCard(disk_info, self.on_disk_card_selected)
            self.disk_cards_flow.append(card)
            self.disk_cards.append(card)

    def on_disk_card_selected(self, selected_card):
        for card in self.disk_cards:
            card.remove_css_class("selected")
            
        selected_card.add_css_class("selected")
        self.selected_disk_card = selected_card
        
        disk_path = selected_card.disk_info["path"].replace("/dev/", "")
        self.disk_select_subtitle.set_label(f"Selected disk: \"{disk_path}\". " + self.DISK_SELECT_INTRO)
        self.btn_disk_continue.set_sensitive(True)

    def on_disk_continue_clicked(self, btn):
        if not self.selected_disk_card:
            return

        disk_path = self.selected_disk_card.disk_info["path"]
        disk_name = disk_path.replace("/dev/", "")
        self.pending_disk_path = disk_path
        self.pending_disk_name = disk_name
        self.is_offline_install = False
        self.install_broadcom = False
        self.install_extra_packages = False
        self.install_hibernation = True
        self.install_mode = "clean"
        self.target_partition = None
        self.target_partition_info = None
        self.target_efi_partition = None

        # Reset selection on mode cards
        self.card_clean.remove_css_class("selected")
        if hasattr(self, "card_dual_auto"):
            self.card_dual_auto.remove_css_class("selected")
        self.card_dual.remove_css_class("selected")
        self.selected_install_mode = None
        self.auto_free_region = detect_largest_free_region(disk_path)
        if hasattr(self, "card_dual_auto"):
            if self.auto_free_region:
                free_gb = self.auto_free_region[2] / (1024 ** 3)
                self.card_dual_auto.desc_lbl.set_label(
                    f"Automatically create Pulsar OS partitions in {free_gb:.1f} GB of unallocated space without touching existing systems."
                )
                self.card_dual_auto.set_visible(True)
            else:
                self.card_dual_auto.set_visible(False)
        self.btn_mode_continue.set_sensitive(False)
        self.mode_subtitle.set_label(f"Choose an installation method for \"{disk_name}\".")

        self.stack.set_visible_child_name("install_mode_select")

    def build_install_mode_select_screen(self):
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=12)
        box.set_valign(Gtk.Align.CENTER)
        box.set_halign(Gtk.Align.CENTER)
        box.set_size_request(460, -1)

        if "DEMO_MODE" in os.environ:
            demo_banner = Gtk.Label(label="⚠ DEMO MODE — No changes will be made to your system")
            demo_banner.add_css_class("demo-banner")
            box.append(demo_banner)

        image = self.get_logo_image(80, is_installer=True)
        box.append(image)

        title = Gtk.Label()
        title.set_markup("<span font_weight='bold' size='18000'>Installation Type</span>")
        box.append(title)

        self.mode_subtitle = Gtk.Label(label="Choose how to install Pulsar OS on this computer.")
        self.mode_subtitle.add_css_class("welcome-subtitle")
        box.append(self.mode_subtitle)

        modes_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        modes_box.set_margin_top(4)
        modes_box.set_margin_bottom(8)

        self.card_clean = InstallModeCard(
            "clean",
            "Erase Entire Disk",
            "Erase all contents on the disk and perform a clean installation with dedicated recovery.",
            "erase-disk",
            self.on_mode_selected
        )
        modes_box.append(self.card_clean)

        self.card_dual_auto = InstallModeCard(
            "dualboot_auto",
            "Auto Dual Boot (Use Free Space)",
            "Automatically create Pulsar OS partitions in detected unallocated free space.",
            "dual-disks",
            self.on_mode_selected
        )
        self.card_dual_auto.set_visible(False)
        modes_box.append(self.card_dual_auto)

        self.card_dual = InstallModeCard(
            "dualboot",
            "Install Alongside (Dual Boot)",
            "Keep Windows, Linux or other systems and make room for Pulsar OS next to them. We will guide you step by step.",
            "dual-disks",
            self.on_mode_selected
        )
        modes_box.append(self.card_dual)

        box.append(modes_box)

        nav_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=16)
        nav_box.set_halign(Gtk.Align.CENTER)
        nav_box.set_margin_top(8)

        btn_back = Gtk.Button(label="Back")
        btn_back.add_css_class("secondary-action")
        btn_back.connect("clicked", lambda x: self.stack.set_visible_child_name("install_disk_select"))
        nav_box.append(btn_back)

        self.btn_mode_continue = Gtk.Button(label="Continue")
        self.btn_mode_continue.add_css_class("suggested-action")
        self.btn_mode_continue.set_sensitive(False)
        self.btn_mode_continue.connect("clicked", self.on_mode_continue_clicked)
        nav_box.append(self.btn_mode_continue)

        box.append(nav_box)
        self.stack.add_named(box, "install_mode_select")

    def on_mode_selected(self, selected_card):
        self.card_clean.remove_css_class("selected")
        if hasattr(self, "card_dual_auto"):
            self.card_dual_auto.remove_css_class("selected")
        self.card_dual.remove_css_class("selected")
        selected_card.add_css_class("selected")
        self.selected_install_mode = selected_card.mode_id
        self.btn_mode_continue.set_sensitive(True)

    def on_mode_continue_clicked(self, btn):
        if not self.selected_install_mode:
            return
            
        self.install_mode = self.selected_install_mode
        self.shrink_plan = None
        if self.install_mode in ("clean", "dualboot_auto"):
            self.stack.set_visible_child_name("install_filevault")
        elif self.install_mode == "dualboot":
            self.refresh_dual_wizard()
            self.stack.set_visible_child_name("install_dual_wizard")

    def build_install_partition_select_screen(self):
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        box.set_valign(Gtk.Align.CENTER)
        box.set_halign(Gtk.Align.CENTER)
        box.set_size_request(460, -1)

        if "DEMO_MODE" in os.environ:
            demo_banner = Gtk.Label(label="⚠ DEMO MODE — No changes will be made to your system")
            demo_banner.add_css_class("demo-banner")
            box.append(demo_banner)

        title = Gtk.Label()
        title.set_markup("<span font_weight='bold' size='17000'>Select Target Partition</span>")
        box.append(title)

        subtitle = Gtk.Label(label="Choose a partition to install Pulsar OS.")
        subtitle.add_css_class("progress-text")
        box.append(subtitle)

        # ext4 requirement banner
        self.ext4_info_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)
        self.ext4_info_box.add_css_class("efi-info-box")
        self.ext4_icon = Gtk.Image.new_from_icon_name("dialog-information-symbolic")
        self.ext4_icon.set_pixel_size(18)
        self.ext4_info_box.append(self.ext4_icon)
        self.ext4_lbl = Gtk.Label()
        self.ext4_lbl.set_markup("<span><b>Dual Boot Notice:</b> The target partition must be formatted as <b>ext4</b>. Use Disk Utility below to create/format it if needed.</span>")
        self.ext4_lbl.add_css_class("efi-info-text")
        self.ext4_lbl.set_wrap(True)
        self.ext4_lbl.set_max_width_chars(42)
        self.ext4_lbl.set_halign(Gtk.Align.START)
        self.ext4_info_box.append(self.ext4_lbl)
        box.append(self.ext4_info_box)

        # Scrolled list of partitions
        scrolled = Gtk.ScrolledWindow()
        scrolled.set_min_content_height(160)
        scrolled.set_max_content_height(200)
        scrolled.set_min_content_width(440)
        scrolled.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)
        scrolled.add_css_class("live-log-view-flat")

        self.partition_listbox = Gtk.ListBox()
        self.partition_listbox.set_selection_mode(Gtk.SelectionMode.SINGLE)
        self.partition_listbox.connect("row-selected", self.on_partition_row_selected)
        scrolled.set_child(self.partition_listbox)
        box.append(scrolled)

        # EFI status banner
        self.efi_info_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)
        self.efi_info_box.add_css_class("efi-info-box")
        self.efi_info_icon = Gtk.Image.new_from_icon_name("emblem-system-symbolic")
        self.efi_info_icon.set_pixel_size(18)
        self.efi_info_box.append(self.efi_info_icon)
        self.efi_info_lbl = Gtk.Label(label="Detecting system boot partition...")
        self.efi_info_lbl.add_css_class("efi-info-text")
        self.efi_info_lbl.set_halign(Gtk.Align.START)
        self.efi_info_box.append(self.efi_info_lbl)
        box.append(self.efi_info_box)

        # Extra utility tools row (Disk Utility, Refresh)
        tools_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=10)
        tools_box.set_halign(Gtk.Align.CENTER)
        tools_box.set_margin_top(4)

        btn_gparted = Gtk.Button(label="Open Disk Utility...")
        btn_gparted.add_css_class("secondary-action")

        def _launch_gparted(_btn):
            def _wait_and_refresh():
                try:
                    if "DEMO_MODE" in os.environ:
                        return
                    p = subprocess.Popen("gparted || pkexec gparted || gnome-disks || gnome-disk-utility", shell=True)
                    p.wait()
                except Exception:
                    pass
                GLib.idle_add(self.refresh_partitions)
            threading.Thread(target=_wait_and_refresh, daemon=True).start()

        btn_gparted.connect("clicked", _launch_gparted)
        tools_box.append(btn_gparted)

        btn_refresh_parts = Gtk.Button(label="Refresh")
        btn_refresh_parts.add_css_class("secondary-action")
        btn_refresh_parts.connect("clicked", lambda x: self.refresh_partitions())
        tools_box.append(btn_refresh_parts)

        box.append(tools_box)

        # Navigation row
        nav_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=16)
        nav_box.set_halign(Gtk.Align.CENTER)
        nav_box.set_margin_top(8)

        btn_back = Gtk.Button(label="Back")
        btn_back.add_css_class("secondary-action")
        btn_back.connect("clicked", lambda x: self.stack.set_visible_child_name("install_mode_select"))
        nav_box.append(btn_back)

        self.btn_partition_continue = Gtk.Button(label="Continue")
        self.btn_partition_continue.add_css_class("suggested-action")
        self.btn_partition_continue.set_sensitive(False)
        self.btn_partition_continue.connect("clicked", self.on_partition_continue_clicked)
        nav_box.append(self.btn_partition_continue)

        box.append(nav_box)
        self.stack.add_named(box, "install_partition_select")

    def refresh_partitions(self):
        while (child := self.partition_listbox.get_first_child()):
            self.partition_listbox.remove(child)

        self.btn_partition_continue.set_sensitive(False)
        self.target_partition = None
        self.target_partition_info = None

        disk_path = self.pending_disk_path
        partitions = get_system_partitions(disk_path)

        detected_efi = detect_efi_partition(disk_path)
        self.target_efi_partition = detected_efi

        if detected_efi:
            self.efi_info_lbl.set_markup(f"Preserving EFI System Partition: <b>{detected_efi}</b>")
            self.efi_info_box.set_visible(True)
        else:
            self.efi_info_lbl.set_markup("<i>No dedicated EFI partition detected (BIOS/MBR mode).</i>")
            self.efi_info_box.set_visible(True)

        has_candidates = False
        for raw_part in partitions:
            part_info = format_partition_display(raw_part)
            row = PartitionCardRow(part_info)
            self.partition_listbox.append(row)
            has_candidates = True

        if not has_candidates:
            empty_row = Gtk.ListBoxRow()
            empty_lbl = Gtk.Label(label="No partitions found. Click 'Disk Utility' to create partitions.")
            empty_lbl.add_css_class("progress-text")
            empty_lbl.set_margin_top(16)
            empty_lbl.set_margin_bottom(16)
            empty_row.set_child(empty_lbl)
            self.partition_listbox.append(empty_row)

    def on_partition_row_selected(self, listbox, row):
        if row is not None and hasattr(row, 'part_info'):
            part_info = row.part_info
            if part_info.get("is_efi"):
                self.btn_partition_continue.set_sensitive(False)
                self.target_partition = None
                self.target_partition_info = None
                if hasattr(self, 'ext4_lbl'):
                    self.ext4_lbl.set_markup("<span><span foreground='#f59e0b'>⚠</span> The EFI system partition cannot be selected as the install root.</span>")
                return
            self.target_partition = part_info["path"]
            self.target_partition_info = part_info
            self.btn_partition_continue.set_sensitive(True)
            fstype = (part_info.get("fstype") or "unformatted").lower()
            if hasattr(self, 'ext4_lbl'):
                if fstype == "ext4":
                    self.ext4_lbl.set_markup(f"<span><span foreground='#2ec27e'>✓</span> <b>{part_info['path']}</b> is formatted as <b>ext4</b> (ready).</span>")
                else:
                    self.ext4_lbl.set_markup(f"<span><b>Notice:</b> <b>{part_info['path']}</b> is <b>{fstype.upper()}</b>. It will be formatted as <b>ext4</b> during installation.</span>")
        else:
            self.btn_partition_continue.set_sensitive(False)
            self.target_partition = None
            self.target_partition_info = None
            if hasattr(self, 'ext4_lbl'):
                self.ext4_lbl.set_markup("<span><b>Dual Boot Notice:</b> The target partition must be formatted as <b>ext4</b>. Use Disk Utility below to create/format it if needed.</span>")
            self.target_partition_info = None

    def on_partition_continue_clicked(self, btn):
        if not self.target_partition or not self.target_partition_info:
            return
        self.stack.set_visible_child_name("install_filevault")

    # ──────────────────────────────────────────────────────────────────
    # Dual-boot wizard: analyse (read only), recommend, let the user pick how much to take.
    # Nothing is written to the disk here; the real resize happens when the user presses
    # Install on the final screen (see installation_backend, mode "dualboot_shrink").
    # ──────────────────────────────────────────────────────────────────
    def build_install_dual_wizard_screen(self):
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        box.set_valign(Gtk.Align.CENTER)
        box.set_halign(Gtk.Align.CENTER)
        box.set_size_request(480, -1)

        if "DEMO_MODE" in os.environ:
            demo_banner = Gtk.Label(label="⚠ DEMO MODE — No changes will be made to your system")
            demo_banner.add_css_class("demo-banner")
            box.append(demo_banner)

        title = Gtk.Label()
        title.set_markup("<span font_weight='bold' size='17000'>Make room for Pulsar OS</span>")
        box.append(title)

        sub = Gtk.Label(label="We analysed your disk. Pick where Pulsar OS goes; the files already on it are not touched, "
                              "we only shrink the free room of a partition.")
        sub.add_css_class("progress-text")
        sub.set_wrap(True)
        sub.set_max_width_chars(52)
        sub.set_justify(Gtk.Justification.CENTER)
        box.append(sub)

        self.wiz_status = Gtk.Label(label="Analysing the disk…")
        self.wiz_status.add_css_class("progress-text")
        box.append(self.wiz_status)

        scrolled = Gtk.ScrolledWindow()
        scrolled.set_min_content_height(150)
        scrolled.set_max_content_height(190)
        scrolled.set_min_content_width(460)
        scrolled.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)
        scrolled.add_css_class("live-log-view-flat")
        self.wiz_list = Gtk.ListBox()
        self.wiz_list.set_selection_mode(Gtk.SelectionMode.SINGLE)
        self.wiz_list.connect("row-selected", self.on_wiz_row_selected)
        scrolled.set_child(self.wiz_list)
        box.append(scrolled)

        # How much room to take
        self.wiz_size_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=4)
        self.wiz_size_box.add_css_class("summary-box")
        self.wiz_size_box.set_size_request(440, -1)
        self.wiz_size_lbl = Gtk.Label()
        self.wiz_size_lbl.set_wrap(True)
        self.wiz_size_lbl.set_max_width_chars(50)
        self.wiz_size_lbl.set_xalign(0)
        self.wiz_size_box.append(self.wiz_size_lbl)
        self.wiz_scale = Gtk.Scale.new_with_range(Gtk.Orientation.HORIZONTAL, 25, 100, 1)
        self.wiz_scale.set_draw_value(False)
        self.wiz_scale.set_hexpand(True)
        self.wiz_scale.connect("value-changed", self.on_wiz_scale_changed)
        self.wiz_size_box.append(self.wiz_scale)
        self.wiz_size_box.set_visible(False)
        box.append(self.wiz_size_box)

        btn_format_instead = Gtk.Button(label="Use an existing partition instead (it will be formatted)…")
        btn_format_instead.add_css_class("flat")
        btn_format_instead.set_halign(Gtk.Align.CENTER)
        def _format_instead(_b):
            self.install_mode = "dualboot"
            self.refresh_partitions()
            self.stack.set_visible_child_name("install_partition_select")
        btn_format_instead.connect("clicked", _format_instead)
        box.append(btn_format_instead)

        risk = Gtk.Label(label="By continuing with automatic partitioning you confirm that you have reviewed this "
                               "and accept the risk of using this automatic software.")
        risk.add_css_class("progress-text")
        risk.set_wrap(True)
        risk.set_max_width_chars(58)
        risk.set_justify(Gtk.Justification.CENTER)
        risk.set_margin_top(4)
        box.append(risk)

        nav_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=12)
        nav_box.set_halign(Gtk.Align.CENTER)
        nav_box.set_margin_top(6)

        btn_back = Gtk.Button(label="Back")
        btn_back.add_css_class("secondary-action")
        btn_back.connect("clicked", lambda x: self.stack.set_visible_child_name("install_mode_select"))
        nav_box.append(btn_back)

        btn_manual = Gtk.Button(label="Manual partitioning")
        btn_manual.add_css_class("secondary-action")
        def _manual(_b):
            def _wait_and_refresh():
                try:
                    if "DEMO_MODE" not in os.environ:
                        subprocess.Popen("gparted || pkexec gparted || gnome-disks || gnome-disk-utility", shell=True).wait()
                except Exception:
                    pass
                GLib.idle_add(self.refresh_dual_wizard)
            threading.Thread(target=_wait_and_refresh, daemon=True).start()
        btn_manual.connect("clicked", _manual)
        nav_box.append(btn_manual)

        self.btn_wiz_continue = Gtk.Button(label="Continue")
        self.btn_wiz_continue.add_css_class("suggested-action")
        self.btn_wiz_continue.set_sensitive(False)
        self.btn_wiz_continue.connect("clicked", self.on_wiz_continue_clicked)
        nav_box.append(self.btn_wiz_continue)
        box.append(nav_box)

        self.shrink_plan = None
        self.stack.add_named(box, "install_dual_wizard")

    def _demo_wizard_candidates(self):
        """Fake but realistic candidates for DEMO mode on a machine where the tools cannot run as root."""
        G = ir.GIB
        win = {"path": "/dev/nvme0n1p3", "title": "nvme0n1p3 (476 GB)", "detail": "Windows (NTFS)"}
        return [
            ("shrink", win, {"ok": True, "fs": "ntfs", "fs_name": "NTFS", "path": win["path"], "size_b": 476 * G,
                             "used_b": 180 * G, "max_give_b": 270 * G, "reason": ""}),
            ("blocked", {"path": "/dev/nvme0n1p5", "title": "nvme0n1p5 (200 GB)", "detail": "macOS (APFS/HFS+)"},
             {"ok": False, "fs": "apfs", "fs_name": "APFS", "path": "/dev/nvme0n1p5", "size_b": 200 * G, "used_b": 0,
              "max_give_b": 0, "reason": "macOS volumes (APFS/HFS+) cannot be resized safely from here. Use Disk Utility on macOS or GParted."}),
        ]

    def refresh_dual_wizard(self):
        while (child := self.wiz_list.get_first_child()):
            self.wiz_list.remove(child)
        self.btn_wiz_continue.set_sensitive(False)
        self.wiz_size_box.set_visible(False)
        self.shrink_plan = None
        self.wiz_status.set_label("Analysing the disk…")
        disk_path = self.pending_disk_path

        def work():
            cands = []
            fake = "DEMO_MODE" in os.environ and os.geteuid() != 0
            if fake:
                cands = self._demo_wizard_candidates()
            else:
                efi = detect_efi_partition(disk_path)
                for raw in get_system_partitions(disk_path):
                    info = format_partition_display(raw)
                    if info["is_efi"] or info["is_recovery"] or info["path"] == efi:
                        continue
                    if (info["fstype"] or "").lower() in ("swap", "") and not info["is_windows"]:
                        continue
                    if info["label"] in ("PULSAR_OS", "PULSAR_BOOT", "PULSAR_RECOVERY", "PULSAR_ISO"):
                        continue
                    cands.append(("shrink", info, ir.analyze_partition(raw)))
            region = None if fake else detect_largest_free_region(disk_path)
            GLib.idle_add(self._fill_dual_wizard, cands, region)

        threading.Thread(target=work, daemon=True).start()

    def _fill_dual_wizard(self, cands, region):
        gb = lambda b: f"{b / ir.GIB:.0f} GB"
        best = None
        if region:
            row = WizardRow("free", f"Unallocated space ({gb(region[2])})",
                            "Free room on this disk: Pulsar OS will use it without touching anything else.")
            row.region = region
            self.wiz_list.append(row)
            best = row
        oks = []
        for _, info, an in cands:
            if an.get("ok"):
                os_name = info.get("os_desc") or an["fs_name"]
                row = WizardRow("shrink", f"{info.get('title') or an['path']} — {os_name}",
                                f"{gb(an['used_b'])} in use · up to {gb(an['max_give_b'])} can be freed for Pulsar OS",
                                an, info)
                self.wiz_list.append(row)
                oks.append(row)
            else:
                row = WizardRow("blocked", f"{info.get('title') or an['path']} — {info.get('os_desc') or an['fs_name']}",
                                an.get("reason") or "Cannot be resized automatically.", an, info)
                self.wiz_list.append(row)
        if oks:
            best = best or max(oks, key=lambda r: r.analysis["max_give_b"])
        if best is not None:
            self.wiz_status.set_label("Recommended option selected. Adjust the size if you like and press Continue.")
            self.wiz_list.select_row(best)
        else:
            self.wiz_status.set_label("We could not find a partition we can safely shrink. Use manual partitioning "
                                      "(GParted) to make room, or choose a partition to format.")
        return False

    def on_wiz_row_selected(self, listbox, row):
        if row is None or row.kind == "blocked":
            self.btn_wiz_continue.set_sensitive(False)
            self.wiz_size_box.set_visible(False)
            self.shrink_plan = None
            return
        if row.kind == "free":
            self.wiz_size_box.set_visible(False)
            self.shrink_plan = {"kind": "free", "region": row.region}
            self.btn_wiz_continue.set_sensitive(True)
            return
        an = row.analysis
        lo = ir.MIN_PULSAR_BYTES // ir.GIB
        hi = max(lo, an["max_give_b"] // ir.GIB)
        self._wiz_row = row
        self.wiz_scale.set_range(lo, hi)
        self.wiz_scale.set_value(ir.recommended_give_b(an["max_give_b"]) // ir.GIB)
        self.wiz_size_box.set_visible(True)
        self.on_wiz_scale_changed(self.wiz_scale)
        self.btn_wiz_continue.set_sensitive(True)

    def on_wiz_scale_changed(self, scale):
        row = getattr(self, "_wiz_row", None)
        if row is None or row.kind != "shrink":
            return
        an = row.analysis
        give_gb = int(scale.get_value())
        cur_gb = an["size_b"] // ir.GIB
        name = row.part_info.get("os_desc") or an["fs_name"]
        self.wiz_size_lbl.set_markup(
            f"Pulsar OS will take <b>{give_gb} GB</b>. {GLib.markup_escape_text(row.part_info.get('path') or an['path'])} "
            f"({GLib.markup_escape_text(name)}) goes from <b>{cur_gb} GB</b> to <b>{cur_gb - give_gb} GB</b>; "
            f"its {an['used_b'] // ir.GIB} GB of data stay.")
        self.shrink_plan = {"kind": "shrink", "part": an["path"], "fs": an["fs"], "give_b": give_gb * ir.GIB,
                            "part_title": row.part_info.get("title") or an["path"], "os_name": name}

    def on_wiz_continue_clicked(self, btn):
        plan = self.shrink_plan
        if not plan:
            return
        if plan["kind"] == "free":
            self.install_mode = "dualboot_auto"
            self.auto_free_region = plan["region"]
        else:
            self.install_mode = "dualboot_shrink"
        self.stack.set_visible_child_name("install_filevault")

    def build_install_options_screen(self):
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=10)
        box.set_valign(Gtk.Align.CENTER)
        box.set_halign(Gtk.Align.CENTER)
        box.set_size_request(460, -1)

        if "DEMO_MODE" in os.environ:
            demo_banner = Gtk.Label(label="⚠ DEMO MODE — No changes will be made to your system")
            demo_banner.add_css_class("demo-banner")
            box.append(demo_banner)

        if os.environ.get("PULSAR_DEV_MODE") == "1":
            dev_banner = Gtk.Label(label="⚙ DEV MODE — Edition/hardware compatibility checks disabled")
            dev_banner.add_css_class("demo-banner")
            box.append(dev_banner)

        image = self.get_logo_image(72, is_installer=True)
        box.append(image)

        title = Gtk.Label()
        title.set_markup("<span font_weight='bold' size='17000'>Installation Options</span>")
        box.append(title)

        subtitle = Gtk.Label()
        subtitle.set_markup("<span foreground='#3584e4' font_weight='bold'>Highly recommended:</span> Select all options to enjoy the complete Pulsar OS experience.")
        subtitle.add_css_class("progress-text")
        subtitle.set_wrap(True)
        subtitle.set_max_width_chars(45)
        subtitle.set_justify(Gtk.Justification.CENTER)
        box.append(subtitle)

        # Options group container
        opt_group = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=4)
        opt_group.add_css_class("options-group")
        opt_group.set_size_request(440, -1)

        # Row 1: Broadcom / Hardware drivers
        row_broadcom = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=12)
        row_broadcom.add_css_class("option-row")
        
        txt_b = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=2)
        txt_b.set_hexpand(True)
        lbl_b_title = Gtk.Label()
        lbl_b_title.set_markup("<b>Additional Wi-Fi &amp; Hardware Drivers</b> <span foreground='#2ec27e' size='smaller'>● Highly Recommended</span>")
        lbl_b_title.add_css_class("option-title")
        lbl_b_title.set_halign(Gtk.Align.START)
        lbl_b_title.set_wrap(True)
        lbl_b_title.set_max_width_chars(38)
        txt_b.append(lbl_b_title)
        self.lbl_b_desc = Gtk.Label(label="Ensures maximum hardware compatibility (Broadcom, NVIDIA, firmware, VM tools).")
        self.lbl_b_desc.add_css_class("option-desc")
        self.lbl_b_desc.set_halign(Gtk.Align.START)
        self.lbl_b_desc.set_wrap(True)
        self.lbl_b_desc.set_max_width_chars(38)
        txt_b.append(self.lbl_b_desc)
        row_broadcom.append(txt_b)

        btn_cust_drv = Gtk.Button(label="Customize...")
        btn_cust_drv.add_css_class("btn-customize-pill")
        btn_cust_drv.set_valign(Gtk.Align.CENTER)
        btn_cust_drv.connect("clicked", lambda b: self._show_drivers_selection_screen("install_options"))
        row_broadcom.append(btn_cust_drv)

        self.chk_broadcom = Gtk.CheckButton()
        self.chk_broadcom.set_active(True)
        self.chk_broadcom.set_valign(Gtk.Align.CENTER)
        self.chk_broadcom.connect("toggled", self._on_broadcom_chk_toggled)
        row_broadcom.append(self.chk_broadcom)
        opt_group.append(row_broadcom)

        # Separator
        sep = Gtk.Separator(orientation=Gtk.Orientation.HORIZONTAL)
        opt_group.append(sep)

        # Row 2: Extra Packages (Multimedia & apps)
        row_extra = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=12)
        row_extra.add_css_class("option-row")
        
        txt_e = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=2)
        txt_e.set_hexpand(True)
        lbl_e_title = Gtk.Label()
        lbl_e_title.set_markup("<b>Essential System Apps &amp; Multimedia Suite</b> <span foreground='#2ec27e' size='smaller'>● Highly Recommended</span>")
        lbl_e_title.add_css_class("option-title")
        lbl_e_title.set_halign(Gtk.Align.START)
        lbl_e_title.set_wrap(True)
        lbl_e_title.set_max_width_chars(38)
        txt_e.append(lbl_e_title)
        self.lbl_e_desc = Gtk.Label(label="Installs essential multimedia players, codecs, file sharing, and office productivity tools. Highly recommended for a complete system.")
        self.lbl_e_desc.add_css_class("option-desc")
        self.lbl_e_desc.set_halign(Gtk.Align.START)
        self.lbl_e_desc.set_wrap(True)
        self.lbl_e_desc.set_max_width_chars(38)
        txt_e.append(self.lbl_e_desc)
        row_extra.append(txt_e)

        btn_cust_pkg = Gtk.Button(label="Customize...")
        btn_cust_pkg.add_css_class("btn-customize-pill")
        btn_cust_pkg.set_valign(Gtk.Align.CENTER)
        btn_cust_pkg.connect("clicked", lambda b: self._show_packages_selection_screen("install_options"))
        row_extra.append(btn_cust_pkg)

        self.chk_extra = Gtk.CheckButton()
        self.chk_extra.set_active(True)
        self.chk_extra.set_valign(Gtk.Align.CENTER)
        self.chk_extra.connect("toggled", self._on_extra_chk_toggled)
        row_extra.append(self.chk_extra)
        opt_group.append(row_extra)

        # Separator
        sep2 = Gtk.Separator(orientation=Gtk.Orientation.HORIZONTAL)
        opt_group.append(sep2)

        # Row 2: Hibernation & Session Restore (RAM-sized swapfile)
        row_hibernation = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=12)
        row_hibernation.add_css_class("option-row")
        
        txt_h = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=2)
        txt_h.set_hexpand(True)
        lbl_h_title = Gtk.Label()
        lbl_h_title.set_markup("<b>Hibernation &amp; Session Restore (RAM Snapshot)</b> <span foreground='#2ec27e' size='smaller'>● Highly Recommended</span>")
        lbl_h_title.add_css_class("option-title")
        lbl_h_title.set_halign(Gtk.Align.START)
        lbl_h_title.set_wrap(True)
        lbl_h_title.set_max_width_chars(42)
        txt_h.append(lbl_h_title)
        lbl_h_desc = Gtk.Label(label="Creates a dedicated swapfile matched to your RAM size to save and instantly resume all open windows and apps.")
        lbl_h_desc.add_css_class("option-desc")
        lbl_h_desc.set_halign(Gtk.Align.START)
        lbl_h_desc.set_wrap(True)
        lbl_h_desc.set_max_width_chars(42)
        txt_h.append(lbl_h_desc)
        row_hibernation.append(txt_h)

        self.chk_hibernation = Gtk.CheckButton()
        self.chk_hibernation.set_active(True)
        self.chk_hibernation.set_valign(Gtk.Align.CENTER)
        row_hibernation.append(self.chk_hibernation)
        opt_group.append(row_hibernation)

        box.append(opt_group)

        # UEFI Compatibility Banner (if running GRUB ISO on UEFI hardware)
        self.uefi_notice_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=10)
        self.uefi_notice_box.add_css_class("uefi-notice-card")
        icon_info = Gtk.Image.new_from_icon_name("dialog-warning-symbolic")
        icon_info.set_pixel_size(20)
        icon_info.set_valign(Gtk.Align.CENTER)
        self.uefi_notice_box.append(icon_info)
        
        self.uefi_notice_lbl = Gtk.Label()
        self.uefi_notice_lbl.set_markup("<b>Incompatible Edition:</b> UEFI system detected. Please download and install the <b>rEFInd Edition (UEFI)</b>.")
        self.uefi_notice_lbl.add_css_class("uefi-notice-text")
        self.uefi_notice_lbl.set_wrap(True)
        self.uefi_notice_lbl.set_max_width_chars(42)
        self.uefi_notice_box.append(self.uefi_notice_lbl)
        box.append(self.uefi_notice_box)

        # Navigation row
        nav_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=16)
        nav_box.set_halign(Gtk.Align.CENTER)
        nav_box.set_margin_top(10)

        btn_back = Gtk.Button(label="Back")
        btn_back.add_css_class("secondary-action")
        btn_back.connect("clicked", self._on_options_back_clicked)
        nav_box.append(btn_back)

        btn_continue = Gtk.Button(label="Continue")
        btn_continue.add_css_class("suggested-action")
        btn_continue.connect("clicked", self._on_options_continue_clicked)
        nav_box.append(btn_continue)

        box.append(nav_box)
        self.stack.add_named(box, "install_options")

    def build_install_apps_screen(self):
        """Dedicated step for the desktop app suite: Pulsar Next or classic GNOME."""
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=10)
        box.set_valign(Gtk.Align.CENTER)
        box.set_halign(Gtk.Align.CENTER)
        box.set_size_request(460, -1)

        if "DEMO_MODE" in os.environ:
            demo_banner = Gtk.Label(label="⚠ DEMO MODE — No changes will be made to your system")
            demo_banner.add_css_class("demo-banner")
            box.append(demo_banner)

        image = self.get_logo_image(72, is_installer=True)
        box.append(image)

        title = Gtk.Label()
        title.set_markup("<span font_weight='bold' size='18000'>Experience the future of Pulsar OS</span>")
        title.set_wrap(True)
        title.set_max_width_chars(38)
        title.set_justify(Gtk.Justification.CENTER)
        box.append(title)

        subtitle = Gtk.Label()
        subtitle.set_markup("<span foreground='#3584e4' font_weight='bold'>The new apps.</span> Say hello to a faster, cleaner and more delightful desktop.")
        subtitle.add_css_class("progress-text")
        subtitle.set_wrap(True)
        subtitle.set_max_width_chars(46)
        subtitle.set_justify(Gtk.Justification.CENTER)
        box.append(subtitle)

        apps_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        apps_box.set_margin_top(4)
        apps_box.set_margin_bottom(8)

        self.app_card_next = InstallModeCard(
            "pulsar_next",
            "Pulsar Next Apps",
            "Files, Player, System Settings, Activity Monitor and the full Pulsar experience, built from scratch.",
            "applications-system",
            self.on_app_suite_selected,
        )
        self.app_card_next.add_css_class("selected")
        apps_box.append(self.app_card_next)

        self.app_card_gnome = InstallModeCard(
            "gnome_classic",
            "Classic GNOME Apps",
            "Nautilus, Totem, GNOME Settings and System Monitor. The familiar, standard GNOME desktop.",
            "org.gnome.Settings",
            self.on_app_suite_selected,
        )
        apps_box.append(self.app_card_gnome)

        box.append(apps_box)

        nav_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=16)
        nav_box.set_halign(Gtk.Align.CENTER)
        nav_box.set_margin_top(8)

        btn_back = Gtk.Button(label="Back")
        btn_back.add_css_class("secondary-action")
        btn_back.connect("clicked", self._on_apps_back_clicked)
        nav_box.append(btn_back)

        btn_continue = Gtk.Button(label="Continue")
        btn_continue.add_css_class("suggested-action")
        btn_continue.connect("clicked", self._on_apps_continue_clicked)
        nav_box.append(btn_continue)

        box.append(nav_box)
        self.stack.add_named(box, "install_apps")

    def on_app_suite_selected(self, selected_card):
        self.app_card_next.remove_css_class("selected")
        self.app_card_gnome.remove_css_class("selected")
        selected_card.add_css_class("selected")
        self.selected_app_suite = selected_card.mode_id

    def _on_apps_back_clicked(self, btn):
        # The app-suite step comes right after disk/mode selection.
        # "Back" must leave the installer options flow, not reopen this step.
        if self.install_mode == "dualboot":
            self.stack.set_visible_child_name("install_partition_select")
        else:
            self.stack.set_visible_child_name("install_mode_select")

    def _on_apps_continue_clicked(self, btn):
        self._show_options_screen(show_apps=False)

    def build_install_filevault_screen(self):
        """Dedicated FileVault (LUKS full-disk encryption) step."""
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=10)
        box.set_valign(Gtk.Align.CENTER)
        box.set_halign(Gtk.Align.CENTER)
        box.set_size_request(460, -1)

        if "DEMO_MODE" in os.environ:
            demo_banner = Gtk.Label(label="⚠ DEMO MODE — No changes will be made to your system")
            demo_banner.add_css_class("demo-banner")
            box.append(demo_banner)

        icon = Gtk.Overlay()
        icon.set_size_request(92, 76)
        icon.set_halign(Gtk.Align.CENTER)
        vd = _make_disk_image("drive-harddisk.svg", "drive-harddisk", 64)
        vd.set_halign(Gtk.Align.START)
        vd.set_valign(Gtk.Align.CENTER)
        icon.set_child(vd)
        vs = _make_disk_image("shield.png", "security-high-symbolic", 38)
        vs.set_halign(Gtk.Align.END)
        vs.set_valign(Gtk.Align.END)
        icon.add_overlay(vs)
        box.append(icon)

        title = Gtk.Label()
        title.set_markup("<span font_weight='bold' size='18000'>DiskVault</span>")
        box.append(title)

        subtitle = Gtk.Label(label="DiskVault encrypts the Pulsar OS data with a password, so that if someone gets physical access to your disk they cannot extract your data.")
        subtitle.add_css_class("progress-text")
        subtitle.set_wrap(True)
        subtitle.set_max_width_chars(46)
        subtitle.set_justify(Gtk.Justification.CENTER)
        box.append(subtitle)

        opt_group = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=4)
        opt_group.add_css_class("options-group")
        opt_group.set_size_request(440, -1)

        row_encryption = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6)
        row_encryption.add_css_class("option-row")

        row_enc_hdr = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=12)
        txt_enc = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=2)
        txt_enc.set_hexpand(True)
        lbl_enc_title = Gtk.Label()
        lbl_enc_title.set_markup("<b>Turn On DiskVault</b> <span foreground='#f59e0b' size='smaller'>● Optional</span>")
        lbl_enc_title.add_css_class("option-title")
        lbl_enc_title.set_halign(Gtk.Align.START)
        lbl_enc_title.set_wrap(True)
        lbl_enc_title.set_max_width_chars(42)
        txt_enc.append(lbl_enc_title)
        lbl_enc_desc = Gtk.Label(label="Asks for a password every time the computer starts. Uses high-security LUKS2 encryption.")
        lbl_enc_desc.add_css_class("option-desc")
        lbl_enc_desc.set_halign(Gtk.Align.START)
        lbl_enc_desc.set_wrap(True)
        lbl_enc_desc.set_max_width_chars(42)
        txt_enc.append(lbl_enc_desc)
        row_enc_hdr.append(txt_enc)

        self.chk_encryption = Gtk.CheckButton()
        self.chk_encryption.set_active(False)
        self.chk_encryption.set_valign(Gtk.Align.CENTER)
        row_enc_hdr.append(self.chk_encryption)
        row_encryption.append(row_enc_hdr)

        # Password input fields container
        self.enc_inputs_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6)
        self.enc_inputs_box.set_margin_top(6)
        self.enc_inputs_box.set_visible(False)

        lbl_pass_hint = Gtk.Label(label="Choose a DiskVault password (minimum 6 characters):")
        lbl_pass_hint.add_css_class("option-desc")
        lbl_pass_hint.set_halign(Gtk.Align.START)
        self.enc_inputs_box.append(lbl_pass_hint)

        lbl_p1 = Gtk.Label(label="Password:")
        lbl_p1.add_css_class("option-desc")
        lbl_p1.set_halign(Gtk.Align.START)
        self.enc_inputs_box.append(lbl_p1)

        self.entry_enc_pass = Gtk.PasswordEntry()
        self.entry_enc_pass.set_show_peek_icon(True)
        self.enc_inputs_box.append(self.entry_enc_pass)

        lbl_p2 = Gtk.Label(label="Confirm password:")
        lbl_p2.add_css_class("option-desc")
        lbl_p2.set_halign(Gtk.Align.START)
        self.enc_inputs_box.append(lbl_p2)

        self.entry_enc_confirm = Gtk.PasswordEntry()
        self.entry_enc_confirm.set_show_peek_icon(True)
        self.enc_inputs_box.append(self.entry_enc_confirm)

        self.lbl_enc_error = Gtk.Label()
        self.lbl_enc_error.add_css_class("validation-error")
        self.lbl_enc_error.set_halign(Gtk.Align.START)
        self.lbl_enc_error.set_visible(False)
        self.enc_inputs_box.append(self.lbl_enc_error)

        row_encryption.append(self.enc_inputs_box)

        def on_enc_toggled(chk):
            is_active = chk.get_active()
            self.enc_inputs_box.set_visible(is_active)
            if not is_active:
                self.lbl_enc_error.set_visible(False)

        self.chk_encryption.connect("toggled", on_enc_toggled)
        opt_group.append(row_encryption)
        box.append(opt_group)

        nav_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=16)
        nav_box.set_halign(Gtk.Align.CENTER)
        nav_box.set_margin_top(10)

        btn_back = Gtk.Button(label="Back")
        btn_back.add_css_class("secondary-action")
        def on_filevault_back(b):
            if self.install_mode == "dualboot":
                self.stack.set_visible_child_name("install_partition_select")
            elif self.install_mode == "dualboot_shrink" or getattr(self, "shrink_plan", None):
                self.stack.set_visible_child_name("install_dual_wizard")
            else:
                self.stack.set_visible_child_name("install_mode_select")
        btn_back.connect("clicked", on_filevault_back)
        nav_box.append(btn_back)

        btn_continue = Gtk.Button(label="Continue")
        btn_continue.add_css_class("suggested-action")
        btn_continue.connect("clicked", self._on_filevault_continue_clicked)
        nav_box.append(btn_continue)

        box.append(nav_box)
        self.stack.add_named(box, "install_filevault")

    def _on_broadcom_chk_toggled(self, chk):
        if getattr(self, '_updating_master_checkbox', False):
            return
        active = chk.get_active()
        self.install_broadcom = active
        for k in self.drivers_selected:
            self.drivers_selected[k] = active
        self._updating_selection_ui = True
        for item_id, w in getattr(self, 'drv_check_widgets', {}).items():
            w.set_active(active)
        self._updating_selection_ui = False
        self._update_drivers_summary_label()

    def _on_extra_chk_toggled(self, chk):
        if getattr(self, '_updating_master_checkbox', False):
            return
        active = chk.get_active()
        self.install_extra_packages = active
        for k in self.packages_selected:
            self.packages_selected[k] = active
        self._updating_selection_ui = True
        for item_id, w in getattr(self, 'pkg_check_widgets', {}).items():
            w.set_active(active)
        self._updating_selection_ui = False
        self._update_packages_summary_label()

    def _update_drivers_summary_label(self):
        sel_count = sum(1 for v in self.drivers_selected.values() if v)
        total = len(DRIVER_ITEMS)
        if hasattr(self, 'lbl_b_desc'):
            self.lbl_b_desc.set_text(f"Selected drivers: {sel_count}/{total}. Click 'Customize...' to change.")

    def _update_packages_summary_label(self):
        sel_count = sum(1 for v in self.packages_selected.values() if v)
        total = len(EXTRA_PACKAGES_ITEMS)
        if hasattr(self, 'lbl_e_desc'):
            self.lbl_e_desc.set_text(f"Selected components: {sel_count}/{total} (Highly Recommended). Click 'Customize...' to change.")

    def _on_individual_pkg_toggled(self, chk):
        if getattr(self, '_updating_selection_ui', False):
            return
        item_id = getattr(chk, 'item_id', None)
        if item_id:
            self.packages_selected[item_id] = chk.get_active()
        self._sync_packages_selection()

    def _on_individual_drv_toggled(self, chk):
        if getattr(self, '_updating_selection_ui', False):
            return
        item_id = getattr(chk, 'item_id', None)
        if item_id:
            self.drivers_selected[item_id] = chk.get_active()
        self._sync_drivers_selection()

    def _sync_packages_selection(self):
        for item_id, chk in getattr(self, 'pkg_check_widgets', {}).items():
            self.packages_selected[item_id] = chk.get_active()
        sel_count = sum(1 for v in self.packages_selected.values() if v)
        self.install_extra_packages = sel_count > 0
        if hasattr(self, 'chk_extra'):
            self._updating_master_checkbox = True
            self.chk_extra.set_active(self.install_extra_packages)
            self._updating_master_checkbox = False
            self._update_packages_summary_label()
        if hasattr(self, 'btn_pkg_toggle_all'):
            any_unchecked = any(not v for v in self.packages_selected.values())
            self.btn_pkg_toggle_all.set_label("Select All" if any_unchecked else "Deselect All")

    def _sync_drivers_selection(self):
        for item_id, chk in getattr(self, 'drv_check_widgets', {}).items():
            self.drivers_selected[item_id] = chk.get_active()
        sel_count = sum(1 for v in self.drivers_selected.values() if v)
        self.install_broadcom = self.drivers_selected.get("broadcom", False)
        if hasattr(self, 'chk_broadcom'):
            self._updating_master_checkbox = True
            self.chk_broadcom.set_active(sel_count > 0)
            self._updating_master_checkbox = False
            self._update_drivers_summary_label()
        if hasattr(self, 'btn_drv_toggle_all'):
            any_unchecked = any(not v for v in self.drivers_selected.values())
            self.btn_drv_toggle_all.set_label("Select All" if any_unchecked else "Deselect All")

    def build_packages_selection_screen(self):
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        box.set_valign(Gtk.Align.CENTER)
        box.set_halign(Gtk.Align.CENTER)
        box.set_size_request(520, -1)

        image = self.get_logo_image(56, is_installer=True)
        box.append(image)

        title = Gtk.Label()
        title.set_markup("<span font_weight='bold' size='15000'>Select Individual Packages</span>")
        box.append(title)

        subtitle = Gtk.Label(label="Select the individual applications and components to include:")
        subtitle.add_css_class("progress-text")
        box.append(subtitle)

        # Scrolled container
        scrolled = Gtk.ScrolledWindow()
        scrolled.set_min_content_height(250)
        scrolled.set_max_content_height(280)
        scrolled.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)
        scrolled.set_propagate_natural_height(True)

        listbox = Gtk.ListBox()
        listbox.add_css_class("options-group")
        listbox.set_selection_mode(Gtk.SelectionMode.NONE)

        self.pkg_check_widgets = {}
        for item in EXTRA_PACKAGES_ITEMS:
            row = Gtk.ListBoxRow()
            r_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=10)
            r_box.add_css_class("option-row")
            r_box.set_margin_top(4)
            r_box.set_margin_bottom(4)
            r_box.set_margin_start(8)
            r_box.set_margin_end(8)

            txt_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=1)
            txt_box.set_hexpand(True)
            lbl_title = Gtk.Label()
            lbl_title.set_markup(f"<b>{GLib.markup_escape_text(item['name'])}</b>")
            lbl_title.set_halign(Gtk.Align.START)
            txt_box.append(lbl_title)

            lbl_desc = Gtk.Label(label=item['desc'])
            lbl_desc.add_css_class("option-desc")
            lbl_desc.set_halign(Gtk.Align.START)
            lbl_desc.set_wrap(True)
            lbl_desc.set_max_width_chars(44)
            txt_box.append(lbl_desc)
            r_box.append(txt_box)

            chk = Gtk.CheckButton()
            chk.set_active(self.packages_selected.get(item['id'], True))
            chk.set_valign(Gtk.Align.CENTER)
            chk.item_id = item['id']
            chk.connect("toggled", self._on_individual_pkg_toggled)
            self.pkg_check_widgets[item['id']] = chk
            r_box.append(chk)

            row.set_child(r_box)
            listbox.append(row)

        scrolled.set_child(listbox)
        box.append(scrolled)

        # Action Buttons
        btn_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=12)
        btn_box.set_halign(Gtk.Align.CENTER)
        btn_box.set_margin_top(8)

        self.btn_pkg_toggle_all = Gtk.Button(label="Deselect All")
        self.btn_pkg_toggle_all.add_css_class("secondary-action")
        self.btn_pkg_toggle_all.connect("clicked", self._on_pkg_toggle_all_clicked)
        btn_box.append(self.btn_pkg_toggle_all)

        btn_back = Gtk.Button(label="Back")
        btn_back.add_css_class("secondary-action")
        btn_back.connect("clicked", self._on_pkg_select_back_clicked)
        btn_box.append(btn_back)

        btn_continue = Gtk.Button(label="Continue")
        btn_continue.add_css_class("suggested-action")
        btn_continue.connect("clicked", self._on_pkg_select_continue_clicked)
        btn_box.append(btn_continue)

        box.append(btn_box)
        self.stack.add_named(box, "install_packages_select")

    def build_drivers_selection_screen(self):
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        box.set_valign(Gtk.Align.CENTER)
        box.set_halign(Gtk.Align.CENTER)
        box.set_size_request(520, -1)

        image = self.get_logo_image(56, is_installer=True)
        box.append(image)

        title = Gtk.Label()
        title.set_markup("<span font_weight='bold' size='15000'>Select Hardware Drivers &amp; Firmware</span>")
        box.append(title)

        subtitle = Gtk.Label(label="Select the individual hardware drivers and firmware to include:")
        subtitle.add_css_class("progress-text")
        box.append(subtitle)

        # Scrolled container
        scrolled = Gtk.ScrolledWindow()
        scrolled.set_min_content_height(220)
        scrolled.set_max_content_height(260)
        scrolled.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)
        scrolled.set_propagate_natural_height(True)

        listbox = Gtk.ListBox()
        listbox.add_css_class("options-group")
        listbox.set_selection_mode(Gtk.SelectionMode.NONE)

        self.drv_check_widgets = {}
        for item in DRIVER_ITEMS:
            row = Gtk.ListBoxRow()
            r_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=10)
            r_box.add_css_class("option-row")
            r_box.set_margin_top(4)
            r_box.set_margin_bottom(4)
            r_box.set_margin_start(8)
            r_box.set_margin_end(8)

            txt_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=1)
            txt_box.set_hexpand(True)
            lbl_title = Gtk.Label()
            lbl_title.set_markup(f"<b>{GLib.markup_escape_text(item['name'])}</b>")
            lbl_title.set_halign(Gtk.Align.START)
            txt_box.append(lbl_title)

            lbl_desc = Gtk.Label(label=item['desc'])
            lbl_desc.add_css_class("option-desc")
            lbl_desc.set_halign(Gtk.Align.START)
            lbl_desc.set_wrap(True)
            lbl_desc.set_max_width_chars(44)
            txt_box.append(lbl_desc)
            r_box.append(txt_box)

            chk = Gtk.CheckButton()
            chk.set_active(self.drivers_selected.get(item['id'], True))
            chk.set_valign(Gtk.Align.CENTER)
            chk.item_id = item['id']
            chk.connect("toggled", self._on_individual_drv_toggled)
            self.drv_check_widgets[item['id']] = chk
            r_box.append(chk)

            row.set_child(r_box)
            listbox.append(row)

        scrolled.set_child(listbox)
        box.append(scrolled)

        # Action Buttons
        btn_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=12)
        btn_box.set_halign(Gtk.Align.CENTER)
        btn_box.set_margin_top(8)

        self.btn_drv_toggle_all = Gtk.Button(label="Deselect All")
        self.btn_drv_toggle_all.add_css_class("secondary-action")
        self.btn_drv_toggle_all.connect("clicked", self._on_drv_toggle_all_clicked)
        btn_box.append(self.btn_drv_toggle_all)

        btn_back = Gtk.Button(label="Back")
        btn_back.add_css_class("secondary-action")
        btn_back.connect("clicked", self._on_drv_select_back_clicked)
        btn_box.append(btn_back)

        btn_continue = Gtk.Button(label="Continue")
        btn_continue.add_css_class("suggested-action")
        btn_continue.connect("clicked", self._on_drv_select_continue_clicked)
        btn_box.append(btn_continue)

        box.append(btn_box)
        self.stack.add_named(box, "install_drivers_select")

    def _on_pkg_toggle_all_clicked(self, btn):
        any_unchecked = any(not chk.get_active() for chk in self.pkg_check_widgets.values())
        for chk in self.pkg_check_widgets.values():
            chk.set_active(any_unchecked)
        self.btn_pkg_toggle_all.set_label("Deselect All" if any_unchecked else "Select All")
        self._sync_packages_selection()

    def _on_drv_toggle_all_clicked(self, btn):
        any_unchecked = any(not chk.get_active() for chk in self.drv_check_widgets.values())
        for chk in self.drv_check_widgets.values():
            chk.set_active(any_unchecked)
        self.btn_drv_toggle_all.set_label("Deselect All" if any_unchecked else "Select All")
        self._sync_drivers_selection()

    def _show_packages_selection_screen(self, return_screen="install_options"):
        self.packages_select_return_screen = return_screen
        self._updating_selection_ui = True
        for item_id, chk in self.pkg_check_widgets.items():
            chk.set_active(self.packages_selected.get(item_id, True))
        self._updating_selection_ui = False
        any_unchecked = any(not chk.get_active() for chk in self.pkg_check_widgets.values())
        self.btn_pkg_toggle_all.set_label("Select All" if any_unchecked else "Deselect All")
        self.stack.set_visible_child_name("install_packages_select")

    def _show_drivers_selection_screen(self, return_screen="install_options"):
        self.drivers_select_return_screen = return_screen
        self._updating_selection_ui = True
        for item_id, chk in self.drv_check_widgets.items():
            chk.set_active(self.drivers_selected.get(item_id, True))
        self._updating_selection_ui = False
        any_unchecked = any(not chk.get_active() for chk in self.drv_check_widgets.values())
        self.btn_drv_toggle_all.set_label("Select All" if any_unchecked else "Deselect All")
        self.stack.set_visible_child_name("install_drivers_select")

    def _on_pkg_select_back_clicked(self, btn):
        self._sync_packages_selection()
        self.stack.set_visible_child_name(self.packages_select_return_screen)

    def _on_drv_select_back_clicked(self, btn):
        self._sync_drivers_selection()
        self.stack.set_visible_child_name(self.drivers_select_return_screen)

    def _on_pkg_select_continue_clicked(self, btn):
        self._sync_packages_selection()
        if self.packages_select_return_screen == "utilities":
            self.selected_action = "packages"
            if self.install_extra_packages:
                self._show_network_check_screen()
            else:
                self.stack.set_visible_child_name("utilities")
        else:
            self.stack.set_visible_child_name("install_options")

    def _on_drv_select_continue_clicked(self, btn):
        self._sync_drivers_selection()
        sel_count = sum(1 for v in self.drivers_selected.values() if v)
        if self.drivers_select_return_screen == "utilities":
            self.selected_action = "drivers"
            if sel_count > 0:
                self._show_network_check_screen()
            else:
                self.stack.set_visible_child_name("utilities")
        else:
            self.stack.set_visible_child_name("install_options")

    def _open_logs_viewer(self):
        log_dir = "/var/log/pulsaros"
        os.makedirs(log_dir, exist_ok=True)
        try:
            os.chmod(log_dir, 0o755)
            for root_d, dirs, files in os.walk(log_dir):
                for f in files:
                    try:
                        os.chmod(os.path.join(root_d, f), 0o644)
                    except Exception:
                        pass
        except Exception:
            pass
        self._popen_as_user(f"nautilus {log_dir} || gio open {log_dir} || xdg-open {log_dir} || gnome-text-editor {log_dir}/installer.log || xterm -title 'Pulsar OS Logs' -e less {log_dir}/installer.log")

    def _show_options_screen(self, show_apps=True):
        self._update_packages_summary_label()
        self._update_drivers_summary_label()

        # Check UEFI on GRUB ISO
        self.uefi_notice_box.set_visible(self._is_uefi_grub_incompatible())
        self.stack.set_visible_child_name("install_apps" if show_apps else "install_options")

    def _on_options_back_clicked(self, btn):
        self.stack.set_visible_child_name("install_apps")

    def _on_options_continue_clicked(self, btn):
        if self._is_uefi_grub_incompatible():
            self.stack.set_visible_child_name("install_uefi_incompatible")
            return

        self.install_broadcom = self.chk_broadcom.get_active()
        self.install_extra_packages = self.chk_extra.get_active()
        self.install_hibernation = self.chk_hibernation.get_active()
        self.stack.set_visible_child_name("install_filevault")

    def _on_filevault_continue_clicked(self, btn):
        if self.chk_encryption.get_active():
            pass1 = self.entry_enc_pass.get_text().strip()
            pass2 = self.entry_enc_confirm.get_text().strip()
            if not pass1:
                self.lbl_enc_error.set_text("Please enter an encryption password.")
                self.lbl_enc_error.set_visible(True)
                return
            if len(pass1) < 6:
                self.lbl_enc_error.set_text("Password must be at least 6 characters long.")
                self.lbl_enc_error.set_visible(True)
                return
            if pass1 != pass2:
                self.lbl_enc_error.set_text("Passwords do not match. Please re-enter.")
                self.lbl_enc_error.set_visible(True)
                return
            self.lbl_enc_error.set_visible(False)
            self.install_encryption = True
            self.encryption_passphrase = pass1
        else:
            self.install_encryption = False
            self.encryption_passphrase = ""

        is_efi = os.path.exists("/sys/firmware/efi")
        refind_available = any(
            os.path.exists(p)
            for p in (
                "/usr/bin/refind-install",
                "/usr/sbin/refind-install",
                "/bin/refind-install",
            )
        )
        if is_efi and refind_available:
            self.selected_bootloader = "refind"
        else:
            self.selected_bootloader = "grub"

        self.selected_app_suite = "pulsar_next"
        self.is_offline_install = True
        self.install_extra_packages = False
        self._proceed_to_bootloader_screen()

    def _proceed_to_bootloader_screen(self):
        is_efi = os.path.exists("/sys/firmware/efi")
        is_dual = self.install_mode in ("dualboot", "dualboot_auto", "dualboot_shrink")
        self.card_boot_refind.set_sensitive(is_efi)
        self.card_boot_refind.set_visible(is_efi)

        # Titles stay "Modern, macOS-style (rEFInd)" / "Classic (GRUB)"; only the preselection changes.
        self.card_boot_refind.title_lbl.set_label("Modern, macOS-style (rEFInd)")
        if is_dual or not is_efi:
            self.card_boot_grub.title_lbl.set_label("Classic (GRUB) — recommended for Dual Boot" if is_dual else "Classic (GRUB)")
            self.on_bootloader_selected(self.card_boot_grub)
        else:
            self.card_boot_grub.title_lbl.set_label("Classic (GRUB)")
            self.on_bootloader_selected(self.card_boot_refind)

        self.stack.set_visible_child_name("install_bootloader_select")

    def build_install_bootloader_select_screen(self):
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=12)
        box.set_valign(Gtk.Align.CENTER)
        box.set_halign(Gtk.Align.CENTER)
        box.set_size_request(460, -1)

        image = self.get_logo_image(80, is_installer=True)
        box.append(image)

        title = Gtk.Label()
        title.set_markup("<span font_weight='bold' size='18000'>Bootloader</span>")
        box.append(title)

        subtitle = Gtk.Label(label="Choose which bootloader to install for starting Pulsar OS.")
        subtitle.add_css_class("welcome-subtitle")
        subtitle.set_wrap(True)
        subtitle.set_justify(Gtk.Justification.CENTER)
        box.append(subtitle)

        cards_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        cards_box.set_margin_top(4)
        cards_box.set_margin_bottom(8)

        self.card_boot_refind = InstallModeCard(
            "refind",
            "Modern, macOS-style (rEFInd)",
            "A more comfortable design, similar to a Mac.",
            None,
            self.on_bootloader_selected
        )
        cards_box.append(self.card_boot_refind)

        self.card_boot_grub = InstallModeCard(
            "grub",
            "Classic (GRUB)",
            "The traditional boot menu. Recommended for Dual Boot alongside Windows or other Linux systems.",
            None,
            self.on_bootloader_selected
        )
        cards_box.append(self.card_boot_grub)

        box.append(cards_box)

        nav_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=16)
        nav_box.set_halign(Gtk.Align.CENTER)
        nav_box.set_margin_top(8)

        btn_back = Gtk.Button(label="Back")
        btn_back.add_css_class("secondary-action")
        btn_back.connect("clicked", lambda x: self.stack.set_visible_child_name("install_filevault"))
        nav_box.append(btn_back)

        self.btn_boot_continue = Gtk.Button(label="Continue")
        self.btn_boot_continue.add_css_class("suggested-action")
        self.btn_boot_continue.connect("clicked", lambda x: self._proceed_to_confirm_screen())
        nav_box.append(self.btn_boot_continue)

        box.append(nav_box)
        self.stack.add_named(box, "install_bootloader_select")

    def on_bootloader_selected(self, selected_card):
        self.card_boot_refind.remove_css_class("selected")
        self.card_boot_grub.remove_css_class("selected")
        selected_card.add_css_class("selected")
        self.selected_bootloader = selected_card.mode_id

    def build_install_confirm_screen(self):
        self.build_install_bootloader_select_screen()
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=10)
        box.set_valign(Gtk.Align.CENTER)
        box.set_halign(Gtk.Align.CENTER)
        box.set_size_request(460, -1)

        if "DEMO_MODE" in os.environ:
            demo_banner = Gtk.Label(label="⚠ DEMO MODE — No changes will be made to your system")
            demo_banner.add_css_class("demo-banner")
            box.append(demo_banner)

        image = self.get_logo_image(80, is_installer=True)
        box.append(image)

        title = Gtk.Label()
        title.set_markup("<span font_weight='bold' size='18000'>Ready to Install</span>")
        box.append(title)

        subtitle = Gtk.Label(label="Click Install to begin setting up Pulsar OS on your computer.")
        subtitle.add_css_class("progress-text")
        box.append(subtitle)

        # Summary: the disk icon, its name underneath, then the warning
        self.confirm_summary_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6)
        self.confirm_summary_box.set_halign(Gtk.Align.CENTER)
        self.confirm_summary_box.set_margin_top(6)

        self.confirm_disk_icon = _make_disk_image("drive-harddisk.svg", "drive-harddisk", 72)
        self.confirm_disk_icon.set_halign(Gtk.Align.CENTER)
        self.confirm_summary_box.append(self.confirm_disk_icon)

        self.confirm_target_lbl = Gtk.Label()
        self.confirm_target_lbl.add_css_class("summary-line")
        self.confirm_target_lbl.set_justify(Gtk.Justification.CENTER)
        self.confirm_summary_box.append(self.confirm_target_lbl)

        self.confirm_mode_lbl = Gtk.Label()
        self.confirm_mode_lbl.add_css_class("utility-desc-lbl")
        self.confirm_mode_lbl.set_wrap(True)
        self.confirm_mode_lbl.set_max_width_chars(46)
        self.confirm_mode_lbl.set_justify(Gtk.Justification.CENTER)
        self.confirm_summary_box.append(self.confirm_mode_lbl)

        self.confirm_warning_lbl = Gtk.Label()
        self.confirm_warning_lbl.add_css_class("summary-warning")
        self.confirm_warning_lbl.set_wrap(True)
        self.confirm_warning_lbl.set_max_width_chars(46)
        self.confirm_warning_lbl.set_justify(Gtk.Justification.CENTER)
        self.confirm_summary_box.append(self.confirm_warning_lbl)

        self.confirm_options_lbl = Gtk.Label()      # not shown: the list of features is not needed

        box.append(self.confirm_summary_box)

        # Navigation row
        nav_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=16)
        nav_box.set_halign(Gtk.Align.CENTER)
        nav_box.set_margin_top(10)

        btn_back = Gtk.Button(label="Back")
        btn_back.add_css_class("secondary-action")
        btn_back.connect("clicked", lambda x: self.stack.set_visible_child_name("install_bootloader_select"))
        nav_box.append(btn_back)

        btn_install = Gtk.Button(label="Install Pulsar OS")
        btn_install.add_css_class("suggested-action")
        btn_install.connect("clicked", lambda x: self._start_installation())
        nav_box.append(btn_install)

        box.append(nav_box)
        self.stack.add_named(box, "install_confirm")

    def _proceed_to_confirm_screen(self):
        disk_name = self.pending_disk_name or "Disk"
        BACKUP = " We recommend making a backup if you store valuable data on this device."
        plan = getattr(self, "shrink_plan", None)
        if self.install_mode == "dualboot_shrink" and plan and plan.get("kind") == "shrink":
            give = plan["give_b"] // ir.GIB
            self.confirm_target_lbl.set_markup(f"<b>New {give} GB partition</b> on {GLib.markup_escape_text(disk_name)}")
            self.confirm_mode_lbl.set_markup(f"Made by shrinking {GLib.markup_escape_text(plan['part_title'])} ({GLib.markup_escape_text(plan['os_name'])}). Your files in it stay.")
            self.confirm_warning_lbl.set_markup("⚠️ The partition will be resized to make room. It is a delicate operation." + BACKUP)
        elif self.install_mode == "dualboot" and self.target_partition:
            info = getattr(self, "target_partition_info", None) or {}
            self.confirm_target_lbl.set_markup(f"<b>{GLib.markup_escape_text(self.target_partition.replace('/dev/', ''))}</b>")
            self.confirm_mode_lbl.set_markup(GLib.markup_escape_text(info.get("os_desc", "") or "Selected partition"))
            self.confirm_warning_lbl.set_markup("⚠️ The contents of the selected disk partition will be erased." + BACKUP)
        elif self.install_mode == "dualboot_auto" and getattr(self, "auto_free_region", None):
            free_gb = self.auto_free_region[2] / (1024 ** 3)
            self.confirm_target_lbl.set_markup(f"<b>Free space on {GLib.markup_escape_text(disk_name)}</b> ({free_gb:.0f} GB)")
            self.confirm_mode_lbl.set_markup("Pulsar OS will only use the unallocated space.")
            self.confirm_warning_lbl.set_markup("Existing systems and files are not touched.")
        else:
            size = ""
            card = getattr(self, "selected_disk_card", None)
            if card:
                m = re.search(r"\(([^)]+)\)", card.disk_info.get("name", ""))
                size = f" ({m.group(1)})" if m else ""
            self.confirm_target_lbl.set_markup(f"<b>{GLib.markup_escape_text(disk_name)}</b>{GLib.markup_escape_text(size)}")
            self.confirm_mode_lbl.set_markup("Fresh installation on the whole disk")
            self.confirm_warning_lbl.set_markup("⚠️ The contents of the selected disk will be erased." + BACKUP)

        features = []
        features.append("Pulsar Next Experience")
        features.append("Offline Fast Installation")
        features.append("Boot menu: Modern, macOS-style (rEFInd)" if getattr(self, "selected_bootloader", "refind") == "refind" else "Boot menu: Classic (GRUB)")
        if self.install_encryption:
            features.append("DiskVault (LUKS2 encryption)")
        feat_str = GLib.markup_escape_text(", ".join(features)) if features else "Standard"
        self.confirm_options_lbl.set_markup(f"<b>Features:</b> {feat_str}")

        self.stack.set_visible_child_name("install_confirm")


    def build_install_progress_screen(self):
        self.progress_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        self.progress_box.set_valign(Gtk.Align.CENTER)
        self.progress_box.set_halign(Gtk.Align.CENTER)
        box = self.progress_box
        
        # ── Collapsible Hero Header (slides up and disappears after 3 seconds) ──
        self.hero_revealer = Gtk.Revealer()
        self.hero_revealer.set_transition_type(Gtk.RevealerTransitionType.SLIDE_UP)
        self.hero_revealer.set_transition_duration(800)
        
        hero_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6)
        hero_box.set_halign(Gtk.Align.CENTER)
        
        self.image = self.get_logo_image(90, is_installer=True)
        hero_box.append(self.image)
        
        self.title_label = Gtk.Label()          # the full logo already carries the name
        hero_box.append(self.title_label)
        
        self.progress_subtitle = Gtk.Label(label="Pulsar OS will be installed on the selected disk.")
        self.progress_subtitle.add_css_class("progress-text")
        hero_box.append(self.progress_subtitle)
        
        # Target disk visual box (Apple-style disk icon + disk name)
        self.target_disk_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=3)
        self.target_disk_box.add_css_class("target-disk-box")
        self.target_disk_box.set_halign(Gtk.Align.CENTER)
        
        self.target_disk_icon = _make_disk_image("drive-harddisk.svg", "drive-harddisk", 42)
        self.target_disk_box.append(self.target_disk_icon)
        
        self.target_disk_name_lbl = Gtk.Label(label="Target Disk")
        self.target_disk_name_lbl.add_css_class("target-disk-name")
        self.target_disk_box.append(self.target_disk_name_lbl)
        hero_box.append(self.target_disk_box)
        
        self.hero_revealer.set_child(hero_box)
        self.hero_revealer.set_reveal_child(True)
        box.append(self.hero_revealer)
        
        # ── Persistent Progress Status (stays pinned at top after header collapses) ──
        self.progress_info_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6)
        self.progress_info_box.set_halign(Gtk.Align.CENTER)
        self.progress_info_box.set_margin_top(4)
        self.progress_info_box.set_margin_bottom(8)
        
        self.progress_bar = Gtk.ProgressBar()
        self.progress_bar.add_css_class("progress-bar-thin")
        self.progress_bar.set_size_request(380, -1)
        self.progress_info_box.append(self.progress_bar)
        
        self.progress_label = Gtk.Label(label="Preparing installation...")
        self.progress_label.add_css_class("progress-text")
        self.progress_info_box.append(self.progress_label)
        box.append(self.progress_info_box)
        
        # ── Inline log panel (hidden by default, toggled by terminal button) ──
        self.log_panel = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=0)
        self.log_panel.set_vexpand(True)
        self.log_panel.set_hexpand(True)
        self.log_panel.set_visible(False)

        log_scrolled = Gtk.ScrolledWindow()
        log_scrolled.set_hexpand(True)
        log_scrolled.set_vexpand(True)
        log_scrolled.set_policy(Gtk.PolicyType.AUTOMATIC, Gtk.PolicyType.AUTOMATIC)
        log_scrolled.add_css_class("live-log-view-flat")

        self.log_text_view = Gtk.TextView()
        self.log_text_view.set_editable(False)
        self.log_text_view.set_monospace(True)
        self.log_text_view.set_wrap_mode(Gtk.WrapMode.WORD_CHAR)
        self.log_text_view.add_css_class("live-log-text")
        self.log_buffer = self.log_text_view.get_buffer()
        log_scrolled.set_child(self.log_text_view)
        self.log_panel.append(log_scrolled)
        box.append(self.log_panel)

        # Bottom controls row (Cancel / Restart System button centered, flat terminal log button on bottom right)
        bottom_row = Gtk.CenterBox()
        bottom_row.set_margin_top(8)
        bottom_row.set_size_request(340, -1)

        self.btn_install_action = Gtk.Button(label="Cancel")
        self.btn_install_action.add_css_class("secondary-action")
        self.btn_install_action.set_size_request(130, -1)
        self.btn_install_action.connect("clicked", self.on_progress_cancel_clicked)
        bottom_row.set_center_widget(self.btn_install_action)
        
        self.btn_log = Gtk.Button()
        self.btn_log.set_icon_name("utilities-terminal-symbolic")
        self.btn_log.set_tooltip_text("Show Installer Log")
        self.btn_log.add_css_class("terminal-btn")
        self.btn_log.connect("clicked", self.on_show_live_log_clicked)
        bottom_row.set_end_widget(self.btn_log)
        
        box.append(bottom_row)

        self.btn_finish_flydrop = Gtk.Button(label="Send Logs via FlyDrop")
        self.btn_finish_flydrop.add_css_class("secondary-action")
        self.btn_finish_flydrop.set_halign(Gtk.Align.CENTER)
        self.btn_finish_flydrop.set_margin_top(6)
        self.btn_finish_flydrop.set_visible(False)
        self.btn_finish_flydrop.connect("clicked", lambda x: self._send_logs_via_flydrop())
        box.append(self.btn_finish_flydrop)
        
        self.stack.add_named(self.progress_box, "install_progress")

    def _collapse_hero_header(self):
        self._collapse_timer_id = 0
        if hasattr(self, 'hero_revealer') and self.hero_revealer:
            self.hero_revealer.set_reveal_child(False)
        return GLib.SOURCE_REMOVE
        self.log_panel.set_hexpand(True)
        self.log_panel.set_visible(False)

        log_scrolled = Gtk.ScrolledWindow()
        log_scrolled.set_hexpand(True)
        log_scrolled.set_vexpand(True)
        log_scrolled.set_policy(Gtk.PolicyType.AUTOMATIC, Gtk.PolicyType.AUTOMATIC)
        log_scrolled.add_css_class("live-log-view-flat")

        self.log_text_view = Gtk.TextView()
        self.log_text_view.set_editable(False)
        self.log_text_view.set_monospace(True)
        self.log_text_view.set_wrap_mode(Gtk.WrapMode.WORD_CHAR)
        self.log_text_view.add_css_class("live-log-text")
        self.log_buffer = self.log_text_view.get_buffer()
        log_scrolled.set_child(self.log_text_view)
        self.log_panel.append(log_scrolled)
        box.append(self.log_panel)

        # Bottom controls row (Cancel / Restart System button centered, flat terminal log button on bottom right)
        bottom_row = Gtk.CenterBox()
        bottom_row.set_margin_top(8)
        bottom_row.set_size_request(340, -1)

        self.btn_install_action = Gtk.Button(label="Cancel")
        self.btn_install_action.add_css_class("secondary-action")
        self.btn_install_action.set_size_request(130, -1)
        self.btn_install_action.connect("clicked", self.on_progress_cancel_clicked)
        bottom_row.set_center_widget(self.btn_install_action)
        
        self.btn_log = Gtk.Button()
        self.btn_log.set_icon_name("utilities-terminal-symbolic")
        self.btn_log.set_tooltip_text("Show Installer Log")
        self.btn_log.add_css_class("terminal-btn")
        self.btn_log.connect("clicked", self.on_show_live_log_clicked)
        bottom_row.set_end_widget(self.btn_log)
        
        box.append(bottom_row)

        self.btn_finish_flydrop = Gtk.Button(label="Send Logs via FlyDrop")
        self.btn_finish_flydrop.add_css_class("secondary-action")
        self.btn_finish_flydrop.set_halign(Gtk.Align.CENTER)
        self.btn_finish_flydrop.set_margin_top(6)
        self.btn_finish_flydrop.set_visible(False)
        self.btn_finish_flydrop.connect("clicked", lambda x: self._send_logs_via_flydrop())
        box.append(self.btn_finish_flydrop)
        
        self.stack.add_named(self.progress_box, "install_progress")

    def _setup_feature_slides(self):
        pass

    def _populate_feature_stack(self, items):
        pass

    def _start_feature_carousel(self):
        pass

    def _advance_feature_slide(self):
        return GLib.SOURCE_REMOVE

    def _stop_feature_carousel(self):
        self._carousel_timer_id = 0

    def build_install_error_screen(self):
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        box.set_valign(Gtk.Align.CENTER)
        box.set_halign(Gtk.Align.CENTER)
        box.set_size_request(480, -1)

        icon = _make_disk_image("sad-face.png", "face-sad-symbolic", 64)
        icon.set_halign(Gtk.Align.CENTER)
        box.append(icon)

        title = Gtk.Label()
        title.set_markup("<span font_weight='bold' size='17000'>The installation could not be completed</span>")
        box.append(title)

        desc = Gtk.Label(label="Nothing to worry about: we will help you. Here is the technical log, in case it helps.")
        desc.add_css_class("progress-text")
        desc.set_wrap(True)
        desc.set_max_width_chars(52)
        desc.set_justify(Gtk.Justification.CENTER)
        box.append(desc)

        scrolled = Gtk.ScrolledWindow()
        scrolled.set_min_content_height(90)
        scrolled.set_max_content_height(90)
        scrolled.set_min_content_width(440)
        scrolled.set_policy(Gtk.PolicyType.AUTOMATIC, Gtk.PolicyType.AUTOMATIC)
        scrolled.add_css_class("error-log-view")

        self.error_log_text = Gtk.TextView()
        self.error_log_text.set_editable(False)
        self.error_log_text.set_monospace(True)
        self.error_log_text.set_wrap_mode(Gtk.WrapMode.WORD)
        self.error_log_text.add_css_class("error-log-text")
        scrolled.set_child(self.error_log_text)
        box.append(scrolled)

        def qr_block(png, caption):
            col = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=2)
            img = _make_disk_image(png, "image-missing", 92)
            img.set_halign(Gtk.Align.CENTER)
            col.append(img)
            lbl = Gtk.Label(label=caption)
            lbl.add_css_class("utility-desc-lbl")
            col.append(lbl)
            return col

        steps = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=18)
        steps.set_halign(Gtk.Align.CENTER)
        steps.set_margin_top(6)

        step1 = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=4)
        s1 = Gtk.Label()
        s1.set_markup("<b>1.</b> Join one of our support channels")
        s1.set_halign(Gtk.Align.START)
        step1.append(s1)
        qrs = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=10)
        qrs.append(qr_block("qr-discord.png", "link.inled.es/discord"))
        qrs.append(qr_block("qr-telegram.png", "link.inled.es/telegram"))
        step1.append(qrs)
        steps.append(step1)

        step2 = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=4)
        step2.set_size_request(210, -1)
        s2 = Gtk.Label()
        s2.set_markup("<b>2.</b> Press the button to open FlyDrop and download LocalSend on your phone (QR) to send yourself the logs. If we ask for them, upload them to Discord or Telegram.")
        s2.set_wrap(True)
        s2.set_max_width_chars(30)
        s2.set_xalign(0)
        step2.append(s2)
        row2 = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=10)
        btn_flydrop = Gtk.Button(label="Open FlyDrop")
        btn_flydrop.add_css_class("suggested-action")
        btn_flydrop.set_valign(Gtk.Align.CENTER)
        btn_flydrop.connect("clicked", lambda x: self._send_logs_via_flydrop())
        row2.append(btn_flydrop)
        row2.append(qr_block("qr-localsend.png", "localsend.org"))
        step2.append(row2)
        steps.append(step2)
        box.append(steps)

        nav_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=16)
        nav_box.set_halign(Gtk.Align.CENTER)
        nav_box.set_margin_top(10)

        btn_back = Gtk.Button(label="Back to Disk Select")
        btn_back.add_css_class("secondary-action")
        btn_back.connect("clicked", lambda x: self.stack.set_visible_child_name("install_disk_select"))
        nav_box.append(btn_back)

        btn_reboot = Gtk.Button(label="Restart System")
        btn_reboot.add_css_class("suggested-action")
        btn_reboot.connect("clicked", self.on_progress_cancel_clicked)
        nav_box.append(btn_reboot)

        box.append(nav_box)
        self.stack.add_named(box, "install_error")

    def build_network_check_screen(self):
        """Connectivity slide shown before installing extra packages.

        Detects whether the machine has an active network, tests whether the
        Inled repository (apt.inled.es) is reachable, and offers the user the
        chance to open the GNOME network settings or enable Cloudflare WARP
        (bundled in the minimal ISO) when connectivity is missing or blocked.
        """
        self.net_check_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=10)
        self.net_check_box.set_valign(Gtk.Align.CENTER)
        self.net_check_box.set_halign(Gtk.Align.CENTER)

        self.net_icon = Gtk.Image.new_from_icon_name("network-wireless")
        self.net_icon.set_pixel_size(64)
        self.net_check_box.append(self.net_icon)

        self.net_title = Gtk.Label()
        self.net_title.set_markup("<span font_weight='bold' size='18000'>Check Internet Connection</span>")
        self.net_check_box.append(self.net_title)

        # Spinner shown while checks run (or WARP connects)
        self.net_spinner = Gtk.Spinner()
        self.net_spinner.set_size_request(40, 40)
        self.net_spinner.set_halign(Gtk.Align.CENTER)
        self.net_spinner.set_visible(False)
        self.net_check_box.append(self.net_spinner)

        self.net_status_lbl = Gtk.Label(label="Checking your Internet connection...")
        self.net_status_lbl.add_css_class("net-status")
        self.net_status_lbl.set_wrap(True)
        self.net_check_box.append(self.net_status_lbl)

        self.net_detail_lbl = Gtk.Label(label="")
        self.net_detail_lbl.add_css_class("net-detail")
        self.net_detail_lbl.set_wrap(True)
        self.net_detail_lbl.set_max_width_chars(45)
        self.net_check_box.append(self.net_detail_lbl)

        # Button to open GNOME network settings (shown when no connectivity)
        self.btn_open_network = Gtk.Button(label="Open Network Settings")
        self.btn_open_network.add_css_class("secondary-action")
        self.btn_open_network.set_visible(False)
        self.btn_open_network.set_halign(Gtk.Align.CENTER)
        self.btn_open_network.connect("clicked", self._open_network_settings)
        self.net_check_box.append(self.btn_open_network)

        # Button to enable/activate the Cloudflare WARP VPN (shown when apt.inled.es is blocked)
        self.btn_enable_warp = Gtk.Button(label="Enable Cloudflare WARP VPN")
        self.btn_enable_warp.add_css_class("suggested-action")
        self.btn_enable_warp.set_visible(False)
        self.btn_enable_warp.set_halign(Gtk.Align.CENTER)
        self.btn_enable_warp.connect("clicked", self._enable_warp_vpn)
        self.net_check_box.append(self.btn_enable_warp)

        self.net_warp_lbl = Gtk.Label(label="")
        self.net_warp_lbl.add_css_class("net-detail")
        self.net_warp_lbl.set_wrap(True)
        self.net_warp_lbl.set_max_width_chars(45)
        self.net_warp_lbl.set_visible(False)
        self.net_check_box.append(self.net_warp_lbl)

        nav_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=16)
        nav_box.set_halign(Gtk.Align.CENTER)
        nav_box.set_margin_top(14)

        btn_back = Gtk.Button(label="Back")
        btn_back.add_css_class("secondary-action")
        btn_back.connect("clicked", lambda x: self._on_network_check_back())
        nav_box.append(btn_back)

        self.btn_net_continue = Gtk.Button(label="Continue")
        self.btn_net_continue.add_css_class("suggested-action")
        self.btn_net_continue.set_sensitive(False)
        self.btn_net_continue.connect("clicked", self._net_continue_clicked)
        nav_box.append(self.btn_net_continue)

        self.btn_offline = Gtk.Button(label="Install Offline (Not Recommended)")
        self.btn_offline.add_css_class("flat")
        self.btn_offline.set_visible(True)
        self.btn_offline.connect("clicked", self._on_offline_install_clicked)
        nav_box.append(self.btn_offline)

        self.net_check_box.append(nav_box)
        self.stack.add_named(self.net_check_box, "network_check")

    def _on_offline_install_clicked(self, btn):
        dialog = Adw.MessageDialog(
            transient_for=self,
            heading="Install without Internet?",
            body="An Internet connection is strongly recommended. Without Internet, hardware drivers, firmware updates, and extra applications cannot be downloaded during setup.\n\nOnly the minimal offline base system will be installed. Do you want to proceed anyway?"
        )
        dialog.add_response("cancel", "Back to Network Setup")
        dialog.add_response("proceed", "Proceed Offline")
        dialog.set_response_appearance("proceed", Adw.ResponseAppearance.DESTRUCTIVE)
        dialog.set_default_response("cancel")
        dialog.set_close_response("cancel")

        def on_response(d, response):
            if response == "proceed":
                self.is_offline_install = True
                self.install_extra_packages = False
                self.install_broadcom = False
                for k in self.packages_selected:
                    self.packages_selected[k] = False
                if self.selected_action in ("packages", "drivers"):
                    self.stack.set_visible_child_name("utilities")
                else:
                    self._proceed_to_confirm_screen()

        dialog.connect("response", on_response)
        dialog.present()

    def _set_net_spinner(self, running):
        """Toggle the connectivity spinner (safe to call from worker threads)."""
        def _apply():
            self.net_spinner.set_visible(running)
            if running:
                self.net_spinner.start()
            else:
                self.net_spinner.stop()
        GLib.idle_add(_apply)

    def _show_network_check_screen(self):
        """Reset the connectivity slide and start the network checks."""
        self.net_status_lbl.set_text("Checking your Internet connection...")
        self.net_status_lbl.remove_css_class("ok")
        self.net_status_lbl.remove_css_class("warn")
        self.net_status_lbl.remove_css_class("error")
        self.net_detail_lbl.set_text("")
        self.net_warp_lbl.set_text("")
        self.net_warp_lbl.set_visible(False)
        self.btn_open_network.set_visible(False)
        self.btn_enable_warp.set_visible(False)
        self.btn_net_continue.set_sensitive(False)
        self.btn_offline.set_visible(True)
        self.stack.set_visible_child_name("network_check")
        self._set_net_spinner(True)

        # Run checks in a background thread so the UI does not freeze
        threading.Thread(target=self._network_check_backend, daemon=True).start()

    def _network_check_backend(self):
        """Test global connectivity and reachability of the Inled repository.

        Connectivity is only offered (Continue enabled) when apt.inled.es is
        actually reachable over HTTPS. If there is no network at all we point
        the user at the GNOME network settings; if there is network but the
        Inled repo is blocked/unreachable (censorship) we recommend WARP.
        """
        import socket

        def set_status(css, text):
            def _apply():
                self.net_status_lbl.set_text(text)
                self.net_status_lbl.remove_css_class("ok")
                self.net_status_lbl.remove_css_class("warn")
                self.net_status_lbl.remove_css_class("error")
                self.net_status_lbl.add_css_class(css)
            GLib.idle_add(_apply)

        def set_detail(text):
            GLib.idle_add(lambda: self.net_detail_lbl.set_text(text))

        # 1) Is the machine connected at all (wifi / ethernet)?
        online = False
        try:
            out = subprocess.run(
                ["nmcli", "-t", "-f", "STATE", "general"],
                capture_output=True, text=True, timeout=5,
            )
            online = "connected" in out.stdout
        except Exception:
            pass

        # Fallback: try to reach well-known hosts even if nmcli is unavailable
        if not online:
            for host, port in [("1.1.1.1", 53), ("8.8.8.8", 53), ("1.1.1.1", 443), ("8.8.8.8", 443)]:
                try:
                    socket.setdefaulttimeout(3)
                    s = socket.create_connection((host, port), timeout=3)
                    s.close()
                    online = True
                    break
                except Exception:
                    pass

        if not online:
            try:
                res = subprocess.run(["curl", "-skI", "--max-time", "3", "https://archlinux.org"], capture_output=True, timeout=4)
                if res.returncode == 0:
                    online = True
            except Exception:
                pass

        if not online:
            self._set_net_spinner(False)
            set_status("error", "⚠️ No Internet connection detected.")
            set_detail(
                "Connect to a Wi-Fi or Ethernet network and tap \"Open Network Settings\" to configure it.\n\n"
                "Once connected we will automatically retry the connection to the Inled repository, or you can choose to Install Offline."
            )
            GLib.idle_add(lambda: self.btn_open_network.set_visible(True))
            GLib.idle_add(lambda: self.btn_offline.set_visible(True))
            # Keep polling so the Continue button unlocks as soon as the user connects
            self._poll_until_inled_reachable()
            return

        # 2) Check whether the Inled repository is reachable over HTTPS
        set_status("warn", "✅ Internet detected — checking the Pulsar repository...")
        repo_reachable = self._inled_reachable()
        self._set_net_spinner(False)

        if repo_reachable:
            set_status("ok", "✅ Internet OK — repository reachable.")
            set_detail(
                "You have an Internet connection and the Pulsar OS repository (apt.inled.es) "
                "is reachable. You can now install the extra packages."
            )
            GLib.idle_add(lambda: self.btn_net_continue.set_sensitive(True))
        else:
            set_status("warn", "⚠️ Internet OK, but the repository seems slow or blocked.")
            set_detail(
                "You appear to be online, but the Pulsar OS repository (apt.inled.es) "
                "could not be reached directly. You can enable Cloudflare WARP or continue anyway."
            )
            GLib.idle_add(lambda: self.btn_enable_warp.set_visible(True))
            GLib.idle_add(lambda: self.btn_net_continue.set_sensitive(True))
            # Keep polling so Continue unlocks if connectivity is restored
            self._poll_until_inled_reachable()

    def _inled_reachable(self):
        """Return True if https://apt.inled.es answers a quick HTTPS request.

        NOTE: we use curl on purpose. Cloudflare's edge blocks urllib/libcurl's
        default user-agent (it returns 403 Forbidden), but a real browser-like
        user-agent succeeds with 200. Using curl with a normal UA makes the
        check accurate: the repo is reachable exactly when curl gets a 2xx/3xx.
        """
        try:
            res = subprocess.run(
                ["curl", "-skI", "--max-time", "8", "-A", "Mozilla/5.0",
                 "-o", "/dev/null", "-w", "%{http_code}", "https://apt.inled.es/"],
                capture_output=True, text=True, timeout=12,
            )
            code = res.stdout.strip()
            # Accept any 2xx or 3xx; reject 4xx/5xx (notably 403 from UA-blocking)
            return code.startswith("2") or code.startswith("3")
        except Exception:
            return False

    def _poll_until_inled_reachable(self):
        """Periodically re-check the repository so the Continue button unlocks on its own."""
        def poll():
            import time
            for _ in range(60):  # poll for up to ~5 minutes
                if self._inled_reachable():
                    GLib.idle_add(self._mark_repository_ok)
                    break
                time.sleep(5)
        threading.Thread(target=poll, daemon=True).start()

    def _mark_repository_ok(self):
        self.net_status_lbl.set_text("✅ Internet OK — repository reachable.")
        self.net_status_lbl.remove_css_class("error")
        self.net_status_lbl.remove_css_class("warn")
        self.net_status_lbl.add_css_class("ok")
        self.net_detail_lbl.set_text("You have an Internet connection and the Pulsar OS repository is reachable.")
        self.btn_open_network.set_visible(False)
        self.btn_enable_warp.set_visible(False)
        self.btn_net_continue.set_sensitive(True)

    def _open_network_settings(self, btn=None):
        self._popen_as_user("gnome-control-center network || nm-connection-editor || nmtui")

    def _enable_warp_vpn(self, btn=None):
        """Enable and activate the bundled Cloudflare WARP VPN (via warp-cli).

        WARP is bundled in the minimal ISO precisely so we can reach the Inled
        repository in regions where Cloudflare (or the repo) is censored.
        Activating it needs root, so we run through pkexec. We pass the
        --accept-tos flag (works fully headless, no TTY/prompt needed) and
        clear any stale registration first, since WARP refuses to re-register
        while an old one is still around.
        """
        def run():
            warp_svc = "systemctl enable --now warp-svc 2>/dev/null; sleep 2; "
            reg_clear = "warp-cli --accept-tos registration delete 2>/dev/null || true; "
            reg_new = "warp-cli --accept-tos registration new 2>/dev/null; "
            connect = "warp-cli --accept-tos connect 2>/dev/null || true"
            cmd = warp_svc + reg_clear + reg_new + connect
            output = ""
            try:
                res = subprocess.run(
                    ["pkexec", "bash", "-c", cmd],
                    timeout=90, capture_output=True, text=True,
                )
                output = (res.stdout + "\n" + res.stderr).strip()
            except Exception as e:
                _safe_console_print(f"WARP enable failed: {e}")
                GLib.idle_add(self._warp_failed, "WARP could not be enabled.")
                return

            if "Error" in output:
                _safe_console_print(f"WARP output had an error:\n{output}")

            # Re-test the repository a few times; WARP needs a moment to connect
            for _ in range(12):
                time.sleep(4)
                if self._inled_reachable():
                    GLib.idle_add(self._warp_success)
                    return
            GLib.idle_add(self._warp_failed)

        GLib.idle_add(lambda: self.btn_enable_warp.set_sensitive(False))
        GLib.idle_add(lambda: self.net_warp_lbl.set_text("Enabling WARP VPN... this takes a few seconds."))
        GLib.idle_add(lambda: self.net_warp_lbl.set_visible(True))
        GLib.idle_add(lambda: self.net_spinner.set_visible(True))
        GLib.idle_add(lambda: self.net_spinner.start())
        threading.Thread(target=run, daemon=True).start()

    def _warp_success(self):
        self.net_spinner.stop()
        self.net_spinner.set_visible(False)
        self.net_warp_lbl.set_text("✅ WARP VPN connected — repository reachable.")
        self.net_warp_lbl.remove_css_class("warn")
        self.net_warp_lbl.add_css_class("ok")
        self.btn_enable_warp.set_sensitive(True)
        self._mark_repository_ok()

    def _warp_failed(self, detail=None):
        self.net_spinner.stop()
        self.net_spinner.set_visible(False)
        self.net_warp_lbl.remove_css_class("ok")
        self.net_warp_lbl.add_css_class("warn")
        msg = "⚠️ Could not connect via WARP. Try again or check your network."
        if detail:
            msg += f"\n{detail}"
        self.net_warp_lbl.set_text(msg)
        self.btn_enable_warp.set_sensitive(True)

    def _on_network_check_back(self):
        if self.selected_action == "packages":
            self.stack.set_visible_child_name("install_packages_select" if getattr(self, 'packages_select_return_screen', '') == 'utilities' else "utilities")
        elif self.selected_action == "drivers":
            self.stack.set_visible_child_name("install_drivers_select" if getattr(self, 'drivers_select_return_screen', '') == 'utilities' else "utilities")
        else:
            self.stack.set_visible_child_name("install_options")

    def _net_continue_clicked(self, btn):
        self.is_offline_install = False
        if self.selected_action == "packages":
            self._start_package_installation()
        elif self.selected_action == "drivers":
            self._start_driver_installation()
        else:
            self._proceed_to_confirm_screen()

    def on_progress_cancel_clicked(self, btn):
        if hasattr(self, '_collapse_timer_id') and self._collapse_timer_id:
            try:
                GLib.source_remove(self._collapse_timer_id)
            except Exception:
                pass
            self._collapse_timer_id = 0
        if hasattr(self, 'hero_revealer') and self.hero_revealer:
            self.hero_revealer.set_reveal_child(True)
        self._stop_feature_carousel()

        if btn.get_label() == "Restart System":
            if "TEST_MODE" in os.environ:
                _safe_console_print("[TEST_MODE] Simulating systemctl reboot...")
                self.close()
            else:
                dlg = Gtk.Window(
                    transient_for=self,
                    modal=True,
                    title="Remove Installation Media",
                    resizable=False,
                )
                dlg.set_default_size(440, -1)
                dlg.add_css_class("modal-white-window")
                box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=12)
                box.add_css_class("apple-box")
                box.set_margin_top(20)
                box.set_margin_bottom(20)
                box.set_margin_start(22)
                box.set_margin_end(22)
                lbl_t = Gtk.Label(label="Please remove the USB installation media", halign=Gtk.Align.START, wrap=True)
                lbl_t.add_css_class("welcome-title")
                lbl_d = Gtk.Label(label="Remove the USB drive from your computer, then press Enter to restart.", halign=Gtk.Align.START, wrap=True)
                lbl_d.add_css_class("welcome-subtitle")
                btn_ok = Gtk.Button(label="Restart Now (Enter)")
                btn_ok.add_css_class("suggested-action")
                btn_ok.set_halign(Gtk.Align.END)

                def _do_reboot(*_):
                    btn_ok.set_sensitive(False)
                    btn_ok.set_label("Restarting...")
                    subprocess.Popen(
                        ["/bin/sh", "-c", "sync && (sudo -n systemctl --no-wall -i -f reboot || sudo -n reboot -f || systemctl --no-wall -i -f reboot || reboot -f)"],
                        start_new_session=True,
                    )

                btn_ok.connect("clicked", _do_reboot)
                key_ctrl = Gtk.EventControllerKey()
                key_ctrl.connect("key-pressed", lambda _c, keyval, _kc, _st: (_do_reboot(), True)[1] if keyval in (Gdk.KEY_Return, Gdk.KEY_KP_Enter) else False)
                dlg.add_controller(key_ctrl)
                box.append(lbl_t)
                box.append(lbl_d)
                box.append(btn_ok)
                dlg.set_child(box)
                dlg.set_default_widget(btn_ok)
                dlg.present()
        else:
            def _async_cancel_cleanup():
                try:
                    subprocess.run(["swapoff", "-a"], capture_output=True)
                    if os.path.ismount("/mnt"):
                        subprocess.run(["fuser", "-k", "-9", "-M", "/mnt"], capture_output=True)
                        subprocess.run(["umount", "-f", "-l", "-R", "/mnt"], capture_output=True)
                    subprocess.run(["cryptsetup", "close", "pulsar_cryptroot"], capture_output=True)
                    subprocess.run(["systemctl", "start", "udisks2.service"], capture_output=True)
                except Exception:
                    pass
            threading.Thread(target=_async_cancel_cleanup, daemon=True).start()
            self.stack.set_visible_child_name("install_disk_select")

    def update_progress(self, fraction, text):
        self.progress_bar.set_fraction(fraction)
        self.progress_label.set_label(text)

    # ──────────────────────────────────────────────────────────────
    # Hardware detection helpers
    # ──────────────────────────────────────────────────────────────

    def _is_apple_hardware(self):
        """True on genuine Apple hardware (MacBook / Mac mini / iMac / Mac Pro).

        On Macs, the open-source `brcmfmac` driver is the one that actually
        works for Broadcom Wi-Fi. Installing the proprietary Broadcom STA
        driver blacklists `brcmfmac` and kills Wi-Fi, so the STA path must be
        skipped there (while it is the fix that enables Wi-Fi on HP laptops).
        """
        try:
            for path in ("/sys/class/dmi/id/sys_vendor", "/sys/class/dmi/id/product_name"):
                with open(path, "r") as f:
                    val = f.read().strip().lower()
                if any(
                    token in val
                    for token in ("apple", "macbook", "macmini", "imac", "mac pro", "macpro")
                ):
                    return True
        except Exception:
            pass
        return False

    def _detect_broadcom(self):
        """Returns True if a Broadcom WiFi/BT chip is detected via lspci/lsusb."""
        # Never auto-enable the Broadcom STA driver on Apple hardware: it
        # blacklists brcmfmac, which is the driver Macs actually need for Wi-Fi.
        if self._is_apple_hardware():
            return False
        try:
            pci = subprocess.check_output(["lspci", "-nn"], text=True, stderr=subprocess.DEVNULL)
            if "Broadcom" in pci and ("Network" in pci or "Wireless" in pci or "BCM" in pci):
                return True
        except Exception:
            pass
        try:
            usb = subprocess.check_output(["lsusb"], text=True, stderr=subprocess.DEVNULL)
            if "Broadcom" in usb or "BCM" in usb:
                return True
        except Exception:
            pass
        return False

    def _is_intel_mac(self):
        """Returns True if the system is an Apple MacBook (or Intel Mac) with an x86 CPU.

        Distinguishes Intel MacBooks from Apple Silicon Macs (M1/M2/M3/M4 which are ARM64/aarch64).
        """
        import platform
        arch = platform.machine().lower()
        if arch not in ("x86_64", "amd64", "i686", "i386"):
            return False
        try:
            for path in (
                "/sys/class/dmi/id/product_name",
                "/sys/class/dmi/id/sys_vendor",
                "/sys/devices/virtual/dmi/id/product_name",
                "/sys/devices/virtual/dmi/id/sys_vendor",
            ):
                if os.path.exists(path):
                    with open(path, "r") as f:
                        val = f.read().strip().lower()
                    if "macbook" in val:
                        return True
        except Exception:
            pass
        return self._is_apple_hardware()

    def _install_intel_mac_drivers(self, log_msg, is_arch):
        """Install drivers and configure subsystems for Apple Intel MacBooks.

        Handles:
          - FaceTime HD camera (PCIe 14e4:1570 / bcwc-pcie or USB iSight)
          - Audio & Microphone array (snd-hda-intel quirks, Cirrus/Realtek, SOF DSP firmware)
          - Bluetooth (Broadcom BCM firmware, bluez, btusb)
          - Wi-Fi (brcmfmac firmware or broadcom-wl STA when required)
          - Keyboard, Trackpad & Sensors (applespi, bcm5974, applesmc, fnmode)
          - Display & Keyboard Backlight (brightnessctl)
          - Fan control (mbpfan if available)
        Works on both Arch Linux (pacman) and Debian (apt).
        """
        try:
            log_msg("🍎 Apple Intel MacBook detected — configuring specialized hardware drivers...")
            GLib.idle_add(self.update_progress, 0.915, "Configuring Intel MacBook drivers...")

            # ── 1. Configure Kernel Modules Autoload ──
            if "TEST_MODE" not in os.environ:
                os.makedirs("/mnt/etc/modules-load.d", exist_ok=True)
                mac_modules = (
                    "# Apple Intel MacBook core hardware modules\n"
                    "# FaceTime HD / iSight Camera\n"
                    "facetimehd\n"
                    "uvcvideo\n"
                    "videobuf2_core\n"
                    "videobuf2_v4l2\n"
                    "videobuf2_dma_sg\n"
                    "# Audio & Microphones\n"
                    "snd-hda-intel\n"
                    "snd-hda-codec-cirrus\n"
                    "snd-hda-codec-realtek\n"
                    "# Bluetooth\n"
                    "btusb\n"
                    "bcm203x\n"
                    "# Keyboard, Trackpad, Ambient Light & Sensors\n"
                    "applesmc\n"
                    "bcm5974\n"
                    "applespi\n"
                    "spi_pxa2xx_platform\n"
                    "intel_lpss_pci\n"
                    "apple-gmux\n"
                )
                try:
                    with open("/mnt/etc/modules-load.d/apple-macbook.conf", "w") as f:
                        f.write(mac_modules)
                    log_msg("Configured kernel modules autoload for Apple hardware.")
                except Exception as mod_err:
                    log_msg(f"Notice: Failed to write apple-macbook.conf modules: {mod_err}")

                # ── 2. Configure Modprobe Quirks ──
                os.makedirs("/mnt/etc/modprobe.d", exist_ok=True)

                # Audio and internal dual-microphone
                audio_conf = (
                    "# Intel MacBook audio & dual-microphone quirks\n"
                    "options snd-hda-intel model=auto\n"
                    "options snd-hda-intel power_save=0\n"
                    "options snd-hda-intel power_save_controller=N\n"
                    "options snd-hda-intel probe_mask=1\n"
                )
                try:
                    with open("/mnt/etc/modprobe.d/50-apple-audio.conf", "w") as f:
                        f.write(audio_conf)
                except Exception as c_err:
                    log_msg(f"Notice: Could not write 50-apple-audio.conf: {c_err}")

                # Camera
                camera_conf = (
                    "# Intel MacBook FaceTime HD camera driver options\n"
                    "options facetimehd\n"
                )
                try:
                    with open("/mnt/etc/modprobe.d/50-apple-camera.conf", "w") as f:
                        f.write(camera_conf)
                except Exception as c_err:
                    log_msg(f"Notice: Could not write 50-apple-camera.conf: {c_err}")

                # Bluetooth
                bt_conf = (
                    "# Intel MacBook Bluetooth stability (disable autosuspend)\n"
                    "options btusb enable_autosuspend=0\n"
                )
                try:
                    with open("/mnt/etc/modprobe.d/50-apple-bluetooth.conf", "w") as f:
                        f.write(bt_conf)
                except Exception as c_err:
                    log_msg(f"Notice: Could not write 50-apple-bluetooth.conf: {c_err}")

                # Keyboard and Trackpad
                input_conf = (
                    "# Apple SPI keyboard & trackpad options\n"
                    "# fnmode=2: F1-F12 act as media/brightness keys by default\n"
                    "# swap_opt_cmd=1: Match native Mac keyboard layout\n"
                    "options hid_apple fnmode=2\n"
                    "options hid_apple swap_opt_cmd=1\n"
                    "options applespi fnmode=2\n"
                )
                try:
                    with open("/mnt/etc/modprobe.d/50-apple-input.conf", "w") as f:
                        f.write(input_conf)
                except Exception as c_err:
                    log_msg(f"Notice: Could not write 50-apple-input.conf: {c_err}")

            # ── 3. Detect PCI hardware ──
            pci_data = ""
            try:
                pci_data = subprocess.check_output(["lspci", "-nn"], text=True, stderr=subprocess.DEVNULL)
            except Exception:
                pass

            if "14e4:1570" in pci_data:
                log_msg("Broadcom 1570 PCIe FaceTime HD camera detected.")

            needs_bcm_sta = any(chip_id in pci_data for chip_id in ("14e4:43a0", "14e4:4331", "14e4:432b", "14e4:4328"))
            if needs_bcm_sta:
                log_msg("Broadcom Wi-Fi chip requires proprietary STA driver (BCM4360/BCM4331).")

            # ── 4. Check Internet Connectivity ──
            has_net = False
            try:
                has_net = (
                    subprocess.run(["ping", "-c", "1", "-W", "3", "1.1.1.1"], capture_output=True).returncode == 0
                    or subprocess.run(["curl", "-s", "-I", "-m", "3", "https://archlinux.org"], capture_output=True).returncode == 0
                )
            except Exception:
                pass

            # ── 5. Install Packages for Arch or Debian ──
            if is_arch:
                if has_net:
                    log_msg("Installing Apple Intel MacBook driver packages via pacman...")
                    arch_pkgs = [
                        # Audio DSP & internal microphones
                        "sof-firmware",
                        "alsa-firmware",
                        "alsa-utils",
                        "alsa-ucm-conf",
                        # Bluetooth & Broadcom firmware
                        "bluez",
                        "bluez-utils",
                        "linux-firmware-broadcom",
                        # Wi-Fi & Linux firmware
                        "linux-firmware",
                        "wireless-regdb",
                        # Camera / Video utilities
                        "v4l-utils",
                        # Screen & Keyboard Backlight
                        "brightnessctl",
                    ]
                    if needs_bcm_sta:
                        arch_pkgs.extend(["broadcom-wl-dkms", "linux-headers", "dkms"])

                    # Batch install core packages
                    res_core = subprocess.run(
                        ["chroot", "/mnt", "pacman", "-S", "--noconfirm", "--needed", "--overwrite", "*"] + arch_pkgs,
                        capture_output=True,
                        text=True,
                    )
                    if res_core.returncode == 0:
                        log_msg("✅ Core MacBook driver packages installed via pacman.")
                    else:
                        log_msg("Notice: Batch pacman driver install had notices. Installing package by package...")
                        for pkg in arch_pkgs:
                            sub_res = subprocess.run(
                                ["chroot", "/mnt", "pacman", "-S", "--noconfirm", "--needed", "--overwrite", "*", pkg],
                                capture_output=True,
                                text=True,
                            )
                            if sub_res.returncode == 0:
                                log_msg(f"  pacman: Installed {pkg}")

                    # Attempt optional/driver packages (facetimehd, mbpfan)
                    for opt_pkg in ["facetimehd-dkms", "facetimehd-firmware", "mbpfan"]:
                        opt_res = subprocess.run(
                            ["chroot", "/mnt", "pacman", "-S", "--noconfirm", "--needed", "--overwrite", "*", opt_pkg],
                            capture_output=True,
                            text=True,
                        )
                        if opt_res.returncode == 0:
                            log_msg(f"  pacman: Installed {opt_pkg}")
                else:
                    log_msg("Notice: Offline install — kernel modules and hardware quirks configured for MacBook.")
            else:
                # Debian
                if has_net:
                    log_msg("Installing Apple Intel MacBook driver packages via apt...")
                    deb_pkgs = [
                        # Audio & Micro DSP
                        "firmware-sof-signed",
                        "alsa-utils",
                        # Bluetooth & Broadcom firmware
                        "bluez",
                        "bluez-firmware",
                        "firmware-brcm80211",
                        "firmware-misc-nonfree",
                        # Linux wireless & firmware
                        "firmware-linux-free",
                        "firmware-linux-nonfree",
                        "wireless-regdb",
                        # Camera / Video utilities
                        "v4l-utils",
                        "isight-firmware-tools",
                        # Screen & Keyboard Backlight
                        "brightnessctl",
                    ]
                    if needs_bcm_sta:
                        deb_pkgs.extend(["broadcom-sta-dkms", "linux-headers-amd64", "dkms"])

                    policy_file = "/mnt/usr/sbin/policy-rc.d"
                    if "TEST_MODE" not in os.environ:
                        try:
                            os.makedirs(os.path.dirname(policy_file), exist_ok=True)
                            with open(policy_file, "w") as f:
                                f.write("#!/bin/sh\nexit 101\n")
                            os.chmod(policy_file, 0o755)
                        except Exception:
                            pass

                    try:
                        sources_file = "/mnt/etc/apt/sources.list"
                        if "TEST_MODE" not in os.environ and os.path.exists(sources_file):
                            try:
                                with open(sources_file, "r") as f:
                                    s_content = f.read()
                                s_mod = False
                                s_lines = []
                                for s_line in s_content.splitlines():
                                    sl = s_line.strip()
                                    if sl and not sl.startswith("#") and "main" in sl:
                                        for comp in ["contrib", "non-free", "non-free-firmware"]:
                                            if comp not in sl:
                                                s_line += f" {comp}"
                                                s_mod = True
                                    s_lines.append(s_line)
                                if s_mod:
                                    with open(sources_file, "w") as f:
                                        f.write("\n".join(s_lines) + "\n")
                            except Exception as deb_src_err:
                                log_msg(f"Notice: Updating sources.list: {deb_src_err}")

                        subprocess.run(["chroot", "/mnt", "apt-get", "update"], capture_output=True)
                        res_deb = subprocess.run(
                            ["chroot", "/mnt", "env", "DEBIAN_FRONTEND=noninteractive", "apt-get", "install", "-y", "--no-install-recommends"] + deb_pkgs,
                            capture_output=True,
                            text=True,
                        )
                        if res_deb.returncode == 0:
                            log_msg("✅ Core MacBook driver packages installed via apt.")
                        else:
                            log_msg("Notice: Batch apt driver install had notices. Installing package by package...")
                            for dpkg in deb_pkgs:
                                sub_res = subprocess.run(
                                    ["chroot", "/mnt", "env", "DEBIAN_FRONTEND=noninteractive", "apt-get", "install", "-y", "--no-install-recommends", dpkg],
                                    capture_output=True,
                                    text=True,
                                )
                                if sub_res.returncode == 0:
                                    log_msg(f"  apt: Installed {dpkg}")

                        # Attempt optional packages (facetimehd, mbpfan)
                        for opt_pkg in ["facetimehd-dkms", "mbpfan"]:
                            opt_res = subprocess.run(
                                ["chroot", "/mnt", "env", "DEBIAN_FRONTEND=noninteractive", "apt-get", "install", "-y", "--no-install-recommends", opt_pkg],
                                capture_output=True,
                                text=True,
                            )
                            if opt_res.returncode == 0:
                                log_msg(f"  apt: Installed {opt_pkg}")
                    finally:
                        if "TEST_MODE" not in os.environ and os.path.exists(policy_file):
                            try:
                                os.remove(policy_file)
                            except Exception:
                                pass
                else:
                    log_msg("Notice: Offline install — kernel modules and hardware quirks configured for MacBook.")

            # ── 6. Enable Target Services ──
            subprocess.run(["chroot", "/mnt", "systemctl", "enable", "bluetooth.service"], capture_output=True)
            subprocess.run(["chroot", "/mnt", "systemctl", "enable", "mbpfan.service"], capture_output=True)

            # ── 7. Initialize Audio & Micro Channels ──
            for alsa_cmd in [
                ["chroot", "/mnt", "amixer", "-c", "0", "sset", "Master", "unmute"],
                ["chroot", "/mnt", "amixer", "-c", "0", "sset", "Master", "100%"],
                ["chroot", "/mnt", "amixer", "-c", "0", "sset", "Capture", "unmute"],
                ["chroot", "/mnt", "amixer", "-c", "0", "sset", "Capture", "100%"],
                ["chroot", "/mnt", "amixer", "-c", "0", "sset", "Internal Mic", "unmute"],
                ["chroot", "/mnt", "amixer", "-c", "0", "sset", "Mic", "unmute"],
                ["chroot", "/mnt", "alsactl", "store"],
            ]:
                try:
                    subprocess.run(alsa_cmd, capture_output=True)
                except Exception:
                    pass

            log_msg("✅ Apple Intel MacBook drivers and hardware configuration completed.")
        except Exception as err:
            _safe_console_print(f"Warning: MacBook driver configuration notice: {err}")
            log_msg(f"Notice: MacBook driver configuration completed with notice: {err}")

    def _start_installation(self):
        if self._is_uefi_grub_incompatible():
            self.stack.set_visible_child_name("install_uefi_incompatible")
            return

        disk_path = self.pending_disk_path
        disk_name = self.pending_disk_name
        
        if self.install_mode == "dualboot" and self.target_partition:
            display_name = f"Pulsar OS (Dual Boot • {self.target_partition})"
            self.progress_subtitle.set_label(f"Installing Pulsar OS alongside other systems on {self.target_partition}.")
        else:
            if hasattr(self, 'selected_disk_card') and self.selected_disk_card:
                name_info = self.selected_disk_card.disk_info.get("name", "")
                size_match = re.search(r"\(([^)]+)\)", name_info)
                if size_match:
                    display_name = f"Pulsar OS ({disk_name} \u2022 {size_match.group(1)})"
                else:
                    display_name = f"Pulsar OS ({disk_name})"
            else:
                display_name = f"Pulsar OS ({disk_name})"
            self.progress_subtitle.set_label("Pulsar OS will be installed on the selected disk.")
            
        self.target_disk_name_lbl.set_label(display_name)
        if hasattr(self, 'hero_revealer') and self.hero_revealer:
            self.hero_revealer.set_reveal_child(True)
        self.progress_label.set_visible(True)
        self.log_panel.set_visible(False)
        self.btn_log.set_tooltip_text("Show Installer Log")
        self.stack.set_visible_child_name("install_progress")
        self._start_feature_carousel()

        # Start 3-second timer to collapse hero header (logo, title, disk info) smoothly
        if hasattr(self, '_collapse_timer_id') and self._collapse_timer_id:
            try:
                GLib.source_remove(self._collapse_timer_id)
            except Exception:
                pass
        self._collapse_timer_id = GLib.timeout_add_seconds(3, self._collapse_hero_header)

        # ── DEMO MODE: never touch the real system ──────────────────────
        if "DEMO_MODE" in os.environ:
            threading.Thread(
                target=self._demo_backend,
                args=(disk_path,),
                daemon=True,
            ).start()
            return

        threading.Thread(
            target=self.installation_backend,
            args=(disk_path,),
            daemon=True
        ).start()

    # ──────────────────────────────────────────────────────────────────
    # DEMO MODE backend — zero side-effects, reads no disks, writes
    # nothing.  Purely cosmetic progress + log output for UI testing.
    # ──────────────────────────────────────────────────────────────────
    def _demo_backend(self, disk_path):
        import datetime
        log_file = "/tmp/pulsaros-install.log"
        with open(log_file, "w") as lf:
            lf.write(f"{datetime.datetime.now()} - DEMO MODE (no real changes)\n")
            lf.write(f"Target disk: {disk_path}\n")
            if self.install_mode == "dualboot":
                lf.write(f"Mode: Dual Boot on {self.target_partition}\n")

        def log_msg(msg):
            ts = datetime.datetime.now().strftime("%H:%M:%S")
            line = f"[{ts}] {msg}"
            with open(log_file, "a") as lf:
                lf.write(line + "\n")
            _safe_console_print(msg)
            GLib.idle_add(self.append_log, line)

        def demo_sleep(secs=0.15):
            time.sleep(secs)

        log_msg("══ DEMO MODE: no real changes will be made ══")
        if self.install_mode == "dualboot_shrink" and getattr(self, "shrink_plan", None):
            sp = self.shrink_plan
            log_msg(f"[DEMO] would shrink {sp['part']} ({sp['fs']}) by {sp['give_b'] // ir.GIB} GB, then create the Pulsar OS partition")
        if os.environ.get("DEMO_FAIL") == "1":
            GLib.idle_add(self.update_progress, 0.20, "[DEMO] Preparing...")
            demo_sleep(0.6)
            log_msg("[DEMO] simulated failure: mkfs.btrfs exited with status 1 (this is a test, nothing was touched)")
            GLib.idle_add(self.on_installation_failed, "Simulated failure (DEMO_FAIL)")
            return
        
        if self.install_mode == "dualboot":
            log_msg(f"Target partition: {self.target_partition} (NOT TOUCHED)")
            log_msg(f"Preserving EFI partition: {self.target_efi_partition}")
            if self.install_encryption:
                GLib.idle_add(self.update_progress, 0.05, f"[DEMO] Splitting {self.target_partition} into dedicated /boot (1024MB ext4) and LUKS2 root...")
                log_msg(f"[DEMO] parted -s {disk_path} unit s mkpart PulsarBoot ext4 ...")
                log_msg(f"[DEMO] parted -s {disk_path} unit s mkpart PulsarOS btrfs ...")
                log_msg("[DEMO] mkfs.ext4 -F -F -L PULSAR_BOOT ...")
                log_msg("[DEMO] cryptsetup luksFormat --type luks2 --pbkdf pbkdf2 ...")
                log_msg("[DEMO] cryptsetup open ... pulsar_cryptroot")
                log_msg("[DEMO] mkfs.btrfs -f -L PULSAR_OS /dev/mapper/pulsar_cryptroot")
            else:
                GLib.idle_add(self.update_progress, 0.05, f"[DEMO] Formatting target partition {self.target_partition} as Btrfs...")
            demo_sleep()
            GLib.idle_add(self.update_progress, 0.15, "[DEMO] Creating Btrfs subvolumes (@ and @home)...")
            log_msg("[DEMO] btrfs subvolume create /mnt/@")
            log_msg("[DEMO] btrfs subvolume create /mnt/@home")
            demo_sleep()
            GLib.idle_add(self.update_progress, 0.18, "[DEMO] Mounting subvolumes and existing EFI...")
            demo_sleep()
        else:
            log_msg(f"Target disk: {disk_path} (NOT TOUCHED)")
            # ── Partitioning (simulated) ──
            GLib.idle_add(self.update_progress, 0.03, "[DEMO] Cleaning disk...")
            log_msg(f"[DEMO] wipefs -a -f {disk_path}")
            demo_sleep()
            GLib.idle_add(self.update_progress, 0.05, "[DEMO] Partitioning (GPT/UEFI)...")
            for part in ["EFI", "PulsarRecovery", "PulsarOS"]:
                log_msg(f"[DEMO] Creating partition: {part}")
                demo_sleep()
            GLib.idle_add(self.update_progress, 0.10, "[DEMO] Formatting partitions...")
            if self.install_encryption:
                for fs in ["mkfs.vfat EFI", "mkfs.ext4 PULSAR_RECOVERY", "cryptsetup luksFormat PulsarOS", "mkfs.btrfs /dev/mapper/pulsar_cryptroot"]:
                    log_msg(f"[DEMO] {fs}")
                    demo_sleep()
            else:
                for fs in ["mkfs.vfat EFI", "mkfs.ext4 PULSAR_RECOVERY", "mkfs.btrfs PULSAR_OS"]:
                    log_msg(f"[DEMO] {fs}")
                    demo_sleep()
            GLib.idle_add(self.update_progress, 0.15, "[DEMO] Creating Btrfs subvolumes...")
            log_msg("[DEMO] btrfs subvolume create /mnt/@")
            log_msg("[DEMO] btrfs subvolume create /mnt/@home")
            demo_sleep()
            GLib.idle_add(self.update_progress, 0.18, "[DEMO] Mounting subvolumes...")
            demo_sleep()

        # ── Fast Sequential File Extraction (Omarchy-style) ──
        GLib.idle_add(self.update_progress, 0.25, "[DEMO] Extracting system files...")
        log_msg("[DEMO] Sequential rootfs extraction -> /mnt (850 MB/s)")
        for pct in range(26, 85, 3):
            speed = f"{750 + pct * 2}MB/s"
            GLib.idle_add(self.update_progress, pct / 100.0, f"[DEMO] Extracting system: {pct}% at {speed}")
            demo_sleep(0.03)

        # ── Hardware Driver Optimization ──
        GLib.idle_add(self.update_progress, 0.88, "[DEMO] Optimizing hardware drivers...")
        log_msg("[DEMO] Detecting hardware configuration for driver optimization...")
        log_msg("[DEMO] Checking GPU, CPU microcode, and Wi-Fi chipsets...")
        demo_sleep(0.15)
        log_msg("[DEMO] Purged unneeded hardware drivers from target disk (0.4s).")
        log_msg("[DEMO] Hardware driver optimization completed successfully.")

        # ── Bootloader (simulated) ──
        GLib.idle_add(self.update_progress, 0.96, "[DEMO] Configuring bootloader (rEFInd / GRUB)...")
        log_msg("[DEMO] Writing /etc/fstab")
        log_msg("[DEMO] Deploying EFI boot files to ESP")
        log_msg("[DEMO] Configuring boot menu entries")
        demo_sleep(0.15)

        GLib.idle_add(self.update_progress, 1.0, "[DEMO] Installation complete — 100% offline & lightning fast!")
        log_msg("══ DEMO MODE: simulation finished, disk untouched ══")
        GLib.idle_add(self.on_installation_completed)

    def on_show_live_log_clicked(self, btn):
        visible = self.log_panel.get_visible()
        self.log_panel.set_visible(not visible)
        self.btn_log.set_tooltip_text("Hide Installer Log" if not visible else "Show Installer Log")
        show_log = not visible
        # Hide everything except progress bar + terminal + bottom controls
        self.image.set_visible(not show_log)
        self.title_label.set_visible(not show_log)
        self.progress_subtitle.set_visible(not show_log)
        self.target_disk_box.set_visible(not show_log)
        self.progress_label.set_visible(not show_log)
        if show_log:
            # Progress bar: thin strip at the top, full width of the card
            self.progress_bar.set_size_request(-1, 4)
            self.progress_bar.set_margin_top(0)
            self.progress_bar.set_margin_bottom(0)
            self.progress_bar.set_hexpand(True)
            # Inner box: fill the card area
            self.progress_box.set_valign(Gtk.Align.FILL)
            self.progress_box.set_halign(Gtk.Align.FILL)
            self.progress_box.set_hexpand(True)
            self.progress_box.set_vexpand(True)
            # Log panel: take all remaining space inside the card
            self.log_panel.set_vexpand(True)
            self.log_panel.set_hexpand(True)
        else:
            # Restore inner progress screen box
            self.progress_box.set_valign(Gtk.Align.CENTER)
            self.progress_box.set_halign(Gtk.Align.CENTER)
            self.progress_box.set_hexpand(False)
            self.progress_box.set_vexpand(False)
            # Restore progress bar
            self.progress_bar.set_size_request(280, -1)
            self.progress_bar.set_margin_top(12)
            self.progress_bar.set_margin_bottom(12)
            self.progress_bar.set_hexpand(False)

    def append_log(self, msg):
        """Write a line to the inline log panel and auto-scroll."""
        if not hasattr(self, 'log_buffer'):
            return
        try:
            iter_end = self.log_buffer.get_end_iter()
            self.log_buffer.insert(iter_end, msg + "\n")
            mark = self.log_buffer.create_mark(None, self.log_buffer.get_end_iter(), False)
            self.log_text_view.scroll_to_mark(mark, 0.0, True, 0.0, 1.0)
        except Exception:
            pass

    def _split_target_partition_for_boot(self, disk_path, target_partition, log_msg):
        """
        In Dual Boot with encryption enabled, split target_partition into:
        1. An unencrypted ext4 partition for /boot (PULSAR_BOOT) so GRUB/rEFInd load
           their boot menu and kernel without prompting for a password, leaving the single
           graphical unlock prompt to Plymouth splash.
        2. The remaining space as the root partition for LUKS2 + Btrfs.
        Returns (boot_part_path, root_part_path). If splitting cannot be safely
        performed BEFORE modifying anything (e.g. partition too small or not found),
        returns (None, target_partition) and the caller keeps the original partition.
        Once the partition table has been modified (parted rm/mkpart), any failure
        raises PartitionSplitFatalError: falling back to the original partition would
        be dangerous because it may no longer exist.
        """
        import re

        if not disk_path:
            try:
                out_pk = subprocess.check_output(["lsblk", "-no", "PKNAME", target_partition], text=True).strip()
                if out_pk:
                    disk_path = f"/dev/{out_pk}"
            except Exception:
                pass

        if not disk_path or not os.path.exists(disk_path):
            log_msg(f"Could not determine parent disk path for {target_partition}")
            return None, target_partition

        m = re.search(r'(\d+)$', target_partition)
        if not m:
            log_msg(f"Could not extract partition number from {target_partition}")
            return None, target_partition
        partn = int(m.group(1))

        # Query partition table info from parted (unit in sectors)
        try:
            out = subprocess.check_output(["parted", "-m", disk_path, "unit", "s", "print"], text=True, stderr=subprocess.DEVNULL)
        except Exception as pe:
            log_msg(f"parted -m failed on {disk_path}: {pe}")
            return None, target_partition

        lines = [line.strip() for line in out.strip().split("\n") if line.strip()]
        sec_size = 512
        pttype = "gpt"
        if len(lines) >= 2:
            disk_fields = lines[1].split(":")
            if len(disk_fields) >= 6:
                try:
                    sec_size = int(disk_fields[3])
                except Exception:
                    sec_size = 512
                pttype = (disk_fields[5] or "gpt").lower()

        target_info = None
        for line in lines[2:]:
            p = line.split(":")
            if p[0] == str(partn) and len(p) >= 4:
                try:
                    start_s = int(p[1].rstrip("s"))
                    end_s = int(p[2].rstrip("s"))
                    size_s = int(p[3].rstrip("s"))
                    target_info = {
                        "start": start_s,
                        "end": end_s,
                        "size_sec": size_s,
                        "size_bytes": size_s * sec_size
                    }
                except Exception:
                    pass
                break

        if not target_info:
            log_msg(f"Could not find partition {partn} in parted output on {disk_path}")
            return None, target_partition

        # Minimum size check: must have at least 8GB (8 * 1024^3 bytes) to split 1GB for /boot
        if target_info["size_bytes"] < 8 * 1024 * 1024 * 1024:
            log_msg(f"Partition {target_partition} size ({target_info['size_bytes'] // (1024*1024)} MB) is under 8GB minimum; skipping boot partition split.")
            return None, target_partition

        start_sec = target_info["start"]
        end_sec = target_info["end"]
        # Determine boot partition size.
        # The unencrypted /boot partition must hold, when there is no dedicated
        # recovery partition (Dual Boot + encryption): the recovery SquashFS
        # (the recovery entry points at PULSAR_BOOT with live-media-path=recovery),
        # kernels + initramfs and GRUB/rEFInd files. Sizing it from fixed tiers
        # while the recovery image grew (~1GB) made the recovery SquashFS copy
        # get silently skipped for space, and the recovery entry then booted the
        # live ISO instead of the installed recovery. Base the size on the
        # REAL squashfs size present in the live medium.
        rec_squash_bytes = 0
        for rec_cand in (
            "/usr/share/pulsaros-recovery/recovery-filesystem.squashfs",
            "/mnt/usr/share/pulsaros-recovery/recovery-filesystem.squashfs",
            "/recovery/filesystem.squashfs",
            "/recovery/live/filesystem.squashfs",
            "/run/live/medium/recovery/filesystem.squashfs",
            "/run/live/medium/recovery/live/filesystem.squashfs",
            "/lib/live/mount/medium/recovery/filesystem.squashfs",
            "/lib/live/mount/medium/recovery/live/filesystem.squashfs",
            "/run/archiso/bootmnt/recovery/filesystem.squashfs",
            "/run/archiso/bootmnt/recovery/live/filesystem.squashfs",
        ):
            try:
                if os.path.isfile(rec_cand) and os.path.getsize(rec_cand) > 50 * 1024 * 1024:
                    rec_squash_bytes = os.path.getsize(rec_cand)
                    break
            except Exception:
                continue

        # If rec_squash_bytes was not found in static paths, default to 1100MB
        if rec_squash_bytes == 0:
            rec_squash_bytes = 1100 * 1024 * 1024

        # The unencrypted /boot partition must hold:
        # - Recovery SquashFS (~1000 MB)
        # - Regular installed kernel + initramfs (~150 MB)
        # - Recovery kernel + initramfs (~75 MB)
        # - Ext4 filesystem journal & metadata overhead (~150 MB)
        # - Headroom for future kernel updates & APT operations (~500 MB)
        needed = rec_squash_bytes + 1536 * 1024 * 1024
        # Size boot to at least 2560MB (2.5GB), up to 4GB, but not more than 1/3 of target partition
        boot_bytes = max(2560 * 1024 * 1024, min(needed, 4 * 1024 * 1024 * 1024, target_info["size_bytes"] // 3))
        log_msg(f"Recovery SquashFS detected ({rec_squash_bytes // (1024*1024)} MB); boot partition sized to {boot_bytes // (1024*1024)} MB")
        boot_sec = boot_bytes // sec_size
        boot_end_sec = start_sec + boot_sec - 1
        root_start_sec = boot_end_sec + 1
        if pttype in ("dos", "msdos") and partn >= 5:
            # Logical (msdos) partitions need an EBR sector before their data
            # start: parted rejects a logical mkpart starting exactly at
            # boot_end_sec + 1 ("closest location we can manage"). Reserve a
            # 1MiB gap (EBR + alignment) for the root logical partition.
            root_start_sec += 2048
            log_msg(f"MSDOS logical partition: reserved 1MiB EBR gap; root starts at sector {root_start_sec}")

        log_msg(f"Splitting partition {partn} on {disk_path} ({pttype}):")
        log_msg(f"  PulsarBoot sectors: {start_sec}..{boot_end_sec} ({boot_bytes // (1024*1024)} MB)")
        log_msg(f"  PulsarOS sectors:   {root_start_sec}..{end_sec} ({(end_sec - root_start_sec + 1) * sec_size // (1024*1024)} MB)")

        # Ensure target partition is not mounted and unmap any leftover cryptroot
        subprocess.run(["umount", "-l", target_partition], capture_output=True)
        subprocess.run(["cryptsetup", "close", "pulsar_cryptroot"], capture_output=True)
        # Signature wipe with retry: a transient node disappearance here must
        # not abort the installation (see wipefs_partition_safe).
        wipefs_partition_safe(target_partition, disk_path, log_msg)

        # ── From this point on the partition table gets modified ──────────────
        # Remove existing partition
        res_rm = subprocess.run(["parted", "-s", disk_path, "rm", str(partn)], capture_output=True, text=True)
        if res_rm.returncode != 0:
            log_msg(f"parted rm {partn} failed: {res_rm.stderr}")
            return None, target_partition

        # Recreate partitions
        if pttype in ("dos", "msdos"):
            part_type = "logical" if partn >= 5 else "primary"
            res_b = subprocess.run(["parted", "-s", "-a", "none", disk_path, "unit", "s", "mkpart", part_type, "ext4", f"{start_sec}s", f"{boot_end_sec}s"], capture_output=True, text=True)
            if res_b.returncode != 0:
                raise PartitionSplitFatalError(
                    f"parted mkpart (boot) failed on {disk_path} after removing partition {partn}: {res_b.stderr}"
                )
            res_r = subprocess.run(["parted", "-s", "-a", "none", disk_path, "unit", "s", "mkpart", part_type, "btrfs", f"{root_start_sec}s", f"{end_sec}s"], capture_output=True, text=True)
            if res_r.returncode != 0:
                raise PartitionSplitFatalError(
                    f"parted mkpart (root) failed on {disk_path} after removing partition {partn}: {res_r.stderr}"
                )
        else:
            # GPT
            res_b = subprocess.run(["parted", "-s", "-a", "none", disk_path, "unit", "s", "mkpart", "PulsarBoot", "ext4", f"{start_sec}s", f"{boot_end_sec}s"], capture_output=True, text=True)
            if res_b.returncode != 0:
                raise PartitionSplitFatalError(
                    f"parted mkpart (boot) failed on {disk_path} after removing partition {partn}: {res_b.stderr}"
                )
            res_r = subprocess.run(["parted", "-s", "-a", "none", disk_path, "unit", "s", "mkpart", "PulsarOS", "btrfs", f"{root_start_sec}s", f"{end_sec}s"], capture_output=True, text=True)
            if res_r.returncode != 0:
                raise PartitionSplitFatalError(
                    f"parted mkpart (root) failed on {disk_path} after removing partition {partn}: {res_r.stderr}"
                )

        subprocess.run(["sync"])
        subprocess.run(["udevadm", "settle"])
        try:
            subprocess.run(["partprobe", disk_path], capture_output=True)
        except Exception:
            try:
                subprocess.run(["blockdev", "--rereadpt", disk_path], capture_output=True)
            except Exception:
                pass
        subprocess.run(["udevadm", "settle"])
        time.sleep(1)

        # Detect new partition numbers by scanning parted -m
        out_after = subprocess.check_output(["parted", "-m", disk_path, "unit", "s", "print"], text=True)
        lines_after = [line.strip() for line in out_after.strip().split("\n") if line.strip()]
        boot_partn = None
        root_partn = None
        for line in lines_after[2:]:
            p = line.split(":")
            if len(p) >= 4 and p[0].isdigit():
                cur_num = int(p[0])
                try:
                    cur_start = int(p[1].rstrip("s"))
                    if abs(cur_start - start_sec) < 4096:
                        boot_partn = cur_num
                    elif abs(cur_start - root_start_sec) < 4096:
                        root_partn = cur_num
                except Exception:
                    pass

        p_sep = "p" if ("nvme" in disk_path or "mmcblk" in disk_path or "loop" in disk_path) else ""
        new_boot_part = f"{disk_path}{p_sep}{boot_partn}" if boot_partn else None
        new_root_part = f"{disk_path}{p_sep}{root_partn}" if root_partn else None

        if not new_boot_part or not new_root_part:
            raise PartitionSplitFatalError(
                f"Could not resolve new partition device nodes after split on {disk_path} "
                f"(boot={boot_partn}, root={root_partn}). The partition table was already modified; "
                "please reboot and retry the installation."
            )

        # Wait for device nodes to appear in /dev. After the rm + mkpart +
        # partprobe sequence the kernel re-registers partitions and the nodes
        # can transiently disappear (udev/devtmpfs race): a plain existence
        # poll was not enough — wipefs failed with ENOENT right after a
        # successful split. If the nodes disappear, force a table re-read and
        # a uevent re-trigger. If they truly never come back this is fatal:
        # the table is already split, so falling back to the original
        # partition would be unsafe.
        if not ensure_device_node(new_boot_part, disk_path, log_msg):
            raise PartitionSplitFatalError(
                f"Boot partition node {new_boot_part} did not appear after split on {disk_path}. "
                "The partition table was already modified; please reboot and retry the installation."
            )
        if not ensure_device_node(new_root_part, disk_path, log_msg):
            raise PartitionSplitFatalError(
                f"Root partition node {new_root_part} did not appear after split on {disk_path}. "
                "The partition table was already modified; please reboot and retry the installation."
            )

        return new_boot_part, new_root_part

    def _prune_unneeded_hardware_drivers(self, chroot_root="/mnt", is_arch=True, log_fn=None):
        """Omarchy-style hardware driver pruning: detects GPU, CPU, and Wi-Fi,
        and cleanly purges unneeded drivers from the target system."""
        def log(msg):
            if log_fn:
                log_fn(msg)
            else:
                _safe_console_print(msg)

        log("Detecting hardware configuration for driver optimization...")

        # 1. Detect PCI devices
        pci_data = ""
        try:
            res = subprocess.run(["lspci"], capture_output=True, text=True, timeout=10)
            if res.returncode == 0:
                pci_data = res.stdout
        except Exception:
            pass

        # Also check /sys/bus/pci/devices for vendor IDs
        pci_vendors = set()
        try:
            for vfile in glob.glob("/sys/bus/pci/devices/*/vendor"):
                try:
                    with open(vfile) as vf:
                        pci_vendors.add(vf.read().strip().lower())
                except Exception:
                    pass
        except Exception:
            pass

        has_nvidia_pci = ("0x10de" in pci_vendors or "10de" in pci_vendors) or ("nvidia" in pci_data.lower())
        has_broadcom_wifi = ("0x14e4" in pci_vendors or "14e4" in pci_vendors) or (
            "broadcom" in pci_data.lower() and any(k in pci_data.lower() for k in ("wireless", "bcm43", "network", "wi-fi", "802.11"))
        )

        # 2. Detect CPU vendor
        cpu_vendor = ""
        try:
            with open("/proc/cpuinfo") as cf:
                for line in cf:
                    if line.startswith("vendor_id"):
                        cpu_vendor = line.split(":", 1)[1].strip()
                        break
        except Exception:
            pass

        # ── Prune GPU drivers ──
        if not has_nvidia_pci:
            log("Hardware: No NVIDIA GPU detected — pruning proprietary NVIDIA driver stack...")
            if is_arch:
                try:
                    subprocess.run(
                        ["chroot", chroot_root, "pacman", "-Rdd", "--noconfirm",
                         "nvidia", "nvidia-utils", "nvidia-settings", "opencl-nvidia",
                         "lib32-nvidia-utils", "nvidia-dkms"],
                        capture_output=True, text=True, timeout=60
                    )
                except Exception as e:
                    log(f"Notice: GPU driver prune (Arch): {e}")
            else:
                try:
                    subprocess.run(
                        ["chroot", chroot_root, "env", "DEBIAN_FRONTEND=noninteractive",
                         "dpkg", "--purge", "--force-all",
                         "nvidia-driver", "nvidia-smi", "libnvidia-encode1", "nvidia-kernel-dkms"],
                        capture_output=True, text=True, timeout=60
                    )
                except Exception as e:
                    log(f"Notice: GPU driver prune (Debian): {e}")
            # Clean obsolete modprobe configs
            for mod_f in glob.glob(f"{chroot_root}/etc/modprobe.d/*nvidia*.conf"):
                try:
                    os.remove(mod_f)
                except Exception:
                    pass
        else:
            log("Hardware: NVIDIA GPU detected — retaining proprietary NVIDIA drivers.")

        # ── Prune CPU microcode ──
        if "AuthenticAMD" in cpu_vendor or "AMD" in cpu_vendor:
            log("Hardware: AMD CPU detected — keeping amd-ucode and pruning intel-ucode...")
            if is_arch:
                try:
                    subprocess.run(["chroot", chroot_root, "pacman", "-Rdd", "--noconfirm", "intel-ucode"], capture_output=True, timeout=30)
                except Exception:
                    pass
            else:
                try:
                    subprocess.run(["chroot", chroot_root, "env", "DEBIAN_FRONTEND=noninteractive", "dpkg", "--purge", "--force-all", "intel-microcode"], capture_output=True, timeout=30)
                except Exception:
                    pass
            for f in glob.glob(f"{chroot_root}/boot/intel-ucode*"):
                try:
                    os.remove(f)
                except Exception:
                    pass
        elif "GenuineIntel" in cpu_vendor or "Intel" in cpu_vendor:
            log("Hardware: Intel CPU detected — keeping intel-ucode and pruning amd-ucode...")
            if is_arch:
                try:
                    subprocess.run(["chroot", chroot_root, "pacman", "-Rdd", "--noconfirm", "amd-ucode"], capture_output=True, timeout=30)
                except Exception:
                    pass
            else:
                try:
                    subprocess.run(["chroot", chroot_root, "env", "DEBIAN_FRONTEND=noninteractive", "dpkg", "--purge", "--force-all", "amd64-microcode"], capture_output=True, timeout=30)
                except Exception:
                    pass
            for f in glob.glob(f"{chroot_root}/boot/amd-ucode*"):
                try:
                    os.remove(f)
                except Exception:
                    pass

        # Clean package manager cache in chroot
        if is_arch:
            try:
                subprocess.run(["chroot", chroot_root, "pacman", "-Scc", "--noconfirm"], capture_output=True, timeout=30)
            except Exception:
                pass
        else:
            try:
                subprocess.run(["chroot", chroot_root, "apt-get", "clean"], capture_output=True, timeout=30)
            except Exception:
                pass

        log("✅ Hardware driver optimization completed successfully.")

    def installation_backend(self, disk_path):
        import datetime
        os.makedirs("/var/log/pulsaros", exist_ok=True)
        try:
            os.chmod("/var/log/pulsaros", 0o755)
        except Exception:
            pass
        log_file = "/var/log/pulsaros/installer.log"
        try:
            with open(log_file, "w") as lf:
                lf.write(f"{datetime.datetime.now()} - Pulsar OS Installation started\n")
                lf.write(f"Target disk: {disk_path}\n")
            try:
                with open("/tmp/pulsaros-install.log", "w") as tf:
                    tf.write(f"{datetime.datetime.now()} - Pulsar OS Installation started\n")
                    tf.write(f"Target disk: {disk_path}\n")
            except Exception:
                pass
            # Stop udisks2 automount daemon during formatting and system replication
            if "TEST_MODE" not in os.environ:
                subprocess.run(["systemctl", "stop", "udisks2.service"], capture_output=True)
                # Hide Pulsar OS partitions from udisks2/gvfs IN THE LIVE SYSTEM too.
                # udisks2 is restarted when the install finishes; without this rule
                # gvfs auto-mounts the freshly installed PULSAR_OS / PULSAR_RECOVERY
                # partitions under /media, and those late mounts are exactly the
                # "failed to unmount disk" errors seen when shutting down the live
                # session after installing.
                try:
                    os.makedirs("/etc/udev/rules.d", exist_ok=True)
                    with open("/etc/udev/rules.d/99-pulsaros-hide-installer-targets.rules", "w") as rf:
                        rf.write(
                            "# Pulsar OS installer: hide install targets from udisks2/gvfs\n"
                            'ENV{ID_FS_LABEL}=="PULSAR_OS", ENV{UDISKS_IGNORE}="1", ENV{UDISKS_AUTO}="0"\n'
                            'ENV{ID_FS_LABEL}=="PULSAR_RECOVERY", ENV{UDISKS_IGNORE}="1", ENV{UDISKS_AUTO}="0"\n'
                            'ENV{ID_FS_LABEL}=="PULSAR_BOOT", ENV{UDISKS_IGNORE}="1", ENV{UDISKS_AUTO}="0"\n'
                        )
                    subprocess.run(["udevadm", "control", "--reload"], capture_output=True)
                except Exception as rule_err:
                    _safe_console_print(f"Notice: could not install live udisks hide rule: {rule_err}")

            def log_msg(msg):
                ts = datetime.datetime.now().strftime("%H:%M:%S")
                line = f"[{ts}] {msg}"
                with open(log_file, "a") as lf:
                    lf.write(line + "\n")
                try:
                    with open("/tmp/pulsaros-install.log", "a") as tf:
                        tf.write(line + "\n")
                except Exception:
                    pass
                _safe_console_print(msg)
                GLib.idle_add(self.append_log, line)

            def exec_cmd(cmd, shell=False, check=True):
                cmd_str = ' '.join(cmd) if isinstance(cmd, list) else cmd
                log_msg(f"Running: {cmd_str}")
                if "TEST_MODE" in os.environ:
                    log_msg(f"[TEST_MODE] Simulating: {cmd_str}")
                    return ""
                res = subprocess.run(cmd, shell=shell, capture_output=True, text=True)
                if res.returncode != 0:
                    err_msg = f"Failed: {cmd_str}\n{res.stderr}"
                    if not check:
                        log_msg(f"WARNING (ignored): {err_msg}")
                        return res.stdout or ""
                    log_msg(f"ERROR: {err_msg}")
                    raise Exception(err_msg)
                if res.stdout:
                    log_msg(f"Output: {res.stdout[:200]}")
                return res.stdout
                
            def cleanup_mounts(is_efi_boot):
                if "TEST_MODE" not in os.environ:
                    # 1. Sync pending data to disk before unmounting or killing processes
                    log_msg("Sincronizando escrituras pendientes a disco (sync)...")
                    subprocess.run(["sync"])
                    if os.path.ismount("/mnt"):
                        try:
                            subprocess.run(["btrfs", "filesystem", "sync", "/mnt"], capture_output=True, timeout=10)
                        except Exception:
                            pass
                    if os.path.ismount("/mnt/boot"):
                        try:
                            subprocess.run(["sync", "-f", "/mnt/boot"], capture_output=True, timeout=5)
                        except Exception:
                            pass

                    # 1b. Terminate lingering daemons (pacman gpg-agent, dirmngr) in target before unmounting (only if /mnt is mounted)
                    if os.path.ismount("/mnt"):
                        try:
                            subprocess.run(["chroot", "/mnt", "gpgconf", "--kill", "all"], capture_output=True, timeout=5)
                        except Exception:
                            pass

                    # 2. Deactivate any active swap
                    subprocess.run(["swapoff", "-a"], capture_output=True)

                    # 3. Gracefully terminate processes holding files open inside /mnt (SIGTERM first, then SIGKILL)
                    # CRITICAL: MUST use -M (ismountpoint) and ONLY run if /mnt is actually mounted!
                    # Running 'fuser -m /mnt' when /mnt is unmounted matches '/', killing all desktop & system processes!
                    if os.path.ismount("/mnt/boot"):
                        try:
                            subprocess.run(["fuser", "-k", "-9", "-M", "/mnt/boot"], capture_output=True)
                        except Exception:
                            pass
                    if os.path.ismount("/mnt"):
                        try:
                            subprocess.run(["fuser", "-k", "-15", "-M", "/mnt"], capture_output=True)
                            time.sleep(0.5)
                        except Exception:
                            pass
                        subprocess.run(["fuser", "-k", "-9", "-M", "/mnt"], capture_output=True)
                        time.sleep(0.3)
                    
                    # 4. Unmount nested virtual filesystems first, then root, in strict reverse order of mounting
                    for mount_path in [
                        "/mnt/etc/resolv.conf",
                        "/mnt/run",
                        "/mnt/sys/firmware/efi/efivars",
                        "/mnt/sys",
                        "/mnt/proc",
                        "/mnt/dev/pts",
                        "/mnt/dev",
                        "/mnt/recovery",
                        "/mnt/boot/efi",
                        "/mnt/boot",
                        "/mnt/home",
                    ]:
                        if os.path.ismount(mount_path) or os.path.exists(mount_path):
                            res = subprocess.run(["umount", mount_path], capture_output=True)
                            if res.returncode != 0:
                                res = subprocess.run(["umount", "-f", mount_path], capture_output=True)
                                if res.returncode != 0:
                                    subprocess.run(["umount", "-l", mount_path], capture_output=True)
                    
                    if is_efi_boot:
                        res = subprocess.run(["umount", "/mnt/boot/efi"], capture_output=True)
                        if res.returncode != 0:
                            res = subprocess.run(["umount", "-f", "/mnt/boot/efi"], capture_output=True)
                            if res.returncode != 0:
                                subprocess.run(["umount", "-l", "/mnt/boot/efi"], capture_output=True)
                    res = subprocess.run(["umount", "/mnt/boot"], capture_output=True)
                    if res.returncode != 0:
                        res = subprocess.run(["umount", "-f", "/mnt/boot"], capture_output=True)
                        if res.returncode != 0:
                            subprocess.run(["umount", "-l", "/mnt/boot"], capture_output=True)
                                
                    res = subprocess.run(["umount", "/mnt"], capture_output=True)
                    if res.returncode != 0:
                        res = subprocess.run(["umount", "-f", "/mnt"], capture_output=True)
                        if res.returncode != 0:
                            subprocess.run(["umount", "-l", "/mnt"], capture_output=True)
                        
                    # 5. Final recursive unmount sweep to ensure absolutely nothing remains bound in the VFS
                    if os.path.ismount("/mnt"):
                        subprocess.run(["umount", "-f", "-l", "-R", "/mnt"], capture_output=True)

                    # 6. Flush filesystem superblocks and settle udev
                    subprocess.run(["sync"])
                    subprocess.run(["udevadm", "settle"], capture_output=True)

                    # 7. Lazy-unmount any gvfs/udisks automounts of the install
                    #    targets or partitions belonging to the target disk
                    try:
                        with open("/proc/mounts", "r") as mf:
                            mounts_to_clean = []
                            for line in mf:
                                parts = line.split()
                                if len(parts) >= 2:
                                    dev_src, mnt_dst = parts[0], parts[1]
                                    if (disk_path and dev_src.startswith(disk_path)) or ("/media/" in mnt_dst and "PULSAR" in mnt_dst) or mnt_dst.startswith("/mnt"):
                                        mounts_to_clean.append(mnt_dst)
                            for mnt_dst in reversed(mounts_to_clean):
                                subprocess.run(["umount", "-l", mnt_dst], capture_output=True)
                    except Exception:
                        pass

                    # 8. Close LUKS encryption container if mapped
                    subprocess.run(["cryptsetup", "close", "pulsar_cryptroot"], capture_output=True)
                    subprocess.run(["sync"])
                    subprocess.run(["udevadm", "settle"], capture_output=True)
                
            is_efi = os.path.exists("/sys/firmware/efi")
            is_arch = detect_target_is_arch()
            esp_root = "/mnt/boot/efi"
            root_part_dev = None
            luks_raw_part = None
            boot_part = None

            def mount_vfs():
                if "TEST_MODE" not in os.environ:
                    for p in ("/mnt/dev", "/mnt/dev/pts", "/mnt/proc", "/mnt/sys", "/mnt/run", "/mnt/etc"):
                        os.makedirs(p, exist_ok=True)
                    if boot_part and not os.path.ismount("/mnt/boot"):
                        try:
                            exec_cmd(["mount", "-t", "ext4", boot_part, "/mnt/boot"])
                        except Exception:
                            pass
                    if not os.path.ismount("/mnt/dev"):
                        exec_cmd(["mount", "--bind", "/dev", "/mnt/dev"])
                    if not os.path.ismount("/mnt/dev/pts"):
                        exec_cmd(["mount", "-t", "devpts", "devpts", "/mnt/dev/pts"])
                    if not os.path.ismount("/mnt/proc"):
                        exec_cmd(["mount", "--bind", "/proc", "/mnt/proc"])
                    if not os.path.ismount("/mnt/sys"):
                        exec_cmd(["mount", "--rbind", "/sys", "/mnt/sys"])
                        exec_cmd(["mount", "--make-rslave", "/mnt/sys"])
                    if os.path.exists("/sys/firmware/efi/efivars") and not os.path.ismount("/mnt/sys/firmware/efi/efivars"):
                        os.makedirs("/mnt/sys/firmware/efi/efivars", exist_ok=True)
                        subprocess.run(["mount", "-t", "efivarfs", "efivarfs", "/mnt/sys/firmware/efi/efivars"], capture_output=True)
                    if not os.path.ismount("/mnt/run"):
                        exec_cmd(["mount", "-t", "tmpfs", "tmpfs", "/mnt/run"])
                    if not os.path.ismount("/mnt/etc/resolv.conf"):
                        exec_cmd(["mount", "--bind", "/etc/resolv.conf", "/mnt/etc/resolv.conf"])
            
            def setup_and_mount_root(raw_part):
                nonlocal root_part_dev, luks_raw_part
                luks_raw_part = raw_part
                # The node of a freshly created/split partition can transiently
                # disappear after partition table churn (udev/devtmpfs race);
                # cryptsetup luksFormat / mkfs.btrfs would then fail with
                # ENOENT. Make sure it exists and is a block device first.
                if raw_part and not raw_part.startswith("/dev/mapper/"):
                    if not ensure_device_node(raw_part, disk_path, log_msg):
                        raise Exception(f"Root partition device node {raw_part} is not available; aborting.")
                if self.install_encryption:
                    GLib.idle_add(self.update_progress, 0.08, f"Setting up LUKS2 encryption on {raw_part}...")
                    log_msg(f"Setting up LUKS2 encryption on {raw_part}...")
                    if "TEST_MODE" in os.environ:
                        log_msg(f"[TEST_MODE] Simulating: cryptsetup luksFormat {raw_part}")
                        log_msg(f"[TEST_MODE] Simulating: cryptsetup open {raw_part} pulsar_cryptroot")
                        root_part_dev = "/dev/mapper/pulsar_cryptroot"
                    else:
                        subprocess.run(["cryptsetup", "close", "pulsar_cryptroot"], capture_output=True)
                        res_fmt = subprocess.run(
                            ["cryptsetup", "luksFormat", "-q", "--type", "luks2", "--pbkdf", "pbkdf2", raw_part, "-"],
                            input=self.encryption_passphrase.encode("utf-8"),
                            capture_output=True
                        )
                        if res_fmt.returncode != 0:
                            raise Exception(f"cryptsetup luksFormat failed on {raw_part}:\n{res_fmt.stderr.decode('utf-8', errors='ignore')}")
                        
                        res_open = subprocess.run(
                            ["cryptsetup", "open", raw_part, "pulsar_cryptroot", "-"],
                            input=self.encryption_passphrase.encode("utf-8"),
                            capture_output=True
                        )
                        if res_open.returncode != 0:
                            raise Exception(f"cryptsetup open failed on {raw_part}:\n{res_open.stderr.decode('utf-8', errors='ignore')}")
                        
                        root_part_dev = "/dev/mapper/pulsar_cryptroot"
                        exec_cmd(["udevadm", "settle"])
                        time.sleep(1)
                else:
                    root_part_dev = raw_part

                GLib.idle_add(self.update_progress, 0.10, f"Formatting {root_part_dev} as Btrfs...")
                # Non-fatal signature wipe (freshly created / already wiped when
                # the dual boot split ran); mkfs.btrfs -f overwrites anyway.
                if not self.install_encryption:
                    wipefs_partition_safe(root_part_dev, disk_path, log_msg)
                exec_cmd(["mkfs.btrfs", "-f", "-L", "PULSAR_OS", root_part_dev])
                exec_cmd(["sync"])
                exec_cmd(["udevadm", "settle"])
                time.sleep(1)

                subprocess.run(["modprobe", "btrfs"], capture_output=True)

                GLib.idle_add(self.update_progress, 0.15, "Creating Btrfs subvolumes (@ and @home)...")
                if "TEST_MODE" not in os.environ:
                    subprocess.run(["umount", "-l", "/mnt"])
                os.makedirs("/mnt", exist_ok=True)
                exec_cmd(["mount", "-t", "btrfs", root_part_dev, "/mnt"])
                exec_cmd(["btrfs", "subvolume", "create", "/mnt/@"])
                exec_cmd(["btrfs", "subvolume", "create", "/mnt/@home"])
                # Live-boot finder link on Btrfs:
                # Debian live-boot mounts Btrfs partitions at /live/findiso (top-level subvolume 5)
                # and scans for /live/filesystem.squashfs.
                try:
                    os.makedirs("/mnt/@/recovery/live", exist_ok=True)
                    os.makedirs("/mnt/@/live", exist_ok=True)
                    if not os.path.lexists("/mnt/live"):
                        os.symlink("@/recovery/live", "/mnt/live")
                except Exception:
                    pass
                exec_cmd(["umount", "/mnt"])

                GLib.idle_add(self.update_progress, 0.18, "Mounting Btrfs subvolumes...")
                exec_cmd(["mount", "-t", "btrfs", "-o", "subvol=@,compress=zstd:1", root_part_dev, "/mnt"])
                exec_cmd(["mount", "--make-rprivate", "/mnt"])
                os.makedirs("/mnt/home", exist_ok=True)
                exec_cmd(["mount", "-t", "btrfs", "-o", "subvol=@home,compress=zstd:1", root_part_dev, "/mnt/home"])

            # Clean up all mounts, swap, and containers on the system and target disk before partitioning
            log_msg(f"Preparing disk {disk_path} and cleaning previous mount states...")
            cleanup_mounts(is_efi)

            if self.install_mode == "dualboot_shrink":
                plan = self.shrink_plan
                GLib.idle_add(self.update_progress, 0.02, f"Making room: shrinking {plan['part']}...")
                if "TEST_MODE" in os.environ:
                    log_msg(f"[TEST_MODE] Simulating shrink of {plan['part']} ({plan['fs']}) by {plan['give_b'] // ir.GIB} GB")
                    raise Exception("TEST_MODE cannot continue a dual-boot shrink without a real disk.")
                free_start, free_end = ir.shrink_partition(disk_path, plan["part"], plan["fs"], plan["give_b"], log_msg)
                self.auto_free_region = (free_start, free_end, free_end - free_start + 1)
                self.install_mode = "dualboot_auto"
                log_msg(f"Room made on {disk_path}: {(free_end - free_start + 1) // ir.GIB} GB free after {plan['part']}")

            if self.install_mode == "dualboot_auto":
                region = getattr(self, "auto_free_region", None) or detect_largest_free_region(disk_path)
                if not region:
                    raise Exception("No sufficient unallocated free space found on disk for Auto Dual Boot.")
                start_b, end_b, _ = region
                # Align start up to 1 MiB boundary and leave 1 MiB tail margin
                align = 1024 * 1024
                aligned_start = ((start_b + align - 1) // align) * align
                aligned_end = (end_b // align) * align - align
                if aligned_end <= aligned_start:
                    raise Exception("Unallocated free space region is too small after alignment.")

                before_parts = {p.get("path") for p in get_system_partitions(disk_path) if p.get("path")}
                efi_part = detect_efi_partition(disk_path)
                if is_efi and not efi_part:
                    efi_end = aligned_start + 512 * align
                    exec_cmd(["parted", "-s", disk_path, "unit", "B", "mkpart", "EFI", "fat32", f"{aligned_start}B", f"{efi_end}B"])
                    exec_cmd(["parted", "-s", disk_path, "set", str(len(before_parts) + 1), "esp", "on"])
                    exec_cmd(["partprobe", disk_path], check=False)
                    exec_cmd(["udevadm", "settle"])
                    after_efi = {p.get("path") for p in get_system_partitions(disk_path) if p.get("path")}
                    new_efi = sorted(after_efi - before_parts)
                    if new_efi:
                        efi_part = new_efi[0]
                        exec_cmd(["mkfs.vfat", "-F32", efi_part])
                        self.target_efi_partition = efi_part
                    before_parts = after_efi
                    aligned_start = efi_end + align

                GLib.idle_add(self.update_progress, 0.04, "Creating Pulsar OS partition in free space...")
                exec_cmd(["parted", "-s", disk_path, "unit", "B", "mkpart", "PulsarOS", "btrfs", f"{aligned_start}B", f"{aligned_end}B"])
                exec_cmd(["partprobe", disk_path], check=False)
                exec_cmd(["udevadm", "settle"])
                after_parts = {p.get("path") for p in get_system_partitions(disk_path) if p.get("path")}
                new_parts = sorted(after_parts - before_parts)
                if not new_parts:
                    raise Exception("Failed to detect newly created PulsarOS partition in free space.")
                self.target_partition = new_parts[0]
                if efi_part and not self.target_efi_partition:
                    self.target_efi_partition = efi_part
                self.install_mode = "dualboot"
                log_msg(f"Auto Dual Boot created partition {self.target_partition} (EFI={self.target_efi_partition})")

            if self.install_mode == "dualboot":
                root_part = self.target_partition
                efi_part = self.target_efi_partition or detect_efi_partition(disk_path)
                recovery_part = None
                try:
                    parts = get_system_partitions(disk_path)
                    for p in parts:
                        if (p.get("label") or "") == "PULSAR_RECOVERY":
                            recovery_part = p.get("path") or f"/dev/{p.get('name')}"
                            break
                except Exception:
                    pass

                if self.install_encryption:
                    # When LUKS encryption is selected in Dual Boot, split self.target_partition into:
                    # 1. Dedicated unencrypted 1024MB ext4 /boot partition (PULSAR_BOOT) so GRUB
                    #    loads its boot menu and kernel without prompting for password, leaving Plymouth as the
                    #    single, graphical unlock interface.
                    # 2. Remainder of self.target_partition for the LUKS2 encrypted Btrfs root.
                    GLib.idle_add(self.update_progress, 0.05, "Configuring partitions for Dual Boot encryption...")
                    log_msg(f"Dual Boot with Encryption: Splitting {self.target_partition} to create dedicated unencrypted /boot partition...")
                    if "TEST_MODE" in os.environ:
                        p_sep = "p" if ("nvme" in disk_path or "mmcblk" in disk_path or "loop" in disk_path) else ""
                        boot_part = f"{disk_path}{p_sep}98"
                        root_part = f"{disk_path}{p_sep}99"
                        self.target_partition = root_part
                        log_msg(f"[TEST_MODE] Simulating split of {self.target_partition} into boot={boot_part} and root={root_part}")
                    else:
                        try:
                            split_boot, split_root = self._split_target_partition_for_boot(disk_path, self.target_partition, log_msg)
                            if split_boot and split_root:
                                boot_part = split_boot
                                root_part = split_root
                                self.target_partition = root_part
                                log_msg(f"Dual Boot partition split successful: boot={boot_part}, root={root_part}")
                            else:
                                log_msg(f"Dual Boot partition split not possible; proceeding with single partition {root_part}")
                        except PartitionSplitFatalError:
                            # The partition table was already modified by the split;
                            # falling back to the original partition is NOT safe.
                            # Abort the installation with a clear message instead.
                            raise
                        except Exception as split_err:
                            log_msg(f"Warning: Failed to split partition for unencrypted /boot: {split_err}. Proceeding with single encrypted partition.")

                if boot_part:
                    wipefs_partition_safe(boot_part, disk_path, log_msg)
                    ensure_device_node(boot_part, disk_path, log_msg)
                    exec_cmd(["mkfs.ext4", "-F", "-F", "-L", "PULSAR_BOOT", boot_part])
                    try:
                        exec_cmd(["tune2fs", "-m", "1", boot_part])
                    except Exception:
                        pass

                wipefs_partition_safe(root_part, disk_path, log_msg)
                setup_and_mount_root(root_part)

                if boot_part:
                    os.makedirs("/mnt/boot", exist_ok=True)
                    exec_cmd(["mount", "-t", "ext4", boot_part, "/mnt/boot"])
                    log_msg(f"Dual Boot: Mounted dedicated unencrypted boot partition {boot_part} at /mnt/boot")

                if is_efi:
                    subprocess.run(["modprobe", "vfat"], capture_output=True)
                if recovery_part:
                    subprocess.run(["modprobe", "ext4"], capture_output=True)

                if is_efi:
                    if not efi_part:
                        efi_part = detect_efi_partition(disk_path) or detect_efi_partition(None)
                    if efi_part:
                        os.makedirs("/mnt/boot/efi", exist_ok=True)
                        exec_cmd(["mount", "-t", "vfat", efi_part, "/mnt/boot/efi"])
                        log_msg(f"Dual Boot: Mounted EFI partition {efi_part} at /mnt/boot/efi")
                    else:
                        log_msg("Warning: No EFI partition could be detected for dual boot!")
                if recovery_part:
                    os.makedirs("/mnt/recovery", exist_ok=True)
                    exec_cmd(["mount", "-t", "ext4", recovery_part, "/mnt/recovery"])
                else:
                    os.makedirs("/mnt/recovery", exist_ok=True)
            elif is_efi:
                GLib.idle_add(self.update_progress, 0.05, "Cleaning and partitioning (GPT for UEFI: EFI, Recovery, Btrfs)...")
                # Dynamically calculate recovery partition size based on target disk capacity.
                # In VMs or smaller disks (< 35GB), an 8GB recovery leaves the root filesystem starved (<1GB).
                # Sizing recovery to 3.5GB (+3584M) on small disks gives the OS 4.5GB more headroom.
                disk_sz_bytes = 0
                try:
                    _sz_str = subprocess.check_output(["lsblk", "-bdno", "SIZE", disk_path], text=True).strip().splitlines()[0]
                    disk_sz_bytes = int(_sz_str)
                except Exception:
                    disk_sz_bytes = 0

                is_small_disk = (disk_sz_bytes > 0 and disk_sz_bytes < 35 * 1024 * 1024 * 1024)
                rec_size_gpt = "+4400M" if is_small_disk else "+8G"
                log_msg(f"Target disk capacity: {disk_sz_bytes / (1024**3):.1f} GB -> Recovery partition size: {rec_size_gpt}")

                exec_cmd(["wipefs", "-a", "-f", disk_path])
                exec_cmd(["sgdisk", "--zap-all", disk_path])
                exec_cmd(["sgdisk", "--clear", disk_path])
                if self.install_encryption:
                    # When LUKS encryption is selected, a dedicated unencrypted 1024MB ext4 /boot
                    # partition is created so GRUB / rEFInd can load kernel & initrd without prompt,
                    # leaving Plymouth splash as the single, graphical unlock interface.
                    exec_cmd(["sgdisk", "--new=1:0:+512M", "--typecode=1:ef00", "--change-name=1:EFI", disk_path])
                    exec_cmd(["sgdisk", "--new=2:0:+1024M", "--typecode=2:8300", "--change-name=2:PulsarBoot", disk_path])
                    exec_cmd(["sgdisk", f"--new=3:0:{rec_size_gpt}", "--typecode=3:8300", "--change-name=3:PulsarRecovery", disk_path])
                    exec_cmd(["sgdisk", "--new=4:0:0", "--typecode=4:8300", "--change-name=4:PulsarOS", disk_path])
                else:
                    exec_cmd(["sgdisk", "--new=1:0:+512M", "--typecode=1:ef00", "--change-name=1:EFI", disk_path])
                    exec_cmd(["sgdisk", f"--new=2:0:{rec_size_gpt}", "--typecode=2:8300", "--change-name=2:PulsarRecovery", disk_path])
                    exec_cmd(["sgdisk", "--new=3:0:0", "--typecode=3:8300", "--change-name=3:PulsarOS", disk_path])
                exec_cmd(["sync"])
                exec_cmd(["udevadm", "settle"])
                try:
                    exec_cmd(["partprobe", disk_path])
                except Exception:
                    try:
                        exec_cmd(["blockdev", "--rereadpt", disk_path])
                    except Exception:
                        pass
                exec_cmd(["udevadm", "settle"])
                time.sleep(1)
                
                is_nvme_like = ("nvme" in disk_path or "mmcblk" in disk_path or "loop" in disk_path)
                p_sep = "p" if is_nvme_like else ""
                if self.install_encryption:
                    efi_part = f"{disk_path}{p_sep}1"
                    boot_part = f"{disk_path}{p_sep}2"
                    recovery_part = f"{disk_path}{p_sep}3"
                    root_part = f"{disk_path}{p_sep}4"
                    wipefs_partition_safe(boot_part, disk_path, log_msg)
                else:
                    efi_part = f"{disk_path}{p_sep}1"
                    recovery_part = f"{disk_path}{p_sep}2"
                    root_part = f"{disk_path}{p_sep}3"
                    
                wipefs_partition_safe(efi_part, disk_path, log_msg)
                wipefs_partition_safe(recovery_part, disk_path, log_msg)
                wipefs_partition_safe(root_part, disk_path, log_msg)
                
                GLib.idle_add(self.update_progress, 0.10, "Formatting partitions (EFI, Recovery, Btrfs)...")
                for fresh_part in (efi_part, boot_part, recovery_part, root_part):
                    if fresh_part and not ensure_device_node(fresh_part, disk_path, log_msg):
                        raise Exception(f"Partition device node {fresh_part} is not available after partitioning; aborting.")
                exec_cmd(["mkfs.vfat", "-F32", "-n", "EFI", efi_part])
                if boot_part:
                    exec_cmd(["mkfs.ext4", "-F", "-F", "-L", "PULSAR_BOOT", boot_part])
                    try:
                        exec_cmd(["tune2fs", "-m", "1", boot_part])
                    except Exception:
                        pass
                exec_cmd(["mkfs.ext4", "-F", "-F", "-L", "PULSAR_RECOVERY", recovery_part])
                
                setup_and_mount_root(root_part)
                
                subprocess.run(["modprobe", "ext4"], capture_output=True)
                subprocess.run(["modprobe", "vfat"], capture_output=True)
                
                if boot_part:
                    subprocess.run(["blockdev", "--setrw", boot_part], capture_output=True)
                    os.makedirs("/mnt/boot", exist_ok=True)
                    exec_cmd(["mount", "-o", "rw", "-t", "ext4", boot_part, "/mnt/boot"])
                    if not os.access("/mnt/boot", os.W_OK):
                        exec_cmd(["mount", "-o", "remount,rw", "/mnt/boot"])

                subprocess.run(["blockdev", "--setrw", efi_part], capture_output=True)
                os.makedirs("/mnt/boot/efi", exist_ok=True)
                exec_cmd(["mount", "-o", "rw", "-t", "vfat", efi_part, "/mnt/boot/efi"])
                subprocess.run(["blockdev", "--setrw", recovery_part], capture_output=True)
                os.makedirs("/mnt/recovery", exist_ok=True)
                exec_cmd(["mount", "-o", "rw", "-t", "ext4", recovery_part, "/mnt/recovery"])
            else:
                GLib.idle_add(self.update_progress, 0.05, "Cleaning and partitioning (MBR for BIOS: Recovery, Btrfs)...")
                # Dynamically calculate recovery partition size based on target disk capacity
                disk_sz_bytes = 0
                try:
                    _sz_str = subprocess.check_output(["lsblk", "-bdno", "SIZE", disk_path], text=True).strip().splitlines()[0]
                    disk_sz_bytes = int(_sz_str)
                except Exception:
                    disk_sz_bytes = 0

                is_small_disk = (disk_sz_bytes > 0 and disk_sz_bytes < 35 * 1024 * 1024 * 1024)
                rec_size_mbr_mb = 4400 if is_small_disk else 8192
                log_msg(f"Target disk capacity (MBR): {disk_sz_bytes / (1024**3):.1f} GB -> Recovery size: {rec_size_mbr_mb} MB")

                exec_cmd(["wipefs", "-a", "-f", disk_path])
                exec_cmd(["dd", "if=/dev/zero", f"of={disk_path}", "bs=512", "count=2048"])
                # Recovery partition sized to hold the regenerated base SquashFS
                # (~3.5-4GB) plus the Debian recovery environment (374MB) and kernel.
                sfdisk_bin = shutil.which("sfdisk")
                if sfdisk_bin:
                    if self.install_encryption:
                        # Dedicated unencrypted /boot partition (1024MB) on MBR partition 1 so GRUB
                        # loads without prompt, leaving the single decryption prompt to Plymouth.
                        sfdisk_script = f"label: dos\nsize=1024M, type=83, bootable\nsize={rec_size_mbr_mb}M, type=83\nsize=+, type=83\n"
                    else:
                        sfdisk_script = f"label: dos\nsize={rec_size_mbr_mb}M, type=83\nsize=+, type=83, bootable\n"
                    if "TEST_MODE" in os.environ:
                        _safe_console_print(f"[TEST_MODE] Simulating sfdisk partitioning script:\n{sfdisk_script}")
                    else:
                        res_sf = subprocess.run([sfdisk_bin, disk_path], input=sfdisk_script, capture_output=True, text=True)
                        if res_sf.returncode != 0:
                            raise Exception(f"Failed to partition disk {disk_path} with sfdisk:\n{res_sf.stderr}")
                    exec_cmd(["sync"])
                    exec_cmd(["udevadm", "settle"])
                    if "TEST_MODE" not in os.environ:
                        subprocess.run([sfdisk_bin, "--activate", disk_path, "1" if self.install_encryption else "2"], capture_output=True)
                else:
                    exec_cmd(["parted", "-s", disk_path, "mklabel", "msdos"])
                    if self.install_encryption:
                        exec_cmd(["parted", "-s", "-a", "optimal", disk_path, "mkpart", "primary", "ext4", "1MiB", "1025MiB"])
                        exec_cmd(["parted", "-s", "-a", "optimal", disk_path, "mkpart", "primary", "ext4", "1025MiB", f"{1025 + rec_size_mbr_mb}MiB"])
                        exec_cmd(["parted", "-s", "-a", "optimal", disk_path, "mkpart", "primary", "btrfs", f"{1025 + rec_size_mbr_mb}MiB", "100%"])
                        exec_cmd(["parted", "-s", disk_path, "set", "1", "boot", "on"])
                    else:
                        exec_cmd(["parted", "-s", "-a", "optimal", disk_path, "mkpart", "primary", "ext4", "1MiB", f"{rec_size_mbr_mb + 1}MiB"])
                        exec_cmd(["parted", "-s", "-a", "optimal", disk_path, "mkpart", "primary", "btrfs", f"{rec_size_mbr_mb + 1}MiB", "100%"])
                        exec_cmd(["parted", "-s", disk_path, "set", "2", "boot", "on"])
                    exec_cmd(["sync"])
                    exec_cmd(["udevadm", "settle"])
                try:
                    exec_cmd(["partprobe", disk_path])
                except Exception:
                    try:
                        exec_cmd(["blockdev", "--rereadpt", disk_path])
                    except Exception:
                        pass
                exec_cmd(["udevadm", "settle"])
                time.sleep(1)
                
                is_nvme_like = ("nvme" in disk_path or "mmcblk" in disk_path or "loop" in disk_path)
                p_sep = "p" if is_nvme_like else ""
                if self.install_encryption:
                    boot_part = f"{disk_path}{p_sep}1"
                    recovery_part = f"{disk_path}{p_sep}2"
                    root_part = f"{disk_path}{p_sep}3"
                    wipefs_partition_safe(boot_part, disk_path, log_msg)
                else:
                    recovery_part = f"{disk_path}{p_sep}1"
                    root_part = f"{disk_path}{p_sep}2"
                    
                wipefs_partition_safe(recovery_part, disk_path, log_msg)
                wipefs_partition_safe(root_part, disk_path, log_msg)
                GLib.idle_add(self.update_progress, 0.10, "Formatting Recovery and Btrfs partitions...")
                for fresh_part in (boot_part, recovery_part, root_part):
                    if fresh_part and not ensure_device_node(fresh_part, disk_path, log_msg):
                        raise Exception(f"Partition device node {fresh_part} is not available after partitioning; aborting.")
                if boot_part:
                    exec_cmd(["mkfs.ext4", "-F", "-F", "-L", "PULSAR_BOOT", boot_part])
                    try:
                        exec_cmd(["tune2fs", "-m", "1", boot_part])
                    except Exception:
                        pass
                exec_cmd(["mkfs.ext4", "-F", "-F", "-L", "PULSAR_RECOVERY", recovery_part])
                
                setup_and_mount_root(root_part)
                
                subprocess.run(["modprobe", "ext4"], capture_output=True)
                if boot_part:
                    os.makedirs("/mnt/boot", exist_ok=True)
                    exec_cmd(["mount", "-t", "ext4", boot_part, "/mnt/boot"])
                os.makedirs("/mnt/recovery", exist_ok=True)
                exec_cmd(["mount", "-t", "ext4", recovery_part, "/mnt/recovery"])
            
            GLib.idle_add(self.update_progress, 0.20, "Preparing system installation...")
            
            if "TEST_MODE" in os.environ:
                for progress_fraction in range(21, 81):
                    if "SIMULATE_INSTALL_ERROR" in os.environ and progress_fraction >= 45:
                        log_msg("ERROR: Simulated disk read/write error at sector 0x4f32a7b8.")
                        log_msg("ERROR: System replication failed: failed to copy /usr/lib/libgtk-4.so.")
                        raise Exception("Simulated disk read/write error: Sector 0x4f32a7b8 is corrupt. System replication failed to copy /usr/lib/libgtk-4.so.")
                    GLib.idle_add(
                        self.update_progress, 
                        progress_fraction / 100.0, 
                        f"Installing system files... ({progress_fraction}%)"
                    )
                    time.sleep(0.08)
            else:
                # ── 1. Omarchy-style Sequential Block-Level Btrfs Stream (zstd -dc | btrfs receive) ──
                btrfs_stream_candidates = [
                    "/run/archiso/bootmnt/images/rootfs.btrfs.zst",
                    "/run/live/medium/images/rootfs.btrfs.zst",
                    "/lib/live/mount/medium/images/rootfs.btrfs.zst",
                    "/images/rootfs.btrfs.zst",
                    "/recovery/images/rootfs.btrfs.zst",
                ]
                found_btrfs_stream = next(
                    (p for p in btrfs_stream_candidates if os.path.isfile(p) and os.path.getsize(p) > 200 * 1024 * 1024),
                    None
                )
                btrfs_bin = shutil.which("btrfs") or "/usr/bin/btrfs"
                zstd_bin = shutil.which("zstd") or "/usr/bin/zstd"

                if found_btrfs_stream and root_part_dev and os.path.isfile(btrfs_bin) and os.path.isfile(zstd_bin):
                    log_msg(f"⚡ Omarchy-style block stream detected: {found_btrfs_stream}")
                    GLib.idle_add(self.update_progress, 0.20, "Streaming system blocks: 0%")

                    # Unmount sub-mounts temporarily so we can receive directly into Btrfs top-level subvolid=5
                    for sub_mp in ("/mnt/boot/efi", "/mnt/boot", "/mnt/recovery", "/mnt/home", "/mnt"):
                        if os.path.ismount(sub_mp):
                            subprocess.run(["umount", sub_mp], capture_output=True)

                    stream_top = "/tmp/btrfs_stream_top"
                    os.makedirs(stream_top, exist_ok=True)
                    if os.path.ismount(stream_top):
                        subprocess.run(["umount", stream_top], capture_output=True)
                    exec_cmd(["mount", "-t", "btrfs", "-o", "subvolid=5,compress=zstd:1", root_part_dev, stream_top])

                    try:
                        # Remove empty placeholder @ subvolume created by setup_and_mount_root
                        for old_sub in (f"{stream_top}/@", f"{stream_top}/@_ro"):
                            if os.path.exists(old_sub):
                                subprocess.run([btrfs_bin, "subvolume", "delete", old_sub], capture_output=True)

                        total_stream_sz = os.path.getsize(found_btrfs_stream)
                        proc_zstd = subprocess.Popen(
                            [zstd_bin, "-dc", "-T0"],
                            stdin=subprocess.PIPE,
                            stdout=subprocess.PIPE,
                            stderr=subprocess.PIPE
                        )
                        proc_recv = subprocess.Popen(
                            [btrfs_bin, "receive", stream_top],
                            stdin=proc_zstd.stdout,
                            stdout=subprocess.DEVNULL,
                            stderr=subprocess.PIPE
                        )
                        proc_zstd.stdout.close()

                        sent_bytes = 0
                        last_pct = -1
                        chunk_sz = 4 * 1024 * 1024
                        with open(found_btrfs_stream, "rb") as sf:
                            while True:
                                buf = sf.read(chunk_sz)
                                if not buf:
                                    break
                                proc_zstd.stdin.write(buf)
                                sent_bytes += len(buf)
                                pct = min(100, int((sent_bytes / total_stream_sz) * 100))
                                if pct != last_pct:
                                    last_pct = pct
                                    frac = 0.20 + (pct / 100.0) * 0.60
                                    GLib.idle_add(self.update_progress, frac, f"Streaming system blocks: {pct}%")

                        proc_zstd.stdin.close()
                        zstd_err = proc_zstd.stderr.read().decode("utf-8", errors="ignore")
                        recv_err = proc_recv.stderr.read().decode("utf-8", errors="ignore")
                        proc_zstd.wait()
                        proc_recv.wait()
                        if proc_zstd.returncode != 0 or proc_recv.returncode != 0:
                            raise Exception(
                                f"Btrfs block stream failed (zstd={proc_zstd.returncode}, receive={proc_recv.returncode}): "
                                f"{zstd_err} {recv_err}"
                            )

                        # Snapshot received read-only @_ro into writable @ subvolume
                        exec_cmd([btrfs_bin, "subvolume", "snapshot", f"{stream_top}/@_ro", f"{stream_top}/@"])
                        exec_cmd([btrfs_bin, "subvolume", "delete", f"{stream_top}/@_ro"])

                        # Move any /home contents (e.g. /home/live for OOTB autologin) from @ into @home
                        if os.path.isdir(f"{stream_top}/@/home") and os.path.isdir(f"{stream_top}/@home"):
                            for home_entry in os.listdir(f"{stream_top}/@/home"):
                                src_h = os.path.join(f"{stream_top}/@/home", home_entry)
                                dst_h = os.path.join(f"{stream_top}/@home", home_entry)
                                if not os.path.exists(dst_h):
                                    shutil.move(src_h, dst_h)
                        # Ensure /home/live is owned by live (1000:1002 or passwd UID/GID) so SDDM autologin succeeds
                        live_home = os.path.join(f"{stream_top}/@home", "live")
                        if os.path.isdir(live_home):
                            subprocess.run(["chown", "-R", "1000:1002", live_home], capture_output=True)
                    finally:
                        if os.path.ismount(stream_top):
                            subprocess.run(["umount", stream_top], capture_output=True)

                    # Remount @, @home, /boot, /boot/efi, and /recovery for post-install configuration
                    exec_cmd(["mount", "-t", "btrfs", "-o", "rw,subvol=@,compress=zstd:1", root_part_dev, "/mnt"])
                    exec_cmd(["mount", "--make-rprivate", "/mnt"])
                    os.makedirs("/mnt/home", exist_ok=True)
                    exec_cmd(["mount", "-t", "btrfs", "-o", "rw,subvol=@home,compress=zstd:1", root_part_dev, "/mnt/home"])
                    if boot_part:
                        # Copy/move /boot contents from the received @ subvolume onto the
                        # dedicated unencrypted PULSAR_BOOT partition before mounting it over /mnt/boot,
                        # otherwise @/boot/vmlinuz-linux is hidden underneath /mnt/boot and mkinitcpio/rEFInd fail.
                        tmp_boot_mp = "/tmp/btrfs_boot_tmp"
                        os.makedirs(tmp_boot_mp, exist_ok=True)
                        if os.path.ismount(tmp_boot_mp):
                            subprocess.run(["umount", tmp_boot_mp], capture_output=True)
                        exec_cmd(["mount", "-o", "rw", "-t", "ext4", boot_part, tmp_boot_mp])
                        try:
                            if os.path.isdir("/mnt/boot"):
                                for b_item in os.listdir("/mnt/boot"):
                                    src_b = os.path.join("/mnt/boot", b_item)
                                    dst_b = os.path.join(tmp_boot_mp, b_item)
                                    if b_item in ("efi", "lost+found"):
                                        continue
                                    if os.path.isdir(src_b) and not os.path.islink(src_b):
                                        shutil.copytree(src_b, dst_b, symlinks=True, dirs_exist_ok=True)
                                        shutil.rmtree(src_b, ignore_errors=True)
                                    else:
                                        shutil.copy2(src_b, dst_b, follow_symlinks=False)
                                        try:
                                            os.unlink(src_b)
                                        except Exception:
                                            pass
                        finally:
                            subprocess.run(["umount", tmp_boot_mp], capture_output=True)
                        os.makedirs("/mnt/boot", exist_ok=True)
                        exec_cmd(["mount", "-o", "rw", "-t", "ext4", boot_part, "/mnt/boot"])
                        subprocess.run(["mount", "-o", "remount,rw", "/mnt/boot"], capture_output=True)
                    if is_efi and efi_part:
                        os.makedirs("/mnt/boot/efi", exist_ok=True)
                        exec_cmd(["mount", "-o", "rw", "-t", "vfat", efi_part, "/mnt/boot/efi"])
                        subprocess.run(["mount", "-o", "remount,rw", "/mnt/boot/efi"], capture_output=True)
                    if recovery_part:
                        os.makedirs("/mnt/recovery", exist_ok=True)
                        exec_cmd(["mount", "-o", "rw", "-t", "ext4", recovery_part, "/mnt/recovery"])
                        subprocess.run(["mount", "-o", "remount,rw", "/mnt/recovery"], capture_output=True)
                    log_msg("✅ Omarchy-style Btrfs block stream installation completed successfully.")
                else:
                    # ── 2. Fallback: Fast multi-threaded installation via unsquashfs ──
                    def _is_valid_desktop_squashfs(cand_path):
                        """Ensure candidate is the real desktop OS and NEVER the minimal recovery environment."""
                        if not cand_path or not os.path.isfile(cand_path):
                            return False
                        try:
                            sz = os.path.getsize(cand_path)
                            if sz < 200 * 1024 * 1024:
                                return False
                            p_low = cand_path.lower()
                            if any(k in p_low for k in [
                                "recovery/filesystem.squashfs",
                                "recovery/live/filesystem.squashfs",
                                "recovery-filesystem.squashfs",
                                "recovery.squashfs",
                                "pulsar_recovery/filesystem.squashfs",
                                "/boot/live/filesystem.squashfs",
                                "/boot/recovery",
                                "/boot/filesystem.squashfs",
                            ]):
                                return False
                            # Inspect the squashfs: confirm it is a full desktop OS (contains gnome-shell)
                            res_rec = subprocess.run(
                                ["unsquashfs", "-l", cand_path, "usr/bin/gnome-shell"],
                                capture_output=True, text=True, timeout=10
                            )
                            if "gnome-shell" in res_rec.stdout:
                                return True
                            # If gnome-shell was not found, reject if it is the minimal openbox recovery environment
                            res_ob = subprocess.run(
                                ["unsquashfs", "-l", cand_path, "etc/xdg/openbox"],
                                capture_output=True, text=True, timeout=10
                            )
                            if "openbox" in res_ob.stdout:
                                return False
                            return True
                        except Exception:
                            return False

                    squash_candidates = [
                        # Arch live ISO paths
                        "/run/archiso/bootmnt/live/x86_64/airootfs.sfs",
                        "/run/archiso/bootmnt/arch/x86_64/airootfs.sfs",
                        # Debian live ISO paths
                        "/run/live/medium/live/filesystem.squashfs",
                        "/lib/live/mount/medium/live/filesystem.squashfs",
                        "/live/filesystem.squashfs",
                        # Generic / fallback paths
                        "/run/archiso/bootmnt/images/pulsaros-base.squashfs",
                        "/run/live/medium/images/pulsaros-base.squashfs",
                        "/images/pulsaros-base.squashfs",
                        "/recovery/images/pulsaros-base.squashfs",
                        "/run/archiso/airootfs",
                    ]
                    found_squash = next((p for p in squash_candidates if _is_valid_desktop_squashfs(p)), None)
                    if not found_squash:
                        for base_dir in ("/run/archiso/bootmnt", "/run/live/medium", "/lib/live/mount/medium", "/media", "/run/media"):
                            if os.path.isdir(base_dir):
                                for root_d, _, files in os.walk(base_dir):
                                    for f in files:
                                        if (f.endswith(".sfs") or f.endswith(".squashfs")) and "recovery" not in f.lower():
                                            full_p = os.path.join(root_d, f)
                                            if _is_valid_desktop_squashfs(full_p):
                                                found_squash = full_p
                                                break
                                    if found_squash:
                                        break
                            if found_squash:
                                break

                    unsquash_bin = shutil.which("unsquashfs") or "/usr/bin/unsquashfs"
                    if found_squash and unsquash_bin and os.path.isfile(unsquash_bin):
                        cpu_threads = str(os.cpu_count() or 4)
                        log_msg(f"⚡ Omarchy-style parallel extraction ({cpu_threads} threads) from {found_squash} to /mnt...")
                        GLib.idle_add(self.update_progress, 0.20, "Extracting system files: 0%")
                        unsquash_cmd = [unsquash_bin, "-f", "-d", "/mnt", "-percentage", "-processors", cpu_threads, found_squash]
                        proc = subprocess.Popen(
                            unsquash_cmd,
                            stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT,
                            text=True,
                            bufsize=1
                        )
                        last_pct = -1
                        for line in proc.stdout:
                            l = line.strip()
                            if l.isdigit():
                                pct = int(l)
                                if pct != last_pct:
                                    last_pct = pct
                                    frac = 0.20 + (pct / 100.0) * 0.60
                                    GLib.idle_add(
                                        self.update_progress,
                                        frac,
                                        f"Extracting system files: {pct}%"
                                    )
                        proc.wait()
                        if proc.returncode != 0:
                            raise Exception(f"Fast system extraction failed (unsquashfs exited with code {proc.returncode})")
                        log_msg("✅ Fast system extraction completed successfully.")
                    else:
                        # Detect if we are running in the recovery environment
                        is_rec_boot = False
                        try:
                            with open("/proc/cmdline", "r") as f_cmd:
                                c = f_cmd.read()
                                if "live-media-path=recovery" in c or "vmlinuz-recovery" in c:
                                    is_rec_boot = True
                        except Exception:
                            pass
                        # Recovery environment runs under Openbox without GNOME Shell installed
                        if not os.path.isfile("/usr/bin/gnome-shell") and os.path.isdir("/etc/xdg/openbox"):
                            is_rec_boot = True

                        if is_rec_boot:
                            raise RuntimeError(
                                "Cannot restore: No valid Pulsar OS desktop base image (pulsaros-base.squashfs or airootfs.sfs) "
                                "was found on your drive.\n\n"
                                "To restore Pulsar OS without losing personal files, please plug in the Pulsar OS installation USB "
                                "or use Internet Recovery."
                            )

                        log_msg("Notice: base squashfs not found directly; falling back to rsync replication...")
                        rsync_cmd = [
                            "rsync", "-aAXxW",
                            "--inplace",
                            "--numeric-ids",
                            "--no-compress",
                            "--info=progress2",
                            "--exclude=/dev/*",
                            "--exclude=/proc/*",
                            "--exclude=/sys/*",
                            "--exclude=/tmp/*",
                            "--exclude=/run/*",
                            "--exclude=/mnt/*",
                            "--exclude=/media/*",
                            "--exclude=/lost+found",
                            "--exclude=/var/tmp/*",
                            "--exclude=/var/log/*",
                            "--exclude=/home/*/.local/share/gvfs-metadata/*",
                            "--exclude=/home/*/.cache/*",
                            "--exclude=/root/.cache/*",
                            "--exclude=/recovery/*",
                            "--exclude=/live/*",
                            "/", "/mnt"
                        ]
                        proc = subprocess.Popen(rsync_cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, bufsize=1)
                        buf = ""
                        last_pct = -1
                        while True:
                            ch = proc.stdout.read(1)
                            if not ch:
                                break
                            if ch in ('\r', '\n'):
                                line = buf.strip()
                                buf = ""
                                m = re.search(r"(\d+)%\s+([\d\.,]+[KMGTkmgt]?[Bb]/s)?", line)
                                if m:
                                    pct = int(m.group(1))
                                    speed = m.group(2) or ""
                                    if pct != last_pct:
                                        last_pct = pct
                                        frac = 0.20 + (pct / 100.0) * 0.60
                                        status_txt = f"Copying files: {pct}%"
                                        if speed:
                                            status_txt += f" ({speed})"
                                        GLib.idle_add(self.update_progress, frac, status_txt)
                            else:
                                buf += ch

                        proc.wait()
                        # Exit code 24 = vanished source files during transfer (normal for running live system)
                        if proc.returncode not in (0, 24):
                            raise Exception(f"System replication failed (code {proc.returncode})")

                # ── Preserve setuid bits on PAM/shadow lockscreen auth helpers ──
                for _helper_path, _mode in (
                    ("/mnt/usr/bin/unix_chkpwd", 0o6755),
                    ("/mnt/sbin/unix_chkpwd", 0o6755),
                    ("/mnt/usr/bin/pamtester", 0o4755),
                ):
                    try:
                        if os.path.isfile(_helper_path) and not os.path.islink(_helper_path):
                            os.chmod(_helper_path, _mode)
                    except Exception as chmod_err:
                        log_msg(f"Notice: could not set mode on {_helper_path}: {chmod_err}")

                # ── Remove live-only systemd state copied by the rsync ──────────
                # The live session masks plymouth-quit(.wait) via
                # pulsaros-live-autologin.service so the splash lasts the whole
                # live boot. Those mask symlinks (-> /dev/null) land in /etc of
                # the target and leave the installed system without any
                # deterministic way to terminate the boot splash. Restore the
                # stock units.
                for _unit in ("plymouth-quit.service", "plymouth-quit-wait.service"):
                    _p = f"/mnt/etc/systemd/system/{_unit}"
                    try:
                        if os.path.islink(_p) and os.readlink(_p) == "/dev/null":
                            os.unlink(_p)
                            log_msg(f"Removed live-only mask for {_unit} in target")
                    except Exception as m_err:
                        log_msg(f"Notice: could not clean mask {_unit}: {m_err}")

                # ── Remove live-only mountpoints copied by the rsync ─────────────
                # The live session carries /lib/live (-> /usr/lib/live on
                # merged-usr systems). The rsync excludes /run/* and /live/* but
                # NOT /lib/*, so the (usually empty) /usr/lib/live dir lands in
                # the target and makes pulsaros-welcome's is_live_system()
                # misdetect the installed system as live, skipping the OOTB flow.
                # Remove the leftovers; complain if they are not empty.
                for _live_dir in ("/mnt/lib/live", "/mnt/usr/lib/live"):
                    try:
                        if os.path.isdir(_live_dir) and not os.listdir(_live_dir):
                            os.rmdir(_live_dir)
                            log_msg(f"Removed live-only empty dir {_live_dir} in target")
                        elif os.path.isdir(_live_dir):
                            log_msg(f"Notice: {_live_dir} not empty in target; left in place")
                    except Exception as l_err:
                        log_msg(f"Notice: could not clean {_live_dir}: {l_err}")

                # ── Persistent journald on the installed system ────────────────
                # If a hibernate resume hangs and the machine has to be hard-reset,
                # the failed boot's journal must survive for diagnosis
                # (journalctl -b -1). Storage=auto persists only when the dir exists.
                try:
                    os.makedirs("/mnt/var/log/journal", exist_ok=True)
                    log_msg("Enabled persistent systemd journal in target (/var/log/journal)")
                except Exception as j_err:
                    log_msg(f"Notice: could not enable persistent journal: {j_err}")

            # ── Post-install: Final Target Metadata Setup (driver pruning moved to OOTB) ──
            if "TEST_MODE" not in os.environ:
                mount_vfs()

                # Ensure biometrics desktop entry is restored if gaze is installed
                if os.path.isfile("/mnt/usr/bin/gaze"):
                    try:
                        bio_desktop = "/mnt/usr/share/applications/pulsaros-biometrics.desktop"
                        with open(bio_desktop, "w") as bf:
                            bf.write("[Desktop Entry]\nName=Fingerprint & Face login\nName[es]=Huella y acceso facial\nComment=Configure facial recognition, fingerprint login, and presence detection\nComment[es]=Configura el reconocimiento facial, lector de huellas y detección de presencia\nExec=pulsaros-biometrics-settings\nIcon=system-users\nTerminal=false\nType=Application\nCategories=GNOME;GTK;Settings;Security;System;\nKeywords=fingerprint;touchid;faceid;face;auth;biometrics;presencia;lock;huella;\nStartupNotify=true\n")
                    except Exception:
                        pass

                # Keep the recovery app installed and visible in the launcher, but not in the dock.
                target_rec_desktop = "/mnt/usr/share/applications/pulsaros-recovery.desktop"
                if os.path.exists(target_rec_desktop):
                    try:
                        with open(target_rec_desktop, "r") as rf:
                            lines = [l for l in rf.read().splitlines() if not l.startswith("NoDisplay=")]
                        with open(target_rec_desktop, "w") as wf:
                            wf.write("\n".join(lines) + "\n")
                    except Exception:
                        pass
                for fav_file in ("/mnt/etc/dconf/db/local.d/00-pulsaros-theme",
                                 "/mnt/usr/share/glib-2.0/schemas/90_pulsaros.gschema.override"):
                    try:
                        if os.path.isfile(fav_file):
                            with open(fav_file, "r") as ff:
                                content = ff.read()
                            content = content.replace("'pulsaros-recovery.desktop', ", "")
                            with open(fav_file, "w") as ff:
                                ff.write(content)
                    except Exception:
                        pass
                try:
                    subprocess.run(["chroot", "/mnt", "dconf", "update"], capture_output=True, timeout=60)
                    subprocess.run(["chroot", "/mnt", "glib-compile-schemas", "/usr/share/glib-2.0/schemas"], capture_output=True, timeout=60)
                except Exception:
                    pass

                # Remove any leftover minimal build marker
                minimal_marker = "/mnt/etc/pulsaros-minimal-build"
                try:
                    if os.path.exists(minimal_marker):
                        os.remove(minimal_marker)
                except Exception:
                    pass

            # Populate Recovery Partition with dedicated recovery image, clean base image, and assistant.
            if recovery_part and os.path.ismount("/mnt/recovery"):
                subprocess.run(["mount", "-o", "remount,rw", "/mnt/recovery"], capture_output=True)
            try:
                os.makedirs("/mnt/recovery/images/x86_64", exist_ok=True)
                os.makedirs("/mnt/recovery/live", exist_ok=True)
                os.makedirs("/mnt/recovery/boot", exist_ok=True)
                os.makedirs("/mnt/recovery/recovery", exist_ok=True)

                # 1. Recovery Boot Environment sources (lightweight Openbox + assistant environment)
                # NOTE: Only true recovery squashfs files are listed here. The full live desktop
                # rootfs (*/medium/live/filesystem.squashfs) MUST NEVER be used as recovery image.
                rec_sources = [
                    "/usr/share/pulsaros-recovery/recovery-filesystem.squashfs",
                    "/mnt/usr/share/pulsaros-recovery/recovery-filesystem.squashfs",
                    "/recovery/filesystem.squashfs",
                    "/recovery/live/filesystem.squashfs",
                    "/run/live/medium/recovery/filesystem.squashfs",
                    "/run/live/medium/recovery/live/filesystem.squashfs",
                    "/lib/live/mount/medium/recovery/filesystem.squashfs",
                    "/lib/live/mount/medium/recovery/live/filesystem.squashfs",
                    "/run/archiso/bootmnt/recovery/filesystem.squashfs",
                    "/run/archiso/bootmnt/recovery/live/filesystem.squashfs",
                ]
                found_rec_squash = next((p for p in rec_sources if os.path.isfile(p) and os.path.getsize(p) > 50 * 1024 * 1024), None)
                if found_rec_squash and "TEST_MODE" not in os.environ:
                    rec_sz = os.path.getsize(found_rec_squash)
                    # If an unencrypted boot partition exists AND there is NO dedicated recovery partition
                    # (e.g. Dual Boot with encryption), deploy the recovery SquashFS directly onto the unencrypted /boot
                    # partition (PULSAR_BOOT). Do NOT duplicate it on the encrypted root filesystem!
                    if not recovery_part and boot_part and os.path.ismount("/mnt/boot"):
                        boot_rec_dst = "/mnt/boot/live/filesystem.squashfs"
                        try:
                            stat_b = os.statvfs("/mnt/boot")
                            avail_b = stat_b.f_bavail * stat_b.f_frsize
                            if avail_b > (rec_sz + 150 * 1024 * 1024):
                                os.makedirs("/mnt/boot/live", exist_ok=True)
                                os.makedirs("/mnt/boot/recovery", exist_ok=True)
                                os.makedirs("/mnt/boot/recovery/live", exist_ok=True)
                                if not os.path.isfile(boot_rec_dst) or os.path.getsize(boot_rec_dst) == 0:
                                    copied_sz = 0
                                    chunk_sz = 8 * 1024 * 1024
                                    GLib.idle_add(self.update_progress, 0.80, "Deploying recovery environment: 0%")
                                    with open(found_rec_squash, "rb") as fsrc, open(boot_rec_dst, "wb") as fdst:
                                        while True:
                                            chunk = fsrc.read(chunk_sz)
                                            if not chunk:
                                                break
                                            fdst.write(chunk)
                                            copied_sz += len(chunk)
                                            pct = int((copied_sz / rec_sz) * 100) if rec_sz > 0 else 100
                                            frac = 0.80 + ((copied_sz / rec_sz) * 0.03 if rec_sz > 0 else 0.03)
                                            GLib.idle_add(self.update_progress, frac, f"Deploying recovery environment: {pct}%")
                                    log_msg(f"Recovery Environment SquashFS deployed to unencrypted /boot ({boot_part}) -> {boot_rec_dst}")
                                for b_alias in ["/mnt/boot/recovery/live/filesystem.squashfs", "/mnt/boot/recovery/filesystem.squashfs", "/mnt/boot/filesystem.squashfs"]:
                                    try:
                                        os.makedirs(os.path.dirname(b_alias), exist_ok=True)
                                        if not os.path.isfile(b_alias):
                                            os.link(boot_rec_dst, b_alias)
                                    except Exception:
                                        pass
                            else:
                                log_msg(
                                    f"ERROR: /boot has only {avail_b / (1024*1024):.1f} MB free but the recovery "
                                    f"SquashFS needs {rec_sz / (1024*1024):.1f} MB + 150 MB headroom; skipping the "
                                    "copy to /boot. The installed Recovery entry will NOT find its image on "
                                    "PULSAR_BOOT (it must then boot from the live medium or fail explicitly)."
                                )
                        except Exception as b_rec_err:
                            log_msg(f"Notice: /boot recovery SquashFS setup: {b_rec_err}")
                    else:
                        # Dedicated recovery partition exists OR single unencrypted root
                        primary_rec_dst = "/mnt/recovery/live/filesystem.squashfs"
                        try:
                            os.makedirs("/mnt/recovery/live", exist_ok=True)
                            if not os.path.isfile(primary_rec_dst) or os.path.getsize(primary_rec_dst) == 0:
                                copied_sz = 0
                                chunk_sz = 8 * 1024 * 1024
                                GLib.idle_add(self.update_progress, 0.80, "Deploying recovery environment: 0%")
                                with open(found_rec_squash, "rb") as fsrc, open(primary_rec_dst, "wb") as fdst:
                                    while True:
                                        chunk = fsrc.read(chunk_sz)
                                        if not chunk:
                                            break
                                        fdst.write(chunk)
                                        copied_sz += len(chunk)
                                        pct = int((copied_sz / rec_sz) * 100) if rec_sz > 0 else 100
                                        frac = 0.80 + ((copied_sz / rec_sz) * 0.03 if rec_sz > 0 else 0.03)
                                        GLib.idle_add(self.update_progress, frac, f"Deploying recovery environment: {pct}%")
                                log_msg(f"Recovery Environment SquashFS deployed from {found_rec_squash} -> {primary_rec_dst}")

                            for alias in ["/mnt/recovery/filesystem.squashfs", "/mnt/recovery/recovery/filesystem.squashfs", "/mnt/live/filesystem.squashfs"]:
                                try:
                                    os.makedirs(os.path.dirname(alias), exist_ok=True)
                                    if not os.path.isfile(alias):
                                        os.link(primary_rec_dst, alias)
                                except Exception:
                                    try:
                                        shutil.copy2(primary_rec_dst, alias)
                                    except Exception:
                                        pass
                        except Exception as rec_p_err:
                            log_msg(f"Notice: recovery partition SquashFS setup: {rec_p_err}")

                    # If /mnt is a Btrfs subvolume (@), ensure top-level subvolume 5 also has finder symlinks for live-boot
                    try:
                        if root_part_dev and not recovery_part:
                            os.makedirs("/tmp/btrfs_top_rec_mount", exist_ok=True)
                            res_m = subprocess.run(["mount", "-t", "btrfs", "-o", "subvolid=5", root_part_dev, "/tmp/btrfs_top_rec_mount"], capture_output=True)
                            if res_m.returncode == 0:
                                os.makedirs("/tmp/btrfs_top_rec_mount/@/recovery/live", exist_ok=True)
                                if not os.path.lexists("/tmp/btrfs_top_rec_mount/live"):
                                    os.symlink("@/recovery/live", "/tmp/btrfs_top_rec_mount/live")
                                if not os.path.lexists("/tmp/btrfs_top_rec_mount/recovery"):
                                    os.symlink("@/recovery", "/tmp/btrfs_top_rec_mount/recovery")
                                subprocess.run(["umount", "/tmp/btrfs_top_rec_mount"], capture_output=True)
                                log_msg("Btrfs top-level subvolume 5 symlinks configured for recovery live-boot.")
                    except Exception as btrfs_top_err:
                        log_msg(f"Notice: Btrfs top-level symlink setup: {btrfs_top_err}")

                # 2. Pulsar OS Full Desktop Image sources (for system restoration / reinstall)
                base_os_sources = [
                    "/run/live/medium/images/pulsaros-base.squashfs",
                    "/run/live/medium/live/filesystem.squashfs",
                    "/lib/live/mount/medium/images/pulsaros-base.squashfs",
                    "/lib/live/mount/medium/live/filesystem.squashfs",
                    "/run/archiso/bootmnt/images/pulsaros-base.squashfs",
                    "/run/archiso/bootmnt/arch/x86_64/airootfs.sfs",
                    "/run/archiso/bootmnt/live/x86_64/airootfs.sfs",
                    "/images/pulsaros-base.squashfs",
                    "/recovery/images/pulsaros-base.squashfs",
                    "/live/filesystem.squashfs",
                ]
                found_base_squash = next((p for p in base_os_sources if os.path.isfile(p) and os.path.getsize(p) > 200 * 1024 * 1024), None)
                if found_base_squash and "TEST_MODE" not in os.environ:
                    total_sz = os.path.getsize(found_base_squash)
                    should_deploy_base = False
                    if recovery_part and os.path.ismount("/mnt/recovery"):
                        # Dedicated recovery partition exists
                        should_deploy_base = True
                    else:
                        # Shared root filesystem: only deploy if ample free disk space exists (4 GB headroom)
                        try:
                            subprocess.run(["sync"])
                            stat_m = os.statvfs("/mnt")
                            avail_m = stat_m.f_bavail * stat_m.f_frsize
                            if avail_m > (total_sz + 4 * 1024 * 1024 * 1024):
                                should_deploy_base = True
                            else:
                                log_msg(f"Notice: Skipping deployment of recovery base image ({total_sz // (1024*1024)}MB) "
                                        f"to root filesystem: requires 4GB free headroom, only {avail_m // (1024*1024)}MB available. "
                                        "Factory reset / restoration will use live installation media.")
                        except Exception as st_err:
                            log_msg(f"Notice: Could not check free space for base image: {st_err}")

                    if should_deploy_base:
                        base_dst = "/mnt/recovery/images/pulsaros-base.squashfs"
                        if not os.path.isfile(base_dst) or os.path.getsize(base_dst) == 0:
                            copied_sz = 0
                            chunk_sz = 8 * 1024 * 1024
                            GLib.idle_add(self.update_progress, 0.83, "Deploying recovery base image: 0%")
                            with open(found_base_squash, "rb") as fsrc, open(base_dst, "wb") as fdst:
                                while True:
                                    chunk = fsrc.read(chunk_sz)
                                    if not chunk:
                                        break
                                    fdst.write(chunk)
                                    copied_sz += len(chunk)
                                    pct = int((copied_sz / total_sz) * 100)
                                    frac = 0.83 + (copied_sz / total_sz) * 0.02
                                    GLib.idle_add(self.update_progress, frac, f"Deploying recovery base image: {pct}%")
                            log_msg(f"Pulsar OS Base Image deployed from {found_base_squash} -> {base_dst}")

                        alias_arch = "/mnt/recovery/images/x86_64/airootfs.sfs"
                        try:
                            if not os.path.isfile(alias_arch):
                                os.link(base_dst, alias_arch)
                        except Exception:
                            try:
                                shutil.copy2(base_dst, alias_arch)
                            except Exception:
                                pass
                else:
                    # Lightweight ISO mode: deploy rootfs.btrfs.zst for fast offline recovery reinstall
                    btrfs_sources = [
                        "/run/live/medium/images/rootfs.btrfs.zst",
                        "/lib/live/mount/medium/images/rootfs.btrfs.zst",
                        "/run/archiso/bootmnt/images/rootfs.btrfs.zst",
                        "/images/rootfs.btrfs.zst",
                        "/recovery/images/rootfs.btrfs.zst",
                    ]
                    found_btrfs = next((p for p in btrfs_sources if os.path.isfile(p) and os.path.getsize(p) > 200 * 1024 * 1024), None)
                    if found_btrfs and "TEST_MODE" not in os.environ:
                        total_sz = os.path.getsize(found_btrfs)
                        should_deploy_btrfs = bool(recovery_part and os.path.ismount("/mnt/recovery"))
                        if not should_deploy_btrfs:
                            try:
                                subprocess.run(["sync"])
                                stat_m = os.statvfs("/mnt")
                                avail_m = stat_m.f_bavail * stat_m.f_frsize
                                should_deploy_btrfs = avail_m > (total_sz + 4 * 1024 * 1024 * 1024)
                            except Exception:
                                should_deploy_btrfs = False
                        if should_deploy_btrfs:
                            os.makedirs("/mnt/recovery/images", exist_ok=True)
                            btrfs_dst = "/mnt/recovery/images/rootfs.btrfs.zst"
                            if not os.path.isfile(btrfs_dst) or os.path.getsize(btrfs_dst) == 0:
                                copied_sz = 0
                                chunk_sz = 8 * 1024 * 1024
                                GLib.idle_add(self.update_progress, 0.83, "Deploying recovery image: 0%")
                                with open(found_btrfs, "rb") as fsrc, open(btrfs_dst, "wb") as fdst:
                                    while True:
                                        chunk = fsrc.read(chunk_sz)
                                        if not chunk:
                                            break
                                        fdst.write(chunk)
                                        copied_sz += len(chunk)
                                        pct = int((copied_sz / total_sz) * 100)
                                        frac = 0.83 + (copied_sz / total_sz) * 0.02
                                        GLib.idle_add(self.update_progress, frac, f"Deploying recovery image: {pct}%")
                                log_msg(f"Pulsar OS Btrfs recovery image deployed from {found_btrfs} -> {btrfs_dst}")
            except Exception as rec_copy_err:
                _safe_console_print(f"Notice: Recovery squashfs setup: {rec_copy_err}")

            GLib.idle_add(self.update_progress, 0.85, "Configuring bootloader (fstab)...")
            def get_partition_uuid(part):
                if "TEST_MODE" in os.environ:
                    return "simulated-uuid-1234-abcd"
                val = exec_cmd(["blkid", "-o", "value", "-s", "UUID", part])
                return val.strip()

            def compute_swap_size_gb():
                """Size the hibernation swapfile to RAM (clamped 2-64 GB) and to
                the free space on the target. A swapfile smaller than RAM makes
                'systemctl hibernate' fail with 'not enough free swap'."""
                if not getattr(self, "install_hibernation", True):
                    return 0
                swap_gb = 8
                try:
                    with open("/proc/meminfo", "r") as mf:
                        for line in mf:
                            if line.startswith("MemTotal:"):
                                total_kb = int(line.split()[1])
                                # Exact RAM rounded up to the nearest whole GB
                                swap_gb = (total_kb + 1048575) // 1048576
                                break
                except Exception:
                    pass
                swap_gb = max(2, min(64, swap_gb))
                try:
                    st = os.statvfs("/mnt")
                    free_gb = (st.f_bavail * st.f_frsize) // (1024 ** 3)
                    # Keep at least 6 GB of headroom on the target filesystem for system operation
                    if free_gb < (swap_gb + 6):
                        swap_gb = max(0, free_gb - 6)
                except Exception:
                    pass
                return swap_gb

            def create_target_swapfile():
                """Create a non-COW /swapfile on the target for hibernation."""
                if not getattr(self, "install_hibernation", True):
                    log_msg("Notice: Hibernation support disabled by user; skipping swapfile.")
                    return
                if os.path.isfile("/mnt/swapfile") and os.path.getsize("/mnt/swapfile") > 0:
                    return
                swap_gb = compute_swap_size_gb()
                if swap_gb < 2:
                    log_msg("Notice: not enough free space for a hibernation swapfile (needs 2GB+).")
                    return
                try:
                    log_msg(f"Creating contiguous non-COW /swapfile ({swap_gb}GB) matching RAM for hibernation support...")
                    created = False
                    for btrfs_cmd in [shutil.which("btrfs"), "/usr/sbin/btrfs", "/sbin/btrfs", "/usr/bin/btrfs", "/bin/btrfs"]:
                        if btrfs_cmd and os.path.isfile(btrfs_cmd):
                            try:
                                res = subprocess.run([btrfs_cmd, "filesystem", "mkswapfile", "--size", f"{swap_gb}g", "/mnt/swapfile"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                                if res.returncode == 0 and os.path.isfile("/mnt/swapfile") and os.path.getsize("/mnt/swapfile") > 0:
                                    created = True
                                    break
                            except Exception:
                                pass
                    if not created or not os.path.isfile("/mnt/swapfile") or os.path.getsize("/mnt/swapfile") == 0:
                        subprocess.run(["truncate", "-s", "0", "/mnt/swapfile"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                        subprocess.run(["chattr", "+C", "/mnt/swapfile"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                        subprocess.run(["dd", "if=/dev/zero", "of=/mnt/swapfile", "bs=1M", "count=" + str(swap_gb * 1024), "status=none"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                        subprocess.run(["chmod", "600", "/mnt/swapfile"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                        subprocess.run(["mkswap", "/mnt/swapfile"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                except Exception as sw_err:
                    log_msg(f"Notice: swapfile creation error: {sw_err}")

            root_uuid = get_partition_uuid(root_part_dev if root_part_dev else root_part)
            luks_uuid = get_partition_uuid(luks_raw_part) if self.install_encryption and luks_raw_part else None
            boot_uuid = get_partition_uuid(boot_part) if boot_part else None
            rec_uuid = get_partition_uuid(recovery_part) if recovery_part else None
            target_swap_gb = compute_swap_size_gb()
            
            if is_efi:
                efi_uuid = get_partition_uuid(efi_part) if efi_part else None
                fstab_lines = [
                    "# /etc/fstab: Pulsar OS Btrfs Configuration",
                    "# <file system>             <mount point>   <type>  <options>                                       <dump>  <pass>",
                    f"UUID={root_uuid}            /               btrfs   subvol=@,compress=zstd:1,space_cache=v2         0       0",
                    f"UUID={root_uuid}            /home           btrfs   subvol=@home,compress=zstd:1,space_cache=v2     0       0",
                ]
                if boot_uuid:
                    fstab_lines.append(f"UUID={boot_uuid}            /boot           ext4    defaults,noatime,nofail,x-systemd.device-timeout=10 0       2")
                if efi_uuid:
                    fstab_lines.append(f"UUID={efi_uuid}             /boot/efi       vfat    defaults,nofail,x-systemd.device-timeout=5,dmask=0077,fmask=0077 0       2")
                # PULSAR_RECOVERY is intentionally NOT mounted at boot to keep the recovery image offline,
                # protected from modifications, and prevent GNOME from monitoring it for low disk space.
                if getattr(self, "install_hibernation", True) and target_swap_gb >= 2:
                    fstab_lines.append("/swapfile                   none            swap    defaults,nofail                                 0       0")
                fstab_content = "\n".join(fstab_lines) + "\n"
                
                if "TEST_MODE" not in os.environ:
                    os.makedirs("/mnt/etc", exist_ok=True)
                    os.makedirs("/mnt/dev", exist_ok=True)
                    os.makedirs("/mnt/proc", exist_ok=True)
                    os.makedirs("/mnt/sys", exist_ok=True)
                    os.makedirs("/mnt/run", exist_ok=True)
                    os.makedirs("/mnt/etc/udev/rules.d", exist_ok=True)
                    with open("/mnt/etc/fstab", "w") as f:
                        f.write(fstab_content)
                    if self.install_encryption and luks_uuid:
                        with open("/mnt/etc/crypttab", "w") as cf:
                            cf.write(f"pulsar_cryptroot UUID={luks_uuid} none luks,discard,initramfs\n")
                        log_msg(f"✅ Configured /etc/crypttab: pulsar_cryptroot UUID={luks_uuid}")
                    with open("/mnt/etc/udev/rules.d/99-pulsaros-hide-recovery.rules", "w") as f:
                        f.write('# Hide PULSAR_RECOVERY and PULSAR_BOOT partitions from file managers and desktop\nENV{ID_FS_LABEL}=="PULSAR_RECOVERY", ENV{UDISKS_IGNORE}="1", ENV{UDISKS_AUTO}="0"\nENV{ID_FS_LABEL}=="PULSAR_BOOT", ENV{UDISKS_IGNORE}="1", ENV{UDISKS_AUTO}="0"\n')
                    try:
                        os.makedirs("/mnt/etc/systemd/system/emergency.service.d", exist_ok=True)
                        with open("/mnt/etc/systemd/system/emergency.service.d/override.conf", "w") as f_em:
                            f_em.write("[Service]\nEnvironment=SYSTEMD_SULOGIN_FORCE=1\n")
                        os.makedirs("/mnt/etc/systemd/system/rescue.service.d", exist_ok=True)
                        with open("/mnt/etc/systemd/system/rescue.service.d/override.conf", "w") as f_res:
                            f_res.write("[Service]\nEnvironment=SYSTEMD_SULOGIN_FORCE=1\n")
                    except Exception:
                        pass
                    
                    # Create non-COW swapfile for hibernation support on Btrfs
                    create_target_swapfile()
            else:
                fstab_lines = [
                    "# /etc/fstab: Pulsar OS Btrfs Configuration (BIOS)",
                    "# <file system>             <mount point>   <type>  <options>                                       <dump>  <pass>",
                    f"UUID={root_uuid}            /               btrfs   subvol=@,compress=zstd:1,space_cache=v2         0       0",
                    f"UUID={root_uuid}            /home           btrfs   subvol=@home,compress=zstd:1,space_cache=v2     0       0",
                ]
                if boot_uuid:
                    fstab_lines.append(f"UUID={boot_uuid}            /boot           ext4    defaults,noatime,nofail,x-systemd.device-timeout=10 0       2")
                # PULSAR_RECOVERY is intentionally NOT mounted at boot to keep the recovery image offline,
                # protected from modifications, and prevent GNOME from monitoring it for low disk space.
                if getattr(self, "install_hibernation", True) and target_swap_gb >= 2:
                    fstab_lines.append("/swapfile                   none            swap    defaults,nofail                                 0       0")
                fstab_content = "\n".join(fstab_lines) + "\n"
                
                if "TEST_MODE" not in os.environ:
                    os.makedirs("/mnt/etc", exist_ok=True)
                    os.makedirs("/mnt/dev", exist_ok=True)
                    os.makedirs("/mnt/proc", exist_ok=True)
                    os.makedirs("/mnt/sys", exist_ok=True)
                    os.makedirs("/mnt/run", exist_ok=True)
                    os.makedirs("/mnt/etc/udev/rules.d", exist_ok=True)
                    with open("/mnt/etc/fstab", "w") as f:
                        f.write(fstab_content)
                    if self.install_encryption and luks_uuid:
                        with open("/mnt/etc/crypttab", "w") as cf:
                            cf.write(f"pulsar_cryptroot UUID={luks_uuid} none luks,discard,initramfs\n")
                        log_msg(f"✅ Configured /etc/crypttab: pulsar_cryptroot UUID={luks_uuid}")
                    with open("/mnt/etc/udev/rules.d/99-pulsaros-hide-recovery.rules", "w") as f:
                        f.write('# Hide PULSAR_RECOVERY and PULSAR_BOOT partitions from file managers and desktop\nENV{ID_FS_LABEL}=="PULSAR_RECOVERY", ENV{UDISKS_IGNORE}="1", ENV{UDISKS_AUTO}="0"\nENV{ID_FS_LABEL}=="PULSAR_BOOT", ENV{UDISKS_IGNORE}="1", ENV{UDISKS_AUTO}="0"\n')

                    create_target_swapfile()
                
            def preserve_live_initramfs_for_recovery():
                """Deploy the live/recovery initramfs to PULSAR_OS (@/boot), ESP, and PULSAR_RECOVERY."""
                if "TEST_MODE" in os.environ:
                    return
                try:
                    candidates = [
                        # Dedicated Debian recovery initrd
                        "/recovery/initramfs-recovery.img",
                        "/usr/share/pulsaros-recovery/initramfs-recovery.img",
                        "/run/archiso/bootmnt/recovery/initramfs-recovery.img",
                        "/run/live/medium/recovery/initramfs-recovery.img",
                        "/mnt/usr/share/pulsaros-recovery/initramfs-recovery.img",
                        "/mnt/recovery/initramfs-recovery.img",
                    ]
                    src = next((p for p in candidates if os.path.isfile(p) and os.path.getsize(p) > 1024), None)
                    if not src:
                        # Search only for dedicated recovery initramfs images
                        for root_dir in ("/run/archiso", "/run/live", "/lib/live", "/mnt"):
                            if os.path.exists(root_dir):
                                for p in glob.glob(f"{root_dir}/**/initramfs-recovery.img", recursive=True) + glob.glob(f"{root_dir}/**/initrd.img-*+deb*", recursive=True):
                                    if os.path.isfile(p) and os.path.getsize(p) > 1024:
                                        candidates.append(p)
                        src = next((p for p in candidates if os.path.isfile(p) and os.path.getsize(p) > 1024), None)

                    if not src:
                        # Fallback to installed system's initramfs
                        for fb_dir in ("/mnt/boot", "/boot"):
                            for p in glob.glob(f"{fb_dir}/initramfs-*.img") + glob.glob(f"{fb_dir}/initrd.img*"):
                                if os.path.isfile(p) and "fallback" not in p and "ucode" not in p and os.path.getsize(p) > 1024:
                                    src = p
                                    break
                            if src:
                                break

                    if not src:
                        log_msg("WARNING: dedicated recovery initramfs not found.")
                    else:
                        # 1. Deploy to PULSAR_BOOT (/mnt/boot/recovery) FIRST if /boot partition exists
                        if boot_part and os.path.ismount("/mnt/boot"):
                            try:
                                os.makedirs("/mnt/boot/recovery", exist_ok=True)
                                shutil.copy2(src, "/mnt/boot/recovery/initramfs-recovery.img")
                                # Nunca dejar initramfs-recovery.img en la raíz de /boot:
                                # 10_linux lo empareja con vmlinuz-recovery y genera una
                                # entrada "normal" (root=UUID=<raíz instalada>) que arranca
                                # el initramfs live SIN el crypttab del sistema instalado,
                                # provocando "ALERT! UUID=... does not exist".
                                log_msg("Recovery initramfs deployed to PULSAR_BOOT (/mnt/boot/recovery/)")
                            except Exception as b_err:
                                log_msg(f"ERROR deploying recovery initramfs to /boot: {b_err}")

                        # 2. Deploy to dedicated recovery partition OR root directory
                        if recovery_part and os.path.ismount("/mnt/recovery"):
                            try:
                                subprocess.run(["mount", "-o", "remount,rw", "/mnt/recovery"], capture_output=True)
                                os.makedirs("/mnt/recovery/boot", exist_ok=True)
                                shutil.copy2(src, "/mnt/recovery/boot/initramfs-recovery.img")
                                shutil.copy2(src, "/mnt/recovery/initramfs-recovery.img")
                                log_msg("Recovery initramfs deployed to dedicated PULSAR_RECOVERY")
                            except Exception as rec_err:
                                log_msg(f"ERROR deploying recovery initramfs to PULSAR_RECOVERY: {rec_err}")
                        elif not boot_part:
                            try:
                                os.makedirs("/mnt/recovery/boot", exist_ok=True)
                                shutil.copy2(src, "/mnt/recovery/boot/initramfs-recovery.img")
                                shutil.copy2(src, "/mnt/recovery/initramfs-recovery.img")
                            except Exception as r_err:
                                log_msg(f"ERROR deploying recovery initramfs to rootfs: {r_err}")

                        # 3. ESP staging
                        if is_efi:
                            esp_root = "/mnt/boot/efi"
                            try:
                                esp_stat = shutil.disk_usage(esp_root)
                                initrd_sz = os.path.getsize(src) if os.path.isfile(src) else 0
                                if esp_stat.free > (initrd_sz + 25 * 1024 * 1024):
                                    os.makedirs(f"{esp_root}/EFI/recovery", exist_ok=True)
                                    shutil.copy2(src, f"{esp_root}/EFI/recovery/initramfs-recovery.img")
                                else:
                                    log_msg(f"Notice: ESP free space ({esp_stat.free // (1024*1024)}MB) insufficient for recovery initramfs staging.")
                            except Exception as esp_i_err:
                                log_msg(f"Notice: ESP recovery initramfs staging skipped: {esp_i_err}")
                        subprocess.run(["sync"])
                        log_msg(f"Recovery initramfs deployment completed from {src}")
                except Exception as p_err:
                    log_msg(f"ERROR preserving live initramfs for recovery: {p_err}")

            def deploy_kernel_to_recovery():
                """Deploy the live/recovery kernel to PULSAR_OS (@/boot), ESP, and PULSAR_RECOVERY."""
                if "TEST_MODE" in os.environ:
                    return
                kernel_cand = [
                    # Dedicated Debian recovery kernel
                    "/recovery/vmlinuz-recovery",
                    "/usr/share/pulsaros-recovery/vmlinuz-recovery",
                    "/run/archiso/bootmnt/recovery/vmlinuz-recovery",
                    "/run/live/medium/recovery/vmlinuz-recovery",
                    "/mnt/usr/share/pulsaros-recovery/vmlinuz-recovery",
                    "/mnt/recovery/vmlinuz-recovery",
                ]
                found_k = next((k for k in kernel_cand if os.path.isfile(k) and not k.endswith(".kver") and os.path.getsize(k) > 1024), None)
                if not found_k:
                    for root_dir in ("/run/archiso", "/run/live", "/lib/live", "/mnt"):
                        if os.path.exists(root_dir):
                            for p in glob.glob(f"{root_dir}/**/vmlinuz-recovery*", recursive=True) + glob.glob(f"{root_dir}/**/vmlinuz-*+deb*", recursive=True):
                                if os.path.isfile(p) and not p.endswith(".kver") and os.path.getsize(p) > 1024:
                                    kernel_cand.append(p)
                            found_k = next((k for k in kernel_cand if os.path.isfile(k) and not k.endswith(".kver") and os.path.getsize(k) > 1024), None)
                try:
                    if not found_k:
                        # Fallback to installed system's kernel
                        for fb_dir in ("/mnt/boot", "/boot"):
                            for p in glob.glob(f"{fb_dir}/vmlinuz-linux") + glob.glob(f"{fb_dir}/vmlinuz-*") + glob.glob(f"{fb_dir}/vmlinuz"):
                                if os.path.isfile(p) and not p.endswith(".kver") and os.path.getsize(p) > 1024:
                                    found_k = p
                                    break
                            if found_k:
                                break

                    if not found_k:
                        log_msg("WARNING: dedicated recovery kernel not found.")
                        return

                    # 1. Deploy to PULSAR_BOOT (/mnt/boot/recovery) FIRST if /boot partition exists
                    if boot_part and os.path.ismount("/mnt/boot"):
                        try:
                            os.makedirs("/mnt/boot/recovery", exist_ok=True)
                            shutil.copy2(found_k, "/mnt/boot/recovery/vmlinuz-recovery")
                            # Nunca dejar vmlinuz-recovery en la raíz de /boot: 10_linux
                            # lo detecta y lo convierte en el kernel por defecto (ordena
                            # "recovery" por delante de "6.x"), arrancando el initramfs
                            # de recovery con el root= del sistema instalado.
                            log_msg("Recovery kernel deployed to PULSAR_BOOT (/mnt/boot/recovery/)")
                        except Exception as b_err:
                            log_msg(f"ERROR deploying recovery kernel to /boot: {b_err}")

                    # 2. Deploy to dedicated recovery partition OR root directory
                    if recovery_part and os.path.ismount("/mnt/recovery"):
                        try:
                            subprocess.run(["mount", "-o", "remount,rw", "/mnt/recovery"], capture_output=True)
                            os.makedirs("/mnt/recovery/boot", exist_ok=True)
                            shutil.copy2(found_k, "/mnt/recovery/boot/vmlinuz-recovery")
                            shutil.copy2(found_k, "/mnt/recovery/vmlinuz-recovery")
                            log_msg("Recovery kernel deployed to dedicated PULSAR_RECOVERY")
                        except Exception as rec_err:
                            log_msg(f"ERROR deploying recovery kernel to PULSAR_RECOVERY: {rec_err}")
                    elif not boot_part:
                        try:
                            os.makedirs("/mnt/recovery/boot", exist_ok=True)
                            shutil.copy2(found_k, "/mnt/recovery/boot/vmlinuz-recovery")
                            shutil.copy2(found_k, "/mnt/recovery/vmlinuz-recovery")
                        except Exception as r_err:
                            log_msg(f"ERROR deploying recovery kernel to rootfs: {r_err}")

                    # 3. ESP staging
                    if is_efi:
                        esp_root = "/mnt/boot/efi"
                        try:
                            esp_stat = shutil.disk_usage(esp_root)
                            k_sz = os.path.getsize(found_k) if os.path.isfile(found_k) else 0
                            if esp_stat.free > (k_sz + 15 * 1024 * 1024):
                                os.makedirs(f"{esp_root}/EFI/recovery", exist_ok=True)
                                shutil.copy2(found_k, f"{esp_root}/EFI/recovery/vmlinuz-recovery.efi")
                                shutil.copy2(found_k, f"{esp_root}/EFI/recovery/vmlinuz-recovery")
                            else:
                                log_msg(f"Notice: ESP free space ({esp_stat.free // (1024*1024)}MB) insufficient for recovery kernel staging.")
                        except Exception as esp_k_err:
                            log_msg(f"Notice: ESP recovery kernel staging skipped: {esp_k_err}")
                    
                    if recovery_part and rec_uuid:
                        rec_media = f"live-media=/dev/disk/by-uuid/{rec_uuid}"
                    elif recovery_part:
                        rec_media = "live-media=/dev/disk/by-label/PULSAR_RECOVERY"
                    elif boot_part and boot_uuid:
                        rec_media = f"live-media=/dev/disk/by-uuid/{boot_uuid}"
                    elif boot_part:
                        rec_media = "live-media=/dev/disk/by-label/PULSAR_BOOT"
                    elif root_uuid:
                        rec_media = f"live-media=/dev/disk/by-uuid/{root_uuid}"
                    else:
                        rec_media = "live-media=/dev/disk/by-label/PULSAR_OS"

                    rec_opts = f"boot=live components locales=en_US.UTF-8 username=live autologin cow_spacesize=4G {rec_media} live-media-path=/recovery module_blacklist=pcspkr i915.modeset=1 amdgpu.modeset=1 amdgpu.dcdebugmask=0x10 radeon.modeset=1 nvme_load=yes fsck.mode=skip quiet splash loglevel=3 noprompt"
                    
                    with open("/mnt/recovery/boot/refind_linux.conf", "w") as f:
                        f.write(f'"Boot Pulsar OS Recovery"  "{rec_opts}"\n')
                        f.write(f'"Boot Recovery (Debug)"     "{rec_opts.replace("quiet splash", "loglevel=7 live-debug")}"\n')

                    if is_efi:
                        esp_root = "/mnt/boot/efi"
                        with open(f"{esp_root}/EFI/recovery/refind_linux.conf", "w") as f:
                            # live-media=any rompe find_livefs (ver Bug #2);
                            # live-boot busca en el volumen indicado o escanea dispositivos.
                            f.write(f'"Boot Pulsar OS Recovery"  "{rec_opts}"\n')

                    subprocess.run(["sync"])
                    log_msg(f"Recovery kernel deployed to PULSAR_OS, PULSAR_RECOVERY, and ESP from {found_k}")
                except Exception as cp_err:
                    log_msg(f"ERROR deploying recovery kernel: {cp_err}")

            def get_target_swap_offset():
                if not os.path.isfile("/mnt/swapfile"):
                    return None
                # Check btrfs on host
                for b_bin in [shutil.which("btrfs"), "/usr/sbin/btrfs", "/sbin/btrfs", "/usr/bin/btrfs", "/bin/btrfs"]:
                    if b_bin and os.path.isfile(b_bin):
                        try:
                            out = subprocess.check_output(
                                [b_bin, "inspect-internal", "map-swapfile", "-r", "/mnt/swapfile"],
                                stderr=subprocess.DEVNULL, universal_newlines=True
                            ).strip()
                            for line in reversed(out.splitlines()):
                                line = line.strip()
                                if line.isdigit():
                                    return line
                        except Exception:
                            pass
                # Check filefrag on host
                for f_bin in [shutil.which("filefrag"), "/usr/sbin/filefrag", "/sbin/filefrag", "/usr/bin/filefrag", "/bin/filefrag"]:
                    if f_bin and os.path.isfile(f_bin):
                        try:
                            out = subprocess.check_output(
                                [f_bin, "-v", "/mnt/swapfile"],
                                stderr=subprocess.DEVNULL, universal_newlines=True
                            )
                            for line in out.splitlines():
                                m = re.search(r'^\s*0:\s+[\d\.]+\s+(\d+)', line)
                                if m:
                                    return m.group(1)
                                line = line.strip()
                                if line.startswith("0:"):
                                    parts = line.split()
                                    if len(parts) >= 4:
                                        raw_offset = parts[3].replace("..", "").strip()
                                        if raw_offset.isdigit():
                                            return raw_offset
                        except Exception:
                            pass
                # Check inside chroot
                try:
                    out = subprocess.check_output(
                        ["chroot", "/mnt", "btrfs", "inspect-internal", "map-swapfile", "-r", "/swapfile"],
                        stderr=subprocess.DEVNULL, universal_newlines=True
                    ).strip()
                    for line in reversed(out.splitlines()):
                        line = line.strip()
                        if line.isdigit():
                            return line
                except Exception:
                    pass
                try:
                    out = subprocess.check_output(
                        ["chroot", "/mnt", "filefrag", "-v", "/swapfile"],
                        stderr=subprocess.DEVNULL, universal_newlines=True
                    )
                    for line in out.splitlines():
                        m = re.search(r'^\s*0:\s+[\d\.]+\s+(\d+)', line)
                        if m:
                            return m.group(1)
                        line = line.strip()
                        if line.startswith("0:"):
                            parts = line.split()
                            if len(parts) >= 4:
                                raw_offset = parts[3].replace("..", "").strip()
                                if raw_offset.isdigit():
                                    return raw_offset
                except Exception:
                    pass
                return None

            def configure_refind_menus():
                """Write the deterministic multi-boot menu to EVERY rEFInd
                configuration location (NVRAM path and fallback)."""
                if "TEST_MODE" in os.environ or not is_efi:
                    return
                MENU_BEGIN = "# PULSAR-MENU-BEGIN"
                MENU_END = "# PULSAR-MENU-END"

                kernel_cands = sorted(glob.glob("/mnt/boot/vmlinuz-*") + glob.glob("/mnt/boot/vmlinuz"))
                installed_k_file = next(
                    (
                        k for k in kernel_cands
                        if os.path.isfile(k) and not k.endswith(".kver") and "recovery" not in os.path.basename(k)
                    ),
                    None
                )
                k_name = os.path.basename(installed_k_file) if installed_k_file else ("vmlinuz-linux" if is_arch else "vmlinuz")

                initrd_cands = sorted(glob.glob("/mnt/boot/initramfs-*.img") + glob.glob("/mnt/boot/initrd.img*") + glob.glob("/mnt/boot/initrd*"))
                installed_initrd_file = next(
                    (
                        i for i in initrd_cands
                        if os.path.isfile(i) and "fallback" not in i and "ucode" not in i and "recovery" not in os.path.basename(i) and not i.endswith(".kver")
                    ),
                    None
                )
                initrd_name = os.path.basename(installed_initrd_file) if installed_initrd_file else ("initramfs-linux.img" if is_arch else "initrd.img")

                # In Arch Linux mkinitcpio 38+, the 'microcode' hook bundles AMD & Intel
                # early microcode directly into initramfs-linux.img. Adding separate
                # initrd lines in rEFInd confuses the bootloader (rEFInd only supports
                # a single initrd line per stanza).
                if is_arch:
                    ucode_lines = ""
                else:
                    ucode_lines = "".join(
                        f"    initrd /@/boot/{uc}\n"
                        for uc in ("amd-ucode.img", "intel-ucode.img")
                        if os.path.exists(f"/mnt/boot/{uc}")
                    )

                if recovery_part and rec_uuid:
                    rec_media_opt = f"live-media=/dev/disk/by-uuid/{rec_uuid}"
                elif recovery_part:
                    rec_media_opt = "live-media=/dev/disk/by-label/PULSAR_RECOVERY"
                elif boot_part and boot_uuid:
                    rec_media_opt = f"live-media=/dev/disk/by-uuid/{boot_uuid}"
                elif boot_part:
                    rec_media_opt = "live-media=/dev/disk/by-label/PULSAR_BOOT"
                elif root_uuid:
                    rec_media_opt = f"live-media=/dev/disk/by-uuid/{root_uuid}"
                else:
                    rec_media_opt = "live-media=/dev/disk/by-label/PULSAR_OS"

                rec_active_opts = (
                    f"boot=live components locales=en_US.UTF-8 username=live autologin cow_spacesize=4G "
                    f"{rec_media_opt} live-media-path=/recovery module_blacklist=pcspkr i915.modeset=1 amdgpu.modeset=1 amdgpu.dcdebugmask=0x10 radeon.modeset=1 nvme_load=yes fsck.mode=skip quiet splash loglevel=3 noprompt"
                )
                rec_net_opts = "boot=live components locales=en_US.UTF-8 username=live autologin cow_spacesize=4G internet_recovery=1 quiet splash"

                refind_dirs = [
                    f"{esp_root}/EFI/refind",
                    f"{esp_root}/EFI/BOOT",
                    f"{esp_root}/EFI/debian",
                    f"{esp_root}/EFI/PulsarOS",
                ]

                for rd in refind_dirs:
                    os.makedirs(rd, exist_ok=True)
                    conf_path = f"{rd}/refind.conf"
                    try:
                        icon_prefix = rd.replace(esp_root, "")
                        icon_os = f"{icon_prefix}/themes/rEFInd-Regular-Dark/icons/os_pulsaros_normal.png"
                        icon_rec = f"{icon_prefix}/themes/rEFInd-Regular-Dark/icons/os_recovery.png"

                        # Check for existing resume parameters (hibernation to disk)
                        resume_opts = ""
                        target_offset = get_target_swap_offset()
                        if target_offset and root_uuid:
                            resume_opts = f" resume=UUID={root_uuid} resume_offset={target_offset} zswap.enabled=0"

                        if not resume_opts and os.path.isfile("/mnt/boot/refind_linux.conf"):
                            try:
                                with open("/mnt/boot/refind_linux.conf", "r") as rf:
                                    r_content = rf.read()
                                    m = re.search(r"(resume=UUID=[^\s\"]+\s+resume_offset=\d+(\s+zswap\.enabled=0)?)", r_content)
                                    if m:
                                        resume_opts = " " + m.group(1)
                            except Exception:
                                pass
                        if not resume_opts and os.path.isfile("/mnt/etc/default/grub"):
                            try:
                                with open("/mnt/etc/default/grub", "r") as gf:
                                    g_content = gf.read()
                                    m = re.search(r"(resume=UUID=[^\s\"]+\s+resume_offset=\d+(\s+zswap\.enabled=0)?)", g_content)
                                    if m:
                                        resume_opts = " " + m.group(1)
                            except Exception:
                                pass

                        if resume_opts and os.path.isfile("/mnt/boot/refind_linux.conf"):
                            try:
                                with open("/mnt/boot/refind_linux.conf", "r") as rf:
                                    rl_data = rf.read()
                                # Strip existing resume parameters cleanly (with OR without a
                                # leading space; e.g. right after '"' or 'root=UUID=...')
                                rl_data = re.sub(r'(?:^|[\s"\'])(?:resume=UUID=[^\s"\']+|resume_offset=\d+|zswap\.enabled=\d+)',
                                                 lambda m: m.group(1).strip() or ' ', rl_data)
                                rl_data = re.sub(r'\s{2,}', ' ', rl_data)
                                rl_data = re.sub(r'(root=UUID=[^\s"\']*)', r'\1' + resume_opts, rl_data)
                                with open("/mnt/boot/refind_linux.conf", "w") as rf:
                                    rf.write(rl_data)
                            except Exception:
                                pass

                        # Check if dual boot is present (Windows Boot Manager, other EFI entries, or detected via os-prober / install mode)
                        other_os_entries = []
                        has_dual_boot = (self.install_mode == "dualboot" or getattr(self, "selected_install_mode", "") == "dualboot")
                        win_loader = f"{esp_root}/EFI/Microsoft/Boot/bootmgfw.efi"
                        if os.path.isfile(win_loader):
                            has_dual_boot = True
                            win_icon = f"{icon_prefix}/themes/rEFInd-Regular-Dark/icons/os_win.png"
                            other_os_entries.append(
                                'menuentry "Windows Boot Manager" {\n'
                                f"    icon {win_icon}\n"
                                "    loader /EFI/Microsoft/Boot/bootmgfw.efi\n"
                                "}\n"
                            )

                        if not has_dual_boot:
                            try:
                                prober_res = subprocess.check_output(["os-prober"], stderr=subprocess.DEVNULL, universal_newlines=True).strip()
                                for pline in prober_res.splitlines():
                                    pline = pline.strip()
                                    if not pline:
                                        continue
                                    pdev = pline.split(":")[0]
                                    if "PULSAR" in pline.upper():
                                        continue
                                    if getattr(self, "selected_disk", None) and pdev.startswith(str(self.selected_disk)):
                                        continue
                                    has_dual_boot = True
                                    break
                            except Exception:
                                pass

                        # In a dual-boot setup rEFInd MUST be able to scan and
                        # automatically discover the other OS bootloader(s)
                        # (Windows Boot Manager, another Linux install, other
                        # ESPs...). Use auto-scan mode so they show up, but keep
                        # OUR Pulsar entries FIXED: we exclude our own root
                        # volume (PULSAR_OS) and our recovery kernel copies from
                        # auto-detection, so the curated menu entries below (the
                        # only ones carrying the resume= parameters) remain the
                        # only Pulsar entries. scanfor only scans internal and
                        # external disks (no 'bios'/'biosexternal'/'optical'),
                        # avoiding the legacy/CSM notice and "Hit any key" pause.
                        if has_dual_boot:
                            scanfor_mode = (
                                "scanfor manual,internal,external\n"
                                "dont_scan_volumes PULSAR_OS,PULSAR_RECOVERY,PULSAR_BOOT,PULSAR_LIVE,PULSAROS_LIVE,CDROM\n"
                                "dont_scan_dirs EFI/recovery,recovery,EFI/BOOT/recovery,live,@,@/boot,themes,drivers_x64,EFI/PulsarOS\n"
                                "dont_scan_files vmlinuz*,vmlinuz*.efi,vmlinuz-recovery*,initramfs*,initrd*"
                            )
                        else:
                            scanfor_mode = (
                                "scanfor manual\n"
                                "dont_scan_volumes PULSAR_OS,PULSAR_RECOVERY,PULSAR_BOOT,PULSAR_LIVE,PULSAROS_LIVE,CDROM\n"
                                "dont_scan_dirs EFI,boot,recovery,live,@,@/boot,themes,drivers_x64,EFI/PulsarOS\n"
                                "dont_scan_files *"
                            )
                        extra_entries_str = ("\n" + "\n".join(other_os_entries)) if other_os_entries else ""

                        # El kernel de recovery NO vive en /boot del rootfs
                        # instalado (a propósito, ver deploy_kernel_to_recovery),
                        # así que la entrada debe apuntar a donde realmente se
                        # desplegó: partición PULSAR_RECOVERY o ESP/EFI/recovery.
                        # Si se deja /@/boot/vmlinuz-recovery, rEFInd falla con
                        # "Invalid loader file! / Not Found while loading
                        # vmlinuz-recovery" y el recovery desaparece del sistema
                        # instalado (aunque funcione desde la ISO live).
                        rec_volume, rec_loader, rec_initrd, rec_found = resolve_recovery_boot_paths(esp_root)
                        rec_volume_line = f"    volume {rec_volume}\n" if rec_volume else ""
                        if rec_found:
                            log_msg(f"rEFInd recovery entry -> volume={rec_volume or '(ESP)'} "
                                    f"loader={rec_loader} initrd={rec_initrd}")
                        else:
                            # Aviso explícito: sin kernel desplegado la entrada de
                            # recovery será inválida y rEFInd mostrará
                            # "Invalid loader file! / Not Found while loading
                            # vmlinuz-recovery". Antes esto pasaba silenciosamente.
                            log_msg("ERROR: no se encontró el kernel de recovery desplegado "
                                    f"(ESP/EFI/recovery, PULSAR_RECOVERY/boot o /@/boot); "
                                    f"la entrada de recovery quedará rota: loader={rec_loader} "
                                    "— revisa que la ISO incluya /recovery/vmlinuz-recovery")

                        if boot_part:
                            # Dedicated unencrypted ext4 /boot partition (PULSAR_BOOT).
                            # Stage kernel and initrd onto the FAT32 ESP (/EFI/PulsarOS/) when
                            # free space allows so UEFI/rEFInd boots without relying on ext4_x64.efi,
                            # and fall back to volume PULSAR_BOOT if the ESP is too small.
                            if self.install_encryption and luks_uuid:
                                boot_opts = f"rd.luks.name={luks_uuid}=pulsar_cryptroot cryptdevice=UUID={luks_uuid}:pulsar_cryptroot root=/dev/mapper/pulsar_cryptroot rootflags=subvol=@ rw quiet splash{resume_opts}"
                            else:
                                boot_opts = f"root=UUID={root_uuid} rootflags=subvol=@ rw quiet splash{resume_opts}"

                            esp_staged = False
                            if is_efi and esp_root and installed_k_file and installed_initrd_file:
                                try:
                                    free_bytes = shutil.disk_usage(esp_root).free
                                    k_sz = os.path.getsize(installed_k_file)
                                    initrd_sz = os.path.getsize(installed_initrd_file)
                                    if free_bytes > (k_sz + initrd_sz + 15 * 1024 * 1024):
                                        os.makedirs(f"{esp_root}/EFI/PulsarOS", exist_ok=True)
                                        shutil.copy2(installed_k_file, f"{esp_root}/EFI/PulsarOS/{k_name}")
                                        shutil.copy2(installed_initrd_file, f"{esp_root}/EFI/PulsarOS/{initrd_name}")
                                        if not is_arch:
                                            for uc in ("amd-ucode.img", "intel-ucode.img"):
                                                if os.path.exists(f"/mnt/boot/{uc}"):
                                                    shutil.copy2(f"/mnt/boot/{uc}", f"{esp_root}/EFI/PulsarOS/{uc}")
                                        esp_staged = True
                                        log_msg(f"Staged {k_name} and {initrd_name} to ESP EFI/PulsarOS/ for reliable UEFI boot.")
                                        if is_arch:
                                            try:
                                                hooks_dir = "/mnt/etc/pacman.d/hooks"
                                                os.makedirs(hooks_dir, exist_ok=True)
                                                with open(f"{hooks_dir}/99-pulsaros-esp-sync.hook", "w") as hf:
                                                    hf.write(
                                                        "[Trigger]\n"
                                                        "Type = Path\n"
                                                        "Operation = Install\n"
                                                        "Operation = Upgrade\n"
                                                        "Target = usr/lib/modules/*/vmlinuz\n"
                                                        "Target = boot/initramfs-*.img\n\n"
                                                        "[Action]\n"
                                                        "Description = Syncing kernel and initramfs to ESP EFI/PulsarOS...\n"
                                                        "When = PostTransaction\n"
                                                        "Exec = /bin/sh -c 'mkdir -p /boot/efi/EFI/PulsarOS && cp -f /boot/vmlinuz-* /boot/initramfs-*.img /boot/efi/EFI/PulsarOS/ 2>/dev/null || true'\n"
                                                    )
                                            except Exception as hook_err:
                                                log_msg(f"Notice: could not write ESP sync pacman hook: {hook_err}")
                                    else:
                                        log_msg(f"Notice: ESP free space ({free_bytes // 1048576}MB) insufficient for EFI/PulsarOS staging; using PULSAR_BOOT.")
                                except Exception as esp_stage_err:
                                    log_msg(f"Notice: ESP kernel/initrd staging skipped: {esp_stage_err}")

                            if esp_staged:
                                if is_arch:
                                    esp_ucode_lines = ""
                                else:
                                    esp_ucode_lines = "".join(
                                        f"    initrd /EFI/PulsarOS/{uc}\n"
                                        for uc in ("amd-ucode.img", "intel-ucode.img")
                                        if os.path.exists(f"{esp_root}/EFI/PulsarOS/{uc}")
                                    )
                                pulsar_entry = (
                                    'menuentry "Pulsar OS" {\n'
                                    f"    icon {icon_os}\n"
                                    f"    loader /EFI/PulsarOS/{k_name}\n"
                                    f"{esp_ucode_lines}"
                                    f"    initrd /EFI/PulsarOS/{initrd_name}\n"
                                    f'    options "{boot_opts}"\n'
                                    '    submenuentry "Boot to single-user mode" {\n'
                                    f'        options "{boot_opts.replace("quiet splash", "single")}"\n'
                                    "    }\n"
                                    "}\n"
                                )
                            else:
                                if is_arch:
                                    boot_ucode_lines = ""
                                else:
                                    boot_ucode_lines = "".join(
                                        f"    initrd /{uc}\n"
                                        for uc in ("amd-ucode.img", "intel-ucode.img")
                                        if os.path.exists(f"/mnt/boot/{uc}")
                                    )
                                pulsar_entry = (
                                    'menuentry "Pulsar OS" {\n'
                                    f"    icon {icon_os}\n"
                                    "    volume PULSAR_BOOT\n"
                                    f"    loader /{k_name}\n"
                                    f"{boot_ucode_lines}"
                                    f"    initrd /{initrd_name}\n"
                                    f'    options "{boot_opts}"\n'
                                    '    submenuentry "Boot to single-user mode" {\n'
                                    f'        options "{boot_opts.replace("quiet splash", "single")}"\n'
                                    "    }\n"
                                    "}\n"
                                )
                        elif self.install_encryption and is_efi and esp_root:
                            # Fallback when encrypted but no dedicated /boot partition:
                            # Deploy kernel and initramfs to ESP EFI/PulsarOS if space allows
                            try:
                                free_bytes = shutil.disk_usage(esp_root).free
                                k_sz = os.path.getsize(installed_k_file) if installed_k_file and os.path.isfile(installed_k_file) else 0
                                initrd_sz = os.path.getsize(installed_initrd_file) if installed_initrd_file and os.path.isfile(installed_initrd_file) else 0
                                if free_bytes > (k_sz + initrd_sz + 15 * 1024 * 1024):
                                    os.makedirs(f"{esp_root}/EFI/PulsarOS", exist_ok=True)
                                    if installed_k_file and os.path.isfile(installed_k_file):
                                        shutil.copy2(installed_k_file, f"{esp_root}/EFI/PulsarOS/{k_name}")
                                    if installed_initrd_file and os.path.isfile(installed_initrd_file):
                                        shutil.copy2(installed_initrd_file, f"{esp_root}/EFI/PulsarOS/{initrd_name}")
                                    for uc in ("amd-ucode.img", "intel-ucode.img"):
                                        if os.path.exists(f"/mnt/boot/{uc}"):
                                            shutil.copy2(f"/mnt/boot/{uc}", f"{esp_root}/EFI/PulsarOS/{uc}")
                                else:
                                    log_msg(f"Notice: Not enough ESP space to stage {initrd_name} ({free_bytes // 1048576}MB free)")
                            except Exception as esp_copy_err:
                                log_msg(f"Warning: ESP kernel/initrd staging: {esp_copy_err}")

                            if is_arch:
                                esp_ucode_lines = ""
                            else:
                                esp_ucode_lines = "".join(
                                    f"    initrd /EFI/PulsarOS/{uc}\n"
                                    for uc in ("amd-ucode.img", "intel-ucode.img")
                                    if os.path.exists(f"{esp_root}/EFI/PulsarOS/{uc}")
                                )
                            enc_boot_opts = f"rd.luks.name={luks_uuid}=pulsar_cryptroot cryptdevice=UUID={luks_uuid}:pulsar_cryptroot root=/dev/mapper/pulsar_cryptroot rootflags=subvol=@ rw quiet splash{resume_opts}"
                            pulsar_entry = (
                                'menuentry "Pulsar OS" {\n'
                                "    graphics on\n"
                                f"    icon {icon_os}\n"
                                f"    loader /EFI/PulsarOS/{k_name}\n"
                                f"{esp_ucode_lines}"
                                f"    initrd /EFI/PulsarOS/{initrd_name}\n"
                                f'    options "{enc_boot_opts}"\n'
                                '    submenuentry "Boot to single-user mode" {\n'
                                f'        options "{enc_boot_opts.replace("quiet splash", "single")}"\n'
                                "    }\n"
                                "}\n"
                            )
                        else:
                            pulsar_entry = (
                                'menuentry "Pulsar OS" {\n'
                                "    graphics on\n"
                                f"    icon {icon_os}\n"
                                "    volume PULSAR_OS\n"
                                f"    loader /@/boot/{k_name}\n"
                                f"{ucode_lines}"
                                f"    initrd /@/boot/{initrd_name}\n"
                                f'    options "root=UUID={root_uuid} rootflags=subvol=@ rw quiet splash{resume_opts}"\n'
                                '    submenuentry "Boot to single-user mode" {\n'
                                f'        options "root=UUID={root_uuid} rootflags=subvol=@ rw single{resume_opts}"\n'
                                "    }\n"
                                "}\n"
                            )

                        menu_block = (
                            f"\n{MENU_BEGIN}\n"
                            "# Show the explicit curated entries below. In dual-boot\n"
                            "# setups rEFInd additionally auto-scans for other OSes.\n"
                            "# Solo se muestran las entradas curadas; en dual boot rEFInd\n"
                            "# además auto-escanea en busca de otros sistemas.\n"
                            f"{scanfor_mode}\n"
                            "use_graphics_for linux,osx,windows\n"
                            'default_selection "Pulsar OS,+,1"\n'
                            "hideui singleuser,hints\n"
                            "\n"
                            f"{pulsar_entry}"
                            "\n"
                            'menuentry "Recovery" {\n'
                            "    graphics on\n"
                            f"    icon {icon_rec}\n"
                            f"{rec_volume_line}"
                            f"    loader {rec_loader}\n"
                            f"    initrd {rec_initrd}\n"
                            f'    options "{rec_active_opts}"\n'
                            '    submenuentry "Boot Recovery (Debug Mode)" {\n'
                            f'        options "{rec_active_opts.replace("quiet splash", "loglevel=7 live-debug")}"\n'
                            "    }\n"
                            '    submenuentry "Boot Recovery (Safe Graphics)" {\n'
                            f'        options "{rec_active_opts.replace("quiet splash", "nomodeset")}"\n'
                            "    }\n"
                            "}\n"
                            f"{extra_entries_str}"
                            f"{MENU_END}\n"
                        )

                        content = ""
                        if os.path.isfile(conf_path):
                            with open(conf_path, "r") as f:
                                content = f.read()
                        content = content.replace("#enable_mouse", "enable_mouse")
                        content = content.replace("enable_mouse", "enable_mouse", 1)
                        theme_conf_path = f"{rd}/themes/rEFInd-Regular-Dark/theme.conf"
                        if os.path.isfile(theme_conf_path):
                            try:
                                with open(theme_conf_path, "r") as tf:
                                    tdata = tf.read()
                                if "hideui" in tdata:
                                    tdata = re.sub(r'hideui.*', 'hideui singleuser,hints', tdata)
                                else:
                                    tdata += "\nhideui singleuser,hints\n"
                                with open(theme_conf_path, "w") as tf:
                                    tf.write(tdata)
                            except Exception:
                                pass
                        if "include themes/rEFInd-Regular-Dark/theme.conf" not in content:
                            content += "\ninclude themes/rEFInd-Regular-Dark/theme.conf\n"
                        content = re.sub(
                            re.escape(MENU_BEGIN) + r".*?" + re.escape(MENU_END) + r"\n?",
                            "",
                            content,
                            flags=re.DOTALL,
                        )
                        if "/EFI/recovery/vmlinuz.efi" in content:
                            # La versión anterior (published 1.0.163) generaba la
                            # entrada de recovery con un submenuentry anidado; el
                            # patrón anterior (no-greedy) cortaba en el cierre del
                            # submenú y dejaba un "}" huérfano que rompía el
                            # refind.conf al reinstalar. Se admite un nivel de
                            # anidamiento.
                            content = re.sub(
                                r'\nmenuentry "Pulsar OS Recovery" \{(?:[^{}]|\{[^{}]*\})*\}\n',
                                "\n",
                                content,
                                flags=re.DOTALL,
                            )
                        content += menu_block
                        with open(conf_path, "w") as f:
                            f.write(content)
                        log_msg(f"rEFInd menu configured: {conf_path}")
                    except Exception as cfg_err:
                        log_msg(f"ERROR configuring {conf_path}: {cfg_err}")

            def configure_grub_default():
                """Configure GRUB default parameters (/etc/default/grub), including cryptodisk if encrypted."""
                if "TEST_MODE" in os.environ:
                    return

                grub_default = "/mnt/etc/default/grub"
                rl_resume_opts = ""
                target_offset = get_target_swap_offset()
                if target_offset and root_uuid:
                    rl_resume_opts = f" resume=UUID={root_uuid} resume_offset={target_offset} zswap.enabled=0"
                if not rl_resume_opts and os.path.isfile("/mnt/boot/refind_linux.conf"):
                    try:
                        with open("/mnt/boot/refind_linux.conf", "r") as rf:
                            m = re.search(r"(resume=UUID=[^\s\"]+\s+resume_offset=\d+(\s+zswap\.enabled=0)?)", rf.read())
                            if m:
                                rl_resume_opts = " " + m.group(1)
                    except Exception:
                        pass

                grub_cmdline = '"rootflags=subvol=@"'
                if self.install_encryption and luks_uuid:
                    grub_cmdline = f'"rootflags=subvol=@ rd.luks.name={luks_uuid}=pulsar_cryptroot cryptdevice=UUID={luks_uuid}:pulsar_cryptroot"'

                grub_params = {
                    "GRUB_DISTRIBUTOR": '"Pulsar OS"',
                    "GRUB_DISABLE_OS_PROBER": "false",
                    "GRUB_DISABLE_RECOVERY": "true",
                    "GRUB_TIMEOUT": "5",
                    "GRUB_TIMEOUT_STYLE": "menu",
                    "GRUB_GFXMODE": '"1920x1080,1280x720,1024x768,auto"',
                    "GRUB_CMDLINE_LINUX": grub_cmdline,
                    "GRUB_CMDLINE_LINUX_DEFAULT": f'"rw quiet splash{rl_resume_opts}"',
                }
                if self.install_encryption and not boot_part:
                    grub_params["GRUB_ENABLE_CRYPTODISK"] = "y"

                # Check if GRUB theme exists (or copy from live ISO media so GRUB is always styled)
                theme_candidates = [
                    "/mnt/boot/grub/themes/Particle-circle-window/theme.txt",
                    "/mnt/boot/grub/themes/grub-theme/theme.txt",
                ]
                theme_found = next((t for t in theme_candidates if os.path.isfile(t)), None)
                if not theme_found:
                    for src_theme in (
                        "/run/live/medium/boot/grub/themes/Particle-circle-window",
                        "/lib/live/mount/medium/boot/grub/themes/Particle-circle-window",
                        "/run/archiso/bootmnt/boot/grub/themes/Particle-circle-window",
                    ):
                        if os.path.isfile(os.path.join(src_theme, "theme.txt")):
                            try:
                                dst_theme = "/mnt/boot/grub/themes/Particle-circle-window"
                                os.makedirs("/mnt/boot/grub/themes", exist_ok=True)
                                shutil.copytree(src_theme, dst_theme, dirs_exist_ok=True)
                                theme_found = os.path.join(dst_theme, "theme.txt")
                                log_msg(f"Copied styled GRUB theme from {src_theme} -> {dst_theme}")
                                break
                            except Exception as gt_err:
                                log_msg(f"Notice copying GRUB theme: {gt_err}")
                if theme_found:
                    rel_theme = theme_found.replace("/mnt", "")
                    grub_params["GRUB_THEME"] = f'"{rel_theme}"'

                content = ""
                if os.path.isfile(grub_default):
                    with open(grub_default, "r") as f:
                        content = f.read()

                if not (self.install_encryption and not boot_part):
                    # Ensure cryptodisk is disabled when /boot is on a separate unencrypted partition,
                    # so GRUB does not prompt for passphrase and leaves unlock solely to Plymouth.
                    content = re.sub(r"^#?\s*GRUB_ENABLE_CRYPTODISK=.*$", "# GRUB_ENABLE_CRYPTODISK=y", content, flags=re.MULTILINE)

                for key, val in grub_params.items():
                    pattern = rf"^#?\s*{re.escape(key)}=.*$"
                    if re.search(pattern, content, flags=re.MULTILINE):
                        content = re.sub(pattern, f"{key}={val}", content, flags=re.MULTILINE)
                    else:
                        content += f"\n{key}={val}\n"

                os.makedirs(os.path.dirname(grub_default), exist_ok=True)
                with open(grub_default, "w") as f:
                    f.write(content)
                log_msg(f"✅ Configured {grub_default} (cryptodisk={self.install_encryption and not boot_part})")

            def configure_grub_menus():
                """Configure GRUB default parameters, os-prober for Dual Boot, theme, and recovery entry."""
                if "TEST_MODE" in os.environ:
                    return

                configure_grub_default()

                # Deploy Recovery Entry to /etc/grub.d/15_pulsar_recovery
                grub_d = "/mnt/etc/grub.d"
                os.makedirs(grub_d, exist_ok=True)

                if recovery_part and rec_uuid:
                    primary_rec_search = f"""    # 1. Dedicated PULSAR_RECOVERY partition
    if search --no-floppy --fs-uuid --set=root {rec_uuid}; then
        if [ -f /boot/vmlinuz-recovery ]; then
            linux /boot/vmlinuz-recovery boot=live components locales=en_US.UTF-8 username=live autologin cow_spacesize=4G live-media=/dev/disk/by-uuid/{rec_uuid} live-media-path=recovery module_blacklist=pcspkr i915.modeset=1 amdgpu.modeset=1 nvme_load=yes fsck.mode=skip quiet splash loglevel=3 noprompt --
            initrd /boot/initramfs-recovery.img
            set rec_found=1
        elif [ -f /vmlinuz-recovery ]; then
            linux /vmlinuz-recovery boot=live components locales=en_US.UTF-8 username=live autologin cow_spacesize=4G live-media=/dev/disk/by-uuid/{rec_uuid} live-media-path=recovery module_blacklist=pcspkr i915.modeset=1 amdgpu.modeset=1 nvme_load=yes fsck.mode=skip quiet splash loglevel=3 noprompt --
            initrd /initramfs-recovery.img
            set rec_found=1
        fi
    fi"""
                elif boot_part and boot_uuid:
                    primary_rec_search = f"""    # 1. Dedicated unencrypted /boot partition (PULSAR_BOOT)
    if search --no-floppy --fs-uuid --set=root {boot_uuid}; then
        if [ -f /recovery/vmlinuz-recovery ]; then
            linux /recovery/vmlinuz-recovery boot=live components locales=en_US.UTF-8 username=live autologin cow_spacesize=4G live-media=/dev/disk/by-uuid/{boot_uuid} live-media-path=recovery module_blacklist=pcspkr i915.modeset=1 amdgpu.modeset=1 nvme_load=yes fsck.mode=skip quiet splash loglevel=3 noprompt --
            initrd /recovery/initramfs-recovery.img
            set rec_found=1
        elif [ -f /vmlinuz-recovery ]; then
            linux /vmlinuz-recovery boot=live components locales=en_US.UTF-8 username=live autologin cow_spacesize=4G live-media=/dev/disk/by-uuid/{boot_uuid} live-media-path=recovery module_blacklist=pcspkr i915.modeset=1 amdgpu.modeset=1 nvme_load=yes fsck.mode=skip quiet splash loglevel=3 noprompt --
            initrd /initramfs-recovery.img
            set rec_found=1
        elif [ -f /boot/vmlinuz-recovery ]; then
            linux /boot/vmlinuz-recovery boot=live components locales=en_US.UTF-8 username=live autologin cow_spacesize=4G live-media=/dev/disk/by-uuid/{boot_uuid} live-media-path=recovery module_blacklist=pcspkr i915.modeset=1 amdgpu.modeset=1 nvme_load=yes fsck.mode=skip quiet splash loglevel=3 noprompt --
            initrd /boot/initramfs-recovery.img
            set rec_found=1
        fi
    fi"""
                elif root_uuid and not self.install_encryption:
                    primary_rec_search = f"""    # 1. Root system partition (@ subvolume or flat)
    if search --no-floppy --fs-uuid --set=root {root_uuid}; then
        if [ -f /@/recovery/boot/vmlinuz-recovery ]; then
            linux /@/recovery/boot/vmlinuz-recovery boot=live components locales=en_US.UTF-8 username=live autologin cow_spacesize=4G live-media=/dev/disk/by-uuid/{root_uuid} live-media-path=recovery module_blacklist=pcspkr i915.modeset=1 amdgpu.modeset=1 nvme_load=yes fsck.mode=skip quiet splash loglevel=3 noprompt --
            initrd /@/recovery/boot/initramfs-recovery.img
            set rec_found=1
        elif [ -f /@/boot/vmlinuz-recovery ]; then
            linux /@/boot/vmlinuz-recovery boot=live components locales=en_US.UTF-8 username=live autologin cow_spacesize=4G live-media=/dev/disk/by-uuid/{root_uuid} live-media-path=recovery module_blacklist=pcspkr i915.modeset=1 amdgpu.modeset=1 nvme_load=yes fsck.mode=skip quiet splash loglevel=3 noprompt --
            initrd /@/boot/initramfs-recovery.img
            set rec_found=1
        elif [ -f /recovery/vmlinuz-recovery ]; then
            linux /recovery/vmlinuz-recovery boot=live components locales=en_US.UTF-8 username=live autologin cow_spacesize=4G live-media=/dev/disk/by-uuid/{root_uuid} live-media-path=recovery module_blacklist=pcspkr i915.modeset=1 amdgpu.modeset=1 nvme_load=yes fsck.mode=skip quiet splash loglevel=3 noprompt --
            initrd /recovery/initramfs-recovery.img
            set rec_found=1
        fi
    fi"""
                else:
                    primary_rec_search = ""

                rec_script = f"""#!/bin/sh
exec tail -n +3 $0
# Pulsar OS Recovery Mode Menu Entry
menuentry "Pulsar OS Recovery (Emergency & Bootloader Repair)" --class recovery --class pulsaros-recovery --class os {{
    insmod btrfs
    insmod ext2
    insmod fat
    insmod part_gpt
    insmod part_msdos
    insmod search
    insmod search_label
    insmod search_fs_uuid
    insmod search_fs_file
    insmod test
    insmod all_video

    set rec_found=0

{primary_rec_search}

    # 2. Fallback device search by file
    if [ "$rec_found" = "0" ]; then
        if search --no-floppy --file --set=root /boot/vmlinuz-recovery; then
            linux /boot/vmlinuz-recovery boot=live components locales=en_US.UTF-8 username=live autologin cow_spacesize=4G live-media-path=recovery module_blacklist=pcspkr i915.modeset=1 amdgpu.modeset=1 nvme_load=yes fsck.mode=skip quiet splash loglevel=3 noprompt --
            initrd /boot/initramfs-recovery.img
            set rec_found=1
        elif search --no-floppy --file --set=root /vmlinuz-recovery; then
            linux /vmlinuz-recovery boot=live components locales=en_US.UTF-8 username=live autologin cow_spacesize=4G live-media-path=recovery module_blacklist=pcspkr i915.modeset=1 amdgpu.modeset=1 nvme_load=yes fsck.mode=skip quiet splash loglevel=3 noprompt --
            initrd /initramfs-recovery.img
            set rec_found=1
        elif search --no-floppy --file --set=root /recovery/vmlinuz-recovery; then
            linux /recovery/vmlinuz-recovery boot=live components locales=en_US.UTF-8 username=live autologin cow_spacesize=4G live-media-path=recovery module_blacklist=pcspkr i915.modeset=1 amdgpu.modeset=1 nvme_load=yes fsck.mode=skip quiet splash loglevel=3 noprompt --
            initrd /recovery/initramfs-recovery.img
            set rec_found=1
        elif search --no-floppy --file --set=root /EFI/recovery/vmlinuz-recovery; then
            linux /EFI/recovery/vmlinuz-recovery boot=live components locales=en_US.UTF-8 username=live autologin cow_spacesize=4G live-media-path=recovery module_blacklist=pcspkr i915.modeset=1 amdgpu.modeset=1 nvme_load=yes fsck.mode=skip quiet splash loglevel=3 noprompt --
            initrd /EFI/recovery/initramfs-recovery.img
            set rec_found=1
        elif search --no-floppy --file --set=root /@/recovery/boot/vmlinuz-recovery; then
            linux /@/recovery/boot/vmlinuz-recovery boot=live components locales=en_US.UTF-8 username=live autologin cow_spacesize=4G live-media-path=recovery module_blacklist=pcspkr i915.modeset=1 amdgpu.modeset=1 nvme_load=yes fsck.mode=skip quiet splash loglevel=3 noprompt --
            initrd /@/recovery/boot/initramfs-recovery.img
            set rec_found=1
        elif search --no-floppy --file --set=root /@/boot/vmlinuz-recovery; then
            linux /@/boot/vmlinuz-recovery boot=live components locales=en_US.UTF-8 username=live autologin cow_spacesize=4G live-media-path=recovery module_blacklist=pcspkr i915.modeset=1 amdgpu.modeset=1 nvme_load=yes fsck.mode=skip quiet splash loglevel=3 noprompt --
            initrd /@/boot/initramfs-recovery.img
            set rec_found=1
        fi
    fi
}}
"""
                rec_script = rec_script.replace(" live-media=any live-media-path=live", " live-media-path=recovery")
                rec_script = rec_script.replace(" live-media=any", "")
                rec_script_path = f"{grub_d}/15_pulsar_recovery"
                with open(rec_script_path, "w") as f:
                    f.write(rec_script)
                os.chmod(rec_script_path, 0o755)

                # Saneado Bug #1: si el /boot del sistema instalado quedó contaminado
                # con kernel/inicramfs de recovery (instalaciones antiguas), retirarlos
                # ANTES de regenerar grub.cfg para que 10_linux no arranque por defecto
                # el kernel Debian de recovery sobre el rootfs Arch (sin input). Solo se
                # eliminan si existe una copia válida en el directorio/partición de
                # recovery, para nunca dejar el sistema sin arranque posible.
                for _stray in (
                    "/mnt/boot/vmlinuz-recovery",
                    "/mnt/boot/initramfs-recovery.img",
                    "/mnt/boot/initrd.img-recovery",
                ):
                    _stray_base = os.path.basename(_stray)
                    if os.path.isfile(_stray) and (
                        os.path.isfile(f"/mnt/boot/recovery/{_stray_base}")
                        or os.path.isfile(f"/mnt/recovery/boot/{_stray_base}")
                        or os.path.isfile(f"/mnt/recovery/{_stray_base}")
                    ):
                        try:
                            os.remove(_stray)
                            log_msg(f"Removed stray recovery file from installed /boot: {_stray}")
                        except Exception as _rm_err:
                            log_msg(f"Warning: could not remove {_stray}: {_rm_err}")

                # Ensure VFS is mounted for grub-probe / grub-mkconfig
                mount_vfs()

                grub_cfg_path = "/mnt/boot/grub/grub.cfg"

                def _generate_grub_cfg():
                    os.makedirs("/mnt/boot/grub", exist_ok=True)
                    if not is_arch:
                        # Silence Debian 10_linux "Loading Linux ..." / "Loading initial ramdisk ..."
                        # and disable 05_debian_theme so Debian 13's background splash never shows.
                        ten_linux = "/mnt/etc/grub.d/10_linux"
                        if os.path.isfile(ten_linux):
                            try:
                                with open(ten_linux, "r", encoding="utf-8", errors="ignore") as tf:
                                    t_txt = tf.read()
                                t_new = re.sub(r'^quiet_boot="0"', 'quiet_boot="1"', t_txt, flags=re.MULTILINE)
                                t_new = t_new.replace(
                                    'if [ x"$quiet_boot" = x0 ] || [ x"$type" != xsimple ]; then',
                                    'if [ x"$quiet_boot" = x0 ]; then',
                                )
                                if t_new != t_txt:
                                    with open(ten_linux, "w", encoding="utf-8") as tf:
                                        tf.write(t_new)
                            except Exception as tl_err:
                                log_msg(f"Notice patching 10_linux: {tl_err}")
                        deb_theme = "/mnt/etc/grub.d/05_debian_theme"
                        if os.path.isfile(deb_theme):
                            try:
                                os.chmod(deb_theme, 0o644)
                            except Exception:
                                pass
                    if is_arch:
                        exec_cmd(["chroot", "/mnt", "grub-mkconfig", "-o", "/boot/grub/grub.cfg"])
                    elif os.path.exists("/mnt/usr/sbin/update-grub") or os.path.exists("/mnt/usr/bin/update-grub"):
                        exec_cmd(["chroot", "/mnt", "update-grub"])
                    else:
                        exec_cmd(["chroot", "/mnt", "grub-mkconfig", "-o", "/boot/grub/grub.cfg"])

                def _grub_cfg_problems():
                    """Devuelve la lista de problemas que harían el grub.cfg no arrancable.

                    Detecta los dos fallos que dejaban sistemas dual-boot sin bootear:
                      * grub-probe mockeado o fallido -> 10_linux escribe root=/dev/sda
                      * vmlinuz-recovery suelto en /boot -> 10_linux crea una entrada
                        normal que empareja el kernel del initramfs de recovery con el
                        root=UUID= del sistema instalado (sin crypttab -> sin LUKS).
                    """
                    if not os.path.isfile(grub_cfg_path):
                        return ["grub.cfg no fue generado"]
                    try:
                        with open(grub_cfg_path, "r", errors="ignore") as _gf:
                            _cfg = _gf.read()
                    except Exception as _v_err:
                        return [f"no se pudo leer grub.cfg: {_v_err}"]
                    _problems = []
                    if "root=/dev/sda" in _cfg or "insmod /dev/sda" in _cfg:
                        _problems.append("grub-probe devolvió un dispositivo inválido (root=/dev/sda)")
                    if root_uuid and f"root=UUID={root_uuid}" not in _cfg \
                            and "root=/dev/mapper/pulsar_cryptroot" not in _cfg:
                        _problems.append(f"root=UUID={root_uuid} ausente en grub.cfg")
                    for _line in _cfg.splitlines():
                        _s = _line.strip()
                        if _s.startswith("linux") and "vmlinuz-recovery" in _s and "boot=live" not in _s:
                            _problems.append("10_linux generó una entrada vmlinuz-recovery con el root= instalado")
                            break
                    return _problems

                GLib.idle_add(self.update_progress, 0.94, "Generating GRUB multi-boot configuration...")
                grub_cfg_error = None
                for _attempt in (1, 2):
                    try:
                        _generate_grub_cfg()
                        _problems = _grub_cfg_problems()
                        if _problems:
                            raise RuntimeError("; ".join(_problems))
                        grub_cfg_error = None
                        log_msg("GRUB configuration updated with dual-boot (os-prober) and recovery support.")
                        break
                    except Exception as g_cfg_err:
                        grub_cfg_error = g_cfg_err
                        log_msg(f"Warning: GRUB config generation error (attempt {_attempt}/2): {g_cfg_err}")
                        time.sleep(1)

                if grub_cfg_error is not None:
                    if refind_installed:
                        # rEFInd es el bootloader elegido y no consume grub.cfg: un grub.cfg
                        # imperfecto NO debe abortar una instalación rEFInd que funciona.
                        log_msg(f"Warning: grub.cfg inválido, pero rEFInd es el bootloader (non-fatal): {grub_cfg_error}")
                    else:
                        raise RuntimeError(
                            f"GRUB configuration is invalid after 2 attempts: {grub_cfg_error}. "
                            "Se aborta para no reportar como exitosa una instalación que no arrancaría."
                        )

            refind_available = any(
                os.path.exists(p)
                for p in (
                    "/mnt/usr/bin/refind-install",
                    "/mnt/usr/sbin/refind-install",
                    "/mnt/bin/refind-install",
                )
            )
            use_refind = (getattr(self, "selected_bootloader", "refind") == "refind" and refind_available)

            # Early write /etc/default/grub only when GRUB will be used (avoid touching GRUB for rEFInd)
            if not use_refind:
                configure_grub_default()

            GLib.idle_add(self.update_progress, 0.90, "Installing bootloader...")
            mount_vfs()

            if boot_part and not os.path.ismount("/mnt/boot"):
                try:
                    exec_cmd(["mount", "-t", "ext4", boot_part, "/mnt/boot"])
                    log_msg(f"Verified boot partition mounted at /mnt/boot: {boot_part}")
                except Exception as mb_err:
                    log_msg(f"Warning: Re-mounting boot partition failed: {mb_err}")

            if is_efi:
                os.makedirs("/mnt/boot/efi", exist_ok=True)
                if not os.path.ismount("/mnt/boot/efi") and efi_part:
                    try:
                        exec_cmd(["mount", "-t", "vfat", efi_part, "/mnt/boot/efi"])
                        log_msg(f"Verified EFI partition mounted at /mnt/boot/efi: {efi_part}")
                    except Exception as me_err:
                        log_msg(f"Warning: Re-mounting EFI partition failed: {me_err}")

            refind_installed = False

            if is_efi and efi_part and use_refind:
                GLib.idle_add(self.update_progress, 0.90, "Installing rEFInd bootloader...")
                try:
                    target_refind_bin = next(
                        (
                            p
                            for p in (
                                "/usr/bin/refind-install",
                                "/usr/sbin/refind-install",
                                "/bin/refind-install",
                            )
                            if os.path.exists(f"/mnt{p}")
                        ),
                        None,
                    )
                    if target_refind_bin:
                        try:
                            exec_cmd(["chroot", "/mnt", target_refind_bin, "--yes"])
                        except Exception as r_std_err:
                            log_msg(f"Notice: Standard chroot refind-install failed ({r_std_err}), attempting --usedefault fallback...")
                            exec_cmd(["chroot", "/mnt", target_refind_bin, "--yes", "--usedefault", efi_part or disk_path])
                    else:
                        live_refind_install = next(
                            (
                                p
                                for p in (
                                    "/usr/bin/refind-install",
                                    "/usr/sbin/refind-install",
                                    "/bin/refind-install",
                                )
                                if os.path.exists(p)
                            ),
                            None,
                        )
                        if live_refind_install is None:
                            raise RuntimeError("refind-install not found in target /mnt or live system")
                        try:
                            exec_cmd([live_refind_install, "--root", "/mnt", "--yes"])
                        except Exception as r_std_err:
                            log_msg(f"Notice: Standard refind-install failed ({r_std_err}), attempting --usedefault fallback...")
                            exec_cmd([live_refind_install, "--root", "/mnt", "--yes", "--usedefault", efi_part or disk_path])
                    refind_installed = True
                except Exception as ref_err:
                    _safe_console_print(f"Warning: refind-install failed: {ref_err}. Falling back to GRUB.")
                    if efi_part:
                        try:
                            exec_cmd(["chroot", "/mnt", "grub-install", "--target=x86_64-efi", "--efi-directory=/boot/efi", "--bootloader-id=PulsarOS", "--recheck"])
                        except Exception:
                            pass
                        # No pisar un EFI/BOOT/BOOTX64.EFI preexistente (típicamente el
                        # loader de respaldo de rEFInd): el fallback removable podría
                        # destruir un arranque que sí funcionaba.
                        if os.path.exists("/mnt/boot/efi/EFI/BOOT/BOOTX64.EFI"):
                            log_msg("Preserving existing EFI/BOOT/BOOTX64.EFI: se omite 'grub-install --removable'.")
                        else:
                            exec_cmd(["chroot", "/mnt", "grub-install", "--target=x86_64-efi", "--efi-directory=/boot/efi", "--removable", "--recheck"])
                    else:
                        exec_cmd(["chroot", "/mnt", "grub-install", "--target=i386-pc", "--recheck", "--force", disk_path])
                else:
                    GLib.idle_add(self.update_progress, 0.92, "Configuring rEFInd...")
                    esp_root = "/mnt/boot/efi"
                    try:
                        stale_dirs = (
                            "EFI/Linux",
                            "EFI/systemd",
                            "EFI/tools",
                            "EFI/BOOT",
                            "loader",
                            "grub",
                        )
                        stale_files = (
                            "vmlinuz-linux",
                            "initramfs-linux.img",
                            "initramfs-linux-fallback.img",
                            "amd-ucode.img",
                            "refind_linux.conf",
                        )
                        if "TEST_MODE" not in os.environ and self.install_mode == "erase":
                            for rel in stale_dirs:
                                subprocess.run(
                                    ["rm", "-rf", f"{esp_root}/{rel}"],
                                    capture_output=True,
                                )
                            for rel in stale_files:
                                subprocess.run(
                                    ["rm", "-f", f"{esp_root}/{rel}"],
                                    capture_output=True,
                                )

                        refind_linux_conf = "/mnt/boot/refind_linux.conf"
                        # Include hibernation resume parameters here too: entries
                        # auto-detected by rEFInd and tools that rewrite this file
                        # must keep resume= / resume_offset= / zswap.enabled=0.
                        rl_resume_opts = ""
                        target_offset = get_target_swap_offset()
                        if target_offset and root_uuid:
                            rl_resume_opts = f" resume=UUID={root_uuid} resume_offset={target_offset} zswap.enabled=0"
                        if not rl_resume_opts:
                            try:
                                with open(refind_linux_conf, "r") as rf:
                                    m = re.search(r"(resume=UUID=[^\s\"]+\s+resume_offset=\d+(\s+zswap\.enabled=0)?)", rf.read())
                                    if m:
                                        rl_resume_opts = " " + m.group(1)
                            except Exception:
                                pass
                        conf_content = (
                            f'"Boot with standard options"  "root=UUID={root_uuid} rootflags=subvol=@ rw quiet splash{rl_resume_opts}"\n'
                            f'"Boot to single-user mode"    "root=UUID={root_uuid} rootflags=subvol=@ rw single{rl_resume_opts}"\n'
                            f'"Boot with minimal options"   "ro root=UUID={root_uuid} rootflags=subvol=@"\n'
                        )
                        if "TEST_MODE" not in os.environ:
                            os.makedirs("/mnt/boot", exist_ok=True)
                            with open(refind_linux_conf, "w") as f:
                                f.write(conf_content)

                        refind_share = next(
                            (
                                p
                                for p in (
                                    "/mnt/usr/share/refind/refind_x64.efi",
                                    "/mnt/usr/share/refind/refind/refind_x64.efi",
                                )
                                if os.path.isfile(p)
                            ),
                            None,
                        )
                        if refind_share:
                            if "TEST_MODE" not in os.environ:
                                os.makedirs(f"{esp_root}/EFI/BOOT", exist_ok=True)
                                if self.install_mode == "erase" or not os.path.exists(f"{esp_root}/EFI/BOOT/BOOTX64.EFI"):
                                    subprocess.run(
                                        ["cp", refind_share, f"{esp_root}/EFI/BOOT/BOOTX64.EFI"],
                                        capture_output=True,
                                    )

                        refind_root = f"{esp_root}/EFI/refind"
                        boot_fb = f"{esp_root}/EFI/BOOT"
                        debian_fb = f"{esp_root}/EFI/debian"
                        pulsaros_fb = f"{esp_root}/EFI/PulsarOS"
                        theme_src_cands = [
                            "/mnt/usr/share/refind/themes/rEFInd-Regular-Dark",
                            "/usr/share/refind/themes/rEFInd-Regular-Dark",
                            "/run/live/medium/EFI/BOOT/themes/rEFInd-Regular-Dark",
                            "/run/live/medium/themes/rEFInd-Regular-Dark",
                            "/run/archiso/bootmnt/EFI/BOOT/themes/rEFInd-Regular-Dark",
                            "/run/archiso/bootmnt/themes/rEFInd-Regular-Dark",
                            f"{esp_root}/EFI/BOOT/themes/rEFInd-Regular-Dark",
                        ]
                        theme_src = next((p for p in theme_src_cands if os.path.isdir(p) and os.path.isfile(f"{p}/theme.conf")), None)
                        if not theme_src:
                            for s_base in ("/mnt/usr/share", "/usr/share", "/run/live/medium", "/run/archiso/bootmnt"):
                                if os.path.isdir(s_base):
                                    m_themes = glob.glob(f"{s_base}/**/rEFInd-Regular-Dark/theme.conf", recursive=True)
                                    if m_themes:
                                        theme_src = os.path.dirname(m_themes[0])
                                        break

                        if "TEST_MODE" not in os.environ and theme_src:
                            for efidir in (refind_root, boot_fb, debian_fb, pulsaros_fb, esp_root):
                                t_target = f"{efidir}/themes/rEFInd-Regular-Dark"
                                os.makedirs(t_target, exist_ok=True)
                                subprocess.run(
                                    ["cp", "-r", f"{theme_src}/.", t_target],
                                    capture_output=True,
                                )

                        # If dedicated /boot partition is used, ensure /mnt/boot/boot symlink exists
                        if boot_part and os.path.isdir("/mnt/boot") and not os.path.exists("/mnt/boot/boot"):
                            try:
                                subprocess.run(["ln", "-sfn", ".", "/mnt/boot/boot"], capture_output=True)
                            except Exception:
                                pass

                        rec_icon_cands = [
                            "/mnt/usr/share/pulsar-boot-icons/os_recovery.png",
                            "/mnt/usr/share/pulsar-boot-icons/recovery.png",
                            "/usr/share/pulsar-boot-icons/os_recovery.png",
                            "/usr/share/pulsar-boot-icons/recovery.png",
                            "/mnt/usr/share/pulsaros-recovery/os_recovery.png",
                            "/usr/share/pulsaros-recovery/os_recovery.png",
                        ]
                        rec_icon_src = next((p for p in rec_icon_cands if os.path.isfile(p)), None)
                        if rec_icon_src:
                            for idir in (
                                f"{refind_root}/themes/rEFInd-Regular-Dark/icons",
                                f"{boot_fb}/themes/rEFInd-Regular-Dark/icons",
                                f"{debian_fb}/themes/rEFInd-Regular-Dark/icons",
                                f"{pulsaros_fb}/themes/rEFInd-Regular-Dark/icons",
                                f"{refind_root}/icons",
                                refind_root,
                                f"{boot_fb}/icons",
                                boot_fb,
                                f"{debian_fb}/icons",
                                debian_fb,
                                f"{pulsaros_fb}/icons",
                                pulsaros_fb,
                                f"{esp_root}/EFI/recovery",
                                "/mnt/recovery",
                                "/mnt/recovery/boot",
                            ):
                                try:
                                    os.makedirs(idir, exist_ok=True)
                                    shutil.copy2(rec_icon_src, f"{idir}/os_recovery.png")
                                    shutil.copy2(rec_icon_src, f"{idir}/os_recovery-big.png")
                                    shutil.copy2(rec_icon_src, f"{idir}/os_pulsaros_recovery.png")
                                    shutil.copy2(rec_icon_src, f"{idir}/.VolumeIcon.png")
                                except Exception:
                                    pass

                        main_icon_cands = [
                            "/mnt/usr/share/pulsar-boot-icons/os_pulsaros_normal.png",
                            "/mnt/usr/share/pulsar-boot-icons/normal.png",
                            "/usr/share/pulsar-boot-icons/os_pulsaros_normal.png",
                            "/usr/share/pulsar-boot-icons/normal.png",
                            f"{refind_root}/themes/rEFInd-Regular-Dark/icons/os_pulsaros_normal.png",
                            f"{refind_root}/themes/rEFInd-Regular-Dark/icons/os_pulsaros.png",
                            "/mnt/usr/share/icons/hicolor/128x128/apps/pulsar-logo.png",
                            "/mnt/usr/share/icons/hicolor/128x128/apps/pulsaros-logo.png",
                            "/usr/share/icons/hicolor/128x128/apps/pulsar-logo.png",
                            "/usr/share/icons/hicolor/128x128/apps/pulsaros-logo.png",
                            "/mnt/usr/share/pulsaros-recovery/logo.png",
                            "/usr/share/pulsaros-recovery/logo.png",
                        ]
                        main_icon_src = next((p for p in main_icon_cands if os.path.isfile(p)), None)
                        if main_icon_src:
                            for idir in (
                                f"{refind_root}/themes/rEFInd-Regular-Dark/icons",
                                f"{boot_fb}/themes/rEFInd-Regular-Dark/icons",
                                f"{debian_fb}/themes/rEFInd-Regular-Dark/icons",
                                f"{pulsaros_fb}/themes/rEFInd-Regular-Dark/icons",
                                f"{refind_root}/icons",
                                refind_root,
                                f"{boot_fb}/icons",
                                boot_fb,
                                f"{debian_fb}/icons",
                                debian_fb,
                                f"{pulsaros_fb}/icons",
                                pulsaros_fb,
                                "/mnt/@/boot",
                                "/mnt/@",
                            ):
                                try:
                                    os.makedirs(idir, exist_ok=True)
                                    shutil.copy2(main_icon_src, f"{idir}/os_pulsaros_normal.png")
                                    shutil.copy2(main_icon_src, f"{idir}/os_pulsaros.png")
                                    shutil.copy2(main_icon_src, f"{idir}/.VolumeIcon.png")
                                except Exception:
                                    pass

                        drv_search_dirs = [
                            "/mnt/usr/share/refind/refind/drivers_x64",
                            "/mnt/usr/share/refind/drivers_x64",
                            "/mnt/usr/lib/refind/drivers_x64",
                            "/usr/share/refind/refind/drivers_x64",
                            "/usr/share/refind/drivers_x64",
                            "/usr/lib/refind/drivers_x64",
                            "/run/archiso/bootmnt/EFI/BOOT/drivers_x64",
                            "/run/archiso/bootmnt/EFI/refind/drivers_x64",
                            "/run/live/medium/EFI/BOOT/drivers_x64",
                            "/run/live/medium/EFI/refind/drivers_x64",
                        ]
                        for drv_name in ["ext4_x64.efi", "btrfs_x64.efi", "iso9660_x64.efi"]:
                            drv_src = next((f"{d}/{drv_name}" for d in drv_search_dirs if os.path.isfile(f"{d}/{drv_name}")), None)
                            if not drv_src:
                                for s_base in ("/mnt/usr/share", "/usr/share", "/run/live/medium", "/run/archiso/bootmnt"):
                                    if os.path.isdir(s_base):
                                        m_drvs = glob.glob(f"{s_base}/**/{drv_name}", recursive=True)
                                        if m_drvs:
                                            drv_src = m_drvs[0]
                                            break
                            if drv_src:
                                for target_dir in (
                                    f"{refind_root}/drivers_x64",
                                    f"{refind_root}/drivers",
                                    f"{boot_fb}/drivers_x64",
                                    f"{boot_fb}/drivers",
                                    f"{debian_fb}/drivers_x64",
                                    f"{debian_fb}/drivers",
                                    f"{pulsaros_fb}/drivers_x64",
                                    f"{pulsaros_fb}/drivers",
                                    f"{esp_root}/drivers_x64",
                                    f"{esp_root}/drivers",
                                ):
                                    try:
                                        os.makedirs(target_dir, exist_ok=True)
                                        shutil.copy2(drv_src, f"{target_dir}/{drv_name}")
                                    except Exception:
                                        pass
                    except Exception as theme_err:
                        _safe_console_print(f"Warning: rEFInd theme configuration failed: {theme_err}")
            elif is_efi and efi_part:
                GLib.idle_add(self.update_progress, 0.90, "Installing GRUB bootloader (UEFI)...")
                try:
                    exec_cmd(["chroot", "/mnt", "grub-install", "--target=x86_64-efi", "--efi-directory=/boot/efi", "--bootloader-id=PulsarOS", "--recheck"])
                except Exception as g_err:
                    _safe_console_print(f"Warning: Standard grub-install failed: {g_err}. Proceeding with removable fallback...")
                # NO sobrescribir EFI/BOOT/BOOTX64.EFI si ya existe: es el loader de
                # respaldo del firmware y puede ser rEFInd (u otro gestor) ya instalado
                # en la ESP. --removable lo reemplaza por GRUB y rompería ese arranque.
                removable_loader = "/mnt/boot/efi/EFI/BOOT/BOOTX64.EFI"
                if os.path.exists(removable_loader):
                    log_msg(
                        "Preserving existing EFI/BOOT/BOOTX64.EFI (rEFInd u otro loader de respaldo): "
                        "se omite 'grub-install --removable' para no sobrescribir el gestor actual."
                    )
                else:
                    try:
                        exec_cmd(["chroot", "/mnt", "grub-install", "--target=x86_64-efi", "--efi-directory=/boot/efi", "--removable", "--recheck"])
                    except Exception as g_rem_err:
                        _safe_console_print(f"Warning: Removable fallback grub-install: {g_rem_err}")
            else:
                GLib.idle_add(self.update_progress, 0.90, "Installing GRUB bootloader (BIOS/MBR)...")
                log_msg(f"Installing BIOS/MBR GRUB onto {disk_path}...")
                os.makedirs("/mnt/boot/grub", exist_ok=True)
                exec_cmd(["chroot", "/mnt", "grub-install", "--target=i386-pc", "--recheck", "--force", disk_path])
                
            esp_root = "/mnt/boot/efi"

            # ── Driver installation (Executed BEFORE mkinitcpio / initramfs generation) ───
            # Any DKMS modules (e.g. broadcom-wl-dkms) and header dependencies must be
            # installed and compiled before the final mkinitcpio -P / update-initramfs runs,
            # so the produced initramfs image includes all necessary drivers and is never
            # truncated or overwritten after bootloader configuration.
            if self.install_broadcom and self._is_apple_hardware():
                # On Apple hardware the open-source brcmfmac driver is the one
                # that works; the Broadcom STA driver + brcmfmac blacklist would
                # kill Wi-Fi, so the STA install path is skipped entirely.
                _safe_console_print("Apple hardware detected — skipping Broadcom STA driver to keep brcmfmac Wi-Fi working.")
            if self.install_broadcom and not self._is_apple_hardware():
                policy_file = "/mnt/usr/sbin/policy-rc.d"
                try:
                    # Check network connectivity
                    has_net = subprocess.run(
                        ["ping", "-c", "1", "-W", "3", "1.1.1.1"],
                        capture_output=True
                    ).returncode == 0 or subprocess.run(
                        ["curl", "-s", "-I", "-m", "3", "https://archlinux.org"],
                        capture_output=True
                    ).returncode == 0

                    if not has_net:
                        _safe_console_print("Notice: No active Internet connection. Broadcom driver installation skipped. Install later with Driver Manager.")
                    elif is_arch:
                        # Arch Linux path
                        GLib.idle_add(self.update_progress, 0.91, "Installing Broadcom drivers...")
                        try:
                            exec_cmd(["chroot", "/mnt", "pacman", "-Sy", "--noconfirm"])
                            exec_cmd(["chroot", "/mnt", "pacman", "-S", "--noconfirm", "--needed",
                                      "broadcom-wl-dkms", "linux-headers"])
                        except Exception as arch_net_err:
                            _safe_console_print(f"Notice: Broadcom install error: {arch_net_err}")

                        # blacklist conflicting open-source drivers
                        blacklist = (
                            "blacklist b43\n"
                            "blacklist b43legacy\n"
                            "blacklist ssb\n"
                            "blacklist bcm43xx\n"
                            "blacklist brcm80211\n"
                            "blacklist brcmfmac\n"
                            "blacklist brcmsmac\n"
                        )
                        if "TEST_MODE" not in os.environ:
                            os.makedirs("/mnt/etc/modprobe.d", exist_ok=True)
                            with open("/mnt/etc/modprobe.d/broadcom-sta-blacklist.conf", "w") as f:
                                f.write(blacklist)
                    else:
                        # Debian path
                        try:
                            # Create policy-rc.d to prevent service start in chroot
                            if "TEST_MODE" not in os.environ:
                                os.makedirs(os.path.dirname(policy_file), exist_ok=True)
                                with open(policy_file, "w") as f:
                                    f.write("#!/bin/sh\nexit 101\n")
                                os.chmod(policy_file, 0o755)

                            # Enable non-free repositories on target sources.list
                            sources_file = "/mnt/etc/apt/sources.list"
                            if "TEST_MODE" not in os.environ and os.path.exists(sources_file):
                                try:
                                    with open(sources_file, "r") as f:
                                        content = f.read()
                                    modified = False
                                    lines = []
                                    for line in content.splitlines():
                                        s_line = line.strip()
                                        if s_line and not s_line.startswith("#") and "main" in s_line:
                                            for comp in ["contrib", "non-free", "non-free-firmware"]:
                                                if comp not in s_line:
                                                    line += f" {comp}"
                                                    modified = True
                                        lines.append(line)
                                    if modified:
                                        with open(sources_file, "w") as f:
                                            f.write("\n".join(lines) + "\n")
                                except Exception as list_err:
                                    _safe_console_print(f"Warning: Failed to update sources.list: {list_err}")

                            # Run apt update to fetch package indices and install broadcom-sta-dkms
                            GLib.idle_add(self.update_progress, 0.91, "Installing Broadcom drivers...")
                            subprocess.run(["chroot", "/mnt", "apt-get", "update"], capture_output=True)
                            res_bcm = subprocess.run([
                                "chroot", "/mnt", "env", "DEBIAN_FRONTEND=noninteractive", "apt-get", "install", "-y",
                                "broadcom-sta-dkms", "linux-headers-amd64"
                            ], capture_output=True, text=True)
                            if res_bcm.returncode != 0:
                                log_msg(f"Notice: Broadcom STA dkms install returned non-zero ({res_bcm.stderr.strip()[:100] if res_bcm.stderr else 'ignored'})")
                            else:
                                log_msg("✅ Broadcom STA dkms driver installed successfully.")

                            blacklist = (
                                "blacklist b43\n"
                                "blacklist b43legacy\n"
                                "blacklist ssb\n"
                                "blacklist bcm43xx\n"
                                "blacklist brcm80211\n"
                                "blacklist brcmfmac\n"
                                "blacklist brcmsmac\n"
                            )
                            if "TEST_MODE" not in os.environ:
                                os.makedirs("/mnt/etc/modprobe.d", exist_ok=True)
                                with open("/mnt/etc/modprobe.d/broadcom-sta-blacklist.conf", "w") as f:
                                    f.write(blacklist)
                        except Exception as deb_err:
                            _safe_console_print(f"Warning: Non-fatal driver step: {deb_err}")
                        finally:
                            if "TEST_MODE" not in os.environ and os.path.exists(policy_file):
                                try:
                                    os.remove(policy_file)
                                except Exception:
                                    pass
                except Exception as drv_err:
                    _safe_console_print(f"Notice: Driver configuration step completed: {drv_err}")

            if self._is_intel_mac():
                try:
                    self._install_intel_mac_drivers(log_msg, is_arch)
                except Exception as mac_err:
                    _safe_console_print(f"Warning: Non-fatal Intel Mac driver error: {mac_err}")

            # ── 6. Install Pulsar OS required/selected extra packages (Flashback Machine, VPN, etc.) onto /mnt ──
            if not getattr(self, "is_offline_install", False):
                try:
                    has_net_target = subprocess.run(
                        ["ping", "-c", "1", "-W", "3", "1.1.1.1"],
                        capture_output=True,
                    ).returncode == 0 or subprocess.run(
                        ["curl", "-s", "-I", "-m", "3", "https://apt.inled.es"],
                        capture_output=True,
                    ).returncode == 0
                    if has_net_target:
                        target_pkgs = []
                        for item in EXTRA_PACKAGES_ITEMS:
                            if not (item.get("required") or (self.install_extra_packages and self.packages_selected.get(item["id"], False))):
                                continue
                            if item.get("is_pulsar_windows") or item.get("is_flatpak_onlyoffice") or item.get("is_flatpak_hidamari"):
                                continue
                            for p in item.get("arch_pkgs" if is_arch else "debian_pkgs", []):
                                if p not in target_pkgs:
                                    target_pkgs.append(p)
                        if target_pkgs:
                            GLib.idle_add(self.update_progress, 0.92, "Installing Pulsar OS apps (Flashback Machine, etc.)...")
                            log_msg(f"Installing Pulsar OS apps in target: {' '.join(target_pkgs)}")
                            if is_arch:
                                res_tp = subprocess.run(
                                    ["chroot", "/mnt", "pacman", "-S", "--noconfirm", "--needed", "--overwrite", "*"] + target_pkgs,
                                    capture_output=True, text=True,
                                )
                                if res_tp.returncode != 0:
                                    for tp in target_pkgs:
                                        subprocess.run(
                                            ["chroot", "/mnt", "pacman", "-S", "--noconfirm", "--needed", "--overwrite", "*", tp],
                                            capture_output=True, text=True,
                                        )
                            else:
                                res_tp = subprocess.run(
                                    ["chroot", "/mnt", "env", "DEBIAN_FRONTEND=noninteractive", "apt-get", "install", "-y", "--no-install-recommends"] + target_pkgs,
                                    capture_output=True, text=True,
                                )
                                if res_tp.returncode != 0:
                                    for tp in target_pkgs:
                                        subprocess.run(
                                            ["chroot", "/mnt", "env", "DEBIAN_FRONTEND=noninteractive", "apt-get", "install", "-y", "--no-install-recommends", tp],
                                            capture_output=True, text=True,
                                        )
                except Exception as tp_err:
                    log_msg(f"Notice: Extra apps install step finished with warning: {tp_err}")

            if is_arch:
                for f_live in [
                    "/mnt/etc/mkinitcpio.conf.d/archiso.conf",
                    "/mnt/etc/mkinitcpio.conf.d/live.conf",
                ]:
                    if os.path.exists(f_live):
                        try:
                            os.remove(f_live)
                        except Exception:
                            pass

                mkinit_path = "/mnt/etc/mkinitcpio.conf"
                if os.path.exists(mkinit_path):
                    with open(mkinit_path, "r") as f:
                        mk_content = f.read()
                    # CRITICAL: With the systemd hook, systemd-hibernate-resume handles
                    # resume from hibernation natively. The legacy busybox 'resume' hook
                    # MUST NOT coexist with 'systemd' or the kernel will hang after
                    # Plymouth splash on every resume attempt. Hard-write the canonical
                    # HOOKS line to eliminate any inherited stale state.
                    if self.install_encryption:
                        canonical_hooks = (
                            "HOOKS=(base systemd autodetect microcode modconf kms "
                            "keyboard sd-vconsole plymouth sd-encrypt block filesystems btrfs)"
                        )
                    else:
                        canonical_hooks = (
                            "HOOKS=(base systemd autodetect microcode modconf kms "
                            "keyboard sd-vconsole plymouth block filesystems btrfs)"
                        )
                    # NOTE: Do NOT hardcode physical GPU modules (amdgpu/radeon/nouveau/i915)
                    # in MODULES. Modern mkinitcpio 42+ includes early firmware for all modules
                    # explicitly listed in MODULES, inflating initramfs by >150MB.
                    # With 'kms' in HOOKS, autodetect includes the active GPU driver dynamically.
                    canonical_modules = (
                        "MODULES=(virtio_gpu bochs vboxvideo vmwgfx "
                        "9p 9pnet 9pnet_virtio virtio_pci virtio_blk)"
                    )
                    mk_content = re.sub(r'^HOOKS=\(.*?\)', canonical_hooks, mk_content, flags=re.MULTILINE)
                    mk_content = re.sub(r'^MODULES=\(.*?\)', canonical_modules, mk_content, flags=re.MULTILINE)
                    with open(mkinit_path, "w") as f:
                        f.write(mk_content)
                    log_msg(f"✅ mkinitcpio HOOKS establecidos: {canonical_hooks}")

                preserve_live_initramfs_for_recovery()

                # Omarchy optimization: If universal pre-baked initramfs-linux.img is present
                # (with sd-encrypt + all storage/GPU modules) and no extra DKMS drivers were installed,
                # skip the slow mkinitcpio chroot execution even for LUKS encrypted installs.
                installed_extra_drivers = (
                    os.path.exists("/mnt/etc/modprobe.d/broadcom-sta-blacklist.conf")
                    or bool(getattr(self, "install_nvidia", False))
                )
                has_prebaked_initramfs = (
                    os.path.isfile("/mnt/boot/initramfs-linux.img")
                    and os.path.getsize("/mnt/boot/initramfs-linux.img") > 1024 * 1024
                )
                is_universal_initramfs = os.path.isfile("/mnt/etc/pulsaros-universal-initramfs")
                if has_prebaked_initramfs and not installed_extra_drivers and (not self.install_encryption or is_universal_initramfs):
                    log_msg("⚡ Omarchy method: Pre-baked universal initramfs-linux.img present — skipping mkinitcpio regeneration.")
                else:
                    try:
                        exec_cmd(["chroot", "/mnt", "mkinitcpio", "-P"])
                        subprocess.run(["sync"])
                    except Exception as mki_err:
                        log_msg(f"Warning: mkinitcpio -P failed (non-fatal): {mki_err}")

                deploy_kernel_to_recovery()

                if refind_installed:
                    configure_refind_menus()
                else:
                    configure_grub_menus()
            else:
                # Debian path
                # 1. Configure resume in initramfs-tools
                if "TEST_MODE" not in os.environ:
                    try:
                        os.makedirs("/mnt/etc/initramfs-tools/conf.d", exist_ok=True)
                        with open("/mnt/etc/initramfs-tools/conf.d/resume", "w") as rf:
                            # Swap is a swapfile on Btrfs or non-existent partition; RESUME=none prevents
                            # initramfs-tools from checking for a swap signature on the root partition.
                            # Hibernation resume is managed directly by kernel parameters (resume=UUID=... resume_offset=...).
                            rf.write("RESUME=none\n")
                        log_msg("✅ Configurado /etc/initramfs-tools/conf.d/resume con RESUME=none")
                    except Exception as deb_res_err:
                        log_msg(f"Warning: Failed to write Debian resume conf: {deb_res_err}")

                if self.install_encryption and "TEST_MODE" not in os.environ:
                    try:
                        os.makedirs("/mnt/etc/cryptsetup-initramfs", exist_ok=True)
                        with open("/mnt/etc/cryptsetup-initramfs/conf-hook", "w") as cfh:
                            cfh.write("CRYPTSETUP=y\nexport CRYPTSETUP=y\n")
                        log_msg("✅ Enabled CRYPTSETUP=y for Debian initramfs.")
                    except Exception as deb_crypt_err:
                        log_msg(f"Warning: Failed to write cryptsetup-initramfs conf-hook: {deb_crypt_err}")

                # 2. Ensure sleep.conf.d drop-in
                if "TEST_MODE" not in os.environ:
                    try:
                        os.makedirs("/mnt/etc/systemd/sleep.conf.d", exist_ok=True)
                        with open("/mnt/etc/systemd/sleep.conf.d/pulsaros-hibernate.conf", "w") as sf:
                            sf.write("[Sleep]\nAllowHibernation=yes\nAllowHybridSleep=yes\nAllowSuspendThenHibernate=yes\nHibernateMode=shutdown\nHibernateState=disk\n")
                    except Exception as deb_slp_err:
                        log_msg(f"Warning: Failed to write sleep drop-in: {deb_slp_err}")

                # 3. Enable Plymouth shutdown services on Debian
                if "TEST_MODE" not in os.environ:
                    for srv in ("plymouth-poweroff.service", "plymouth-reboot.service", "plymouth-halt.service"):
                        try:
                            tgt = srv.split("-")[1].replace(".service", "") + ".target.wants"
                            os.makedirs(f"/mnt/etc/systemd/system/{tgt}", exist_ok=True)
                            for d in ("/lib/systemd/system", "/usr/lib/systemd/system"):
                                if os.path.isfile(f"/mnt{d}/{srv}"):
                                    subprocess.run(["ln", "-sf", f"{d}/{srv}", f"/mnt/etc/systemd/system/{tgt}/{srv}"], capture_output=True)
                        except Exception:
                            pass

                preserve_live_initramfs_for_recovery()
                deploy_kernel_to_recovery()

                # 3b. Remove live-boot initramfs hooks in installed Debian target so
                # update-initramfs never fails on missing /usr/lib/live/boot.
                if "TEST_MODE" not in os.environ:
                    try:
                        subprocess.run(
                            [
                                "chroot", "/mnt", "dpkg", "--purge", "--force-all",
                                "live-boot", "live-boot-initramfs-tools",
                                "live-config", "live-config-systemd",
                            ],
                            capture_output=True,
                        )
                        for _live_hook in (
                            "/mnt/usr/share/initramfs-tools/hooks/live",
                            "/mnt/usr/share/initramfs-tools/scripts/live",
                            "/mnt/usr/share/initramfs-tools/scripts/live-bottom",
                            "/mnt/usr/share/initramfs-tools/scripts/live-premount",
                        ):
                            if os.path.lexists(_live_hook):
                                if os.path.isdir(_live_hook) and not os.path.islink(_live_hook):
                                    shutil.rmtree(_live_hook, ignore_errors=True)
                                else:
                                    os.unlink(_live_hook)
                    except Exception as live_clean_err:
                        log_msg(f"Notice: live-boot hook cleanup warning: {live_clean_err}")

                # 4. Update initramfs on Debian only when needed (encryption, extra DKMS drivers, or live hooks present)
                installed_extra_drivers = (
                    os.path.exists("/mnt/etc/modprobe.d/broadcom-sta-blacklist.conf")
                    or bool(getattr(self, "install_nvidia", False))
                )
                has_prebaked_deb_initrd = (
                    os.path.isfile("/mnt/etc/pulsaros-universal-initramfs")
                    and any(
                        p.startswith("initrd.img-") and "recovery" not in p
                        for p in (os.listdir("/mnt/boot") if os.path.isdir("/mnt/boot") else [])
                    )
                )
                if has_prebaked_deb_initrd and not self.install_encryption and not installed_extra_drivers:
                    log_msg("⚡ Omarchy method: Pre-baked Debian initrd.img present — skipping update-initramfs.")
                    deb_init_error = None
                else:
                    deb_init_error = None
                    for _attempt in (1, 2):
                        try:
                            subprocess.run(["chroot", "/mnt", "rm", "-rf", "/var/tmp/mkinitramfs*"], capture_output=True)
                            exec_cmd(["chroot", "/mnt", "update-initramfs", "-u", "-k", "all"])
                            subprocess.run(["sync"])
                            log_msg("✅ initramfs actualizado en Debian con soporte de hibernación/resume y cryptsetup.")
                            deb_init_error = None
                            break
                        except Exception as deb_init_err:
                            deb_init_error = deb_init_err
                            log_msg(f"Warning: update-initramfs -u -k all failed (attempt {_attempt}/2): {deb_init_err}")
                            time.sleep(1)

                if deb_init_error is not None:
                    # Sin un initramfs válido el sistema no arranca ni con GRUB ni con
                    # rEFInd: es un fallo crítico, nunca una simple advertencia.
                    raise RuntimeError(
                        f"update-initramfs -u -k all falló tras 2 intentos: {deb_init_error}. "
                        "Se aborta para no reportar como exitosa una instalación que no arrancaría."
                    )

                # 4b. Si el sistema va cifrado, verificar que el initramfs contiene el
                # hook cryptroot. Sin él, initramfs-tools no abre el contenedor LUKS y
                # termina en "ALERT! UUID=... does not exist" pese a que el UUID existe.
                _crypt_problem = None
                try:
                    _crypttab = "/mnt/etc/crypttab"
                    if os.path.isfile(_crypttab) and os.path.getsize(_crypttab) > 0:
                        _lsinit = "/usr/bin/lsinitramfs" if os.path.exists("/mnt/usr/bin/lsinitramfs") else "/usr/sbin/lsinitramfs"
                        if os.path.exists(f"/mnt{_lsinit}"):
                            _kvers = sorted(
                                p[len("initrd.img-"):]
                                for p in os.listdir("/mnt/boot")
                                if p.startswith("initrd.img-") and "recovery" not in p and "fallback" not in p
                            )
                            for _kv in _kvers:
                                _res = subprocess.run(
                                    ["chroot", "/mnt", _lsinit, f"/boot/initrd.img-{_kv}"],
                                    capture_output=True, text=True,
                                )
                                if _res.returncode == 0 and "cryptroot" not in _res.stdout:
                                    _crypt_problem = (
                                        f"el initramfs /boot/initrd.img-{_kv} no incluye cryptroot "
                                        "aunque /etc/crypttab tiene entradas"
                                    )
                                    break
                            if _kvers and not _crypt_problem:
                                log_msg(f"✅ Verificado: cryptroot presente en el initramfs ({', '.join(_kvers)}).")
                        else:
                            log_msg("Notice: lsinitramfs no está disponible; no se pudo verificar cryptroot en el initramfs.")
                except Exception as _ck_err:
                    log_msg(f"Warning: no se pudo verificar cryptroot en el initramfs: {_ck_err}")

                if _crypt_problem:
                    raise RuntimeError(
                        f"{_crypt_problem}. Revisa que cryptsetup-initramfs esté instalado y que "
                        "/etc/cryptsetup-initramfs/conf-hook tenga CRYPTSETUP=y. "
                        "Se aborta para no reportar como exitosa una instalación sin desbloqueo LUKS."
                    )

                if refind_installed:
                    configure_refind_menus()
                else:
                    configure_grub_menus()




            # ── Recompile the system dconf database & glib schemas ───────────────────
            # The PulsarOS macOS keybindings (XKB Super<->Ctrl swap, spotlight on
            # <Ctrl>space, etc.) live in /etc/dconf/db/local. The rsync copies the
            # compiled DB and its local.d sources; recompiling here guarantees the
            # installed system applies them even if the compiled DB was missing or
            # stale. This is best-effort: dconf may be absent in minimal targets.
            try:
                GLib.idle_add(self.update_progress, 0.90, "Applying system settings...")
                # 1. Ensure MacTahoe-dark and MacTahoe-light have proper cursor index.theme & cursor.theme
                for ctheme, ccomment in [
                    ("MacTahoe-dark", "MacTahoe Dark Cursor Theme"),
                    ("MacTahoe-light", "MacTahoe Light Cursor Theme"),
                    ("MacTahoe", "MacTahoe Icon Theme"),
                ]:
                    tdir = f"/mnt/usr/share/icons/{ctheme}"
                    if os.path.isdir(tdir):
                        os.makedirs(tdir, exist_ok=True)
                        with open(f"{tdir}/index.theme", "w") as f:
                            f.write(f"[Icon Theme]\nName={ctheme}\nComment={ccomment}\nInherits=Adwaita\n")
                        with open(f"{tdir}/cursor.theme", "w") as f:
                            f.write(f"[Icon Theme]\nName={ctheme}\nInherits=Adwaita\n")

                # Ensure Adwaita has clean cursor.theme
                adw_dir = "/mnt/usr/share/icons/Adwaita"
                if os.path.isdir(adw_dir):
                    with open(f"{adw_dir}/cursor.theme", "w") as f:
                        f.write("[Icon Theme]\nInherits=Adwaita\n")

                # 2. Ensure default cursor fallback exists system-wide
                os.makedirs("/mnt/usr/share/icons/default", exist_ok=True)
                with open("/mnt/usr/share/icons/default/index.theme", "w") as f:
                    f.write("[Icon Theme]\nName=Default\nComment=Default Cursor Theme\nInherits=MacTahoe-dark,Adwaita\n")
                with open("/mnt/usr/share/icons/default/cursor.theme", "w") as f:
                    f.write("[Icon Theme]\nInherits=MacTahoe-dark,Adwaita\n")
                
                # 3. Link cursors for all MacTahoe variants and ensure base cursor aliases exist
                dark_cursors = "/mnt/usr/share/icons/MacTahoe-dark/cursors"
                if os.path.isdir(dark_cursors):
                    for alias_src, alias_dst in [("default", "left_ptr"), ("default", "arrow"), ("pointer", "hand2"), ("pointer", "hand1")]:
                        src_f = f"{dark_cursors}/{alias_src}"
                        dst_f = f"{dark_cursors}/{alias_dst}"
                        if os.path.exists(src_f) and not os.path.exists(dst_f):
                            try:
                                os.symlink(alias_src, dst_f)
                            except Exception:
                                pass

                for icondir in glob.glob("/mnt/usr/share/icons/MacTahoe-*"):
                    if os.path.isdir(icondir):
                        if not os.path.isfile(f"{icondir}/index.theme"):
                            bname = os.path.basename(icondir)
                            with open(f"{icondir}/index.theme", "w") as f:
                                f.write(f"[Icon Theme]\nName={bname}\nComment={bname} Theme\nInherits=MacTahoe-dark,Adwaita\n")
                        if not os.path.exists(f"{icondir}/cursors") and os.path.isdir(dark_cursors):
                            try:
                                os.symlink("../MacTahoe-dark/cursors", f"{icondir}/cursors")
                            except Exception:
                                pass

                # 4. Configure /etc/environment with cursor theme
                env_path = "/mnt/etc/environment"
                env_lines = []
                if os.path.isfile(env_path):
                    with open(env_path, "r") as ef:
                        env_lines = ef.read().splitlines()
                env_lines = [l for l in env_lines if not l.startswith("XCURSOR_THEME=") and not l.startswith("XCURSOR_SIZE=") and not l.startswith("MUTTER_DEBUG_") and not l.startswith("WLR_NO_HARDWARE_CURSORS")]
                env_lines.append("XCURSOR_THEME=MacTahoe-dark")
                env_lines.append("XCURSOR_SIZE=24")
                env_lines.append("MUTTER_DEBUG_ENABLE_ATOMIC_KMS=0")
                env_lines.append("MUTTER_DEBUG_FORCE_KMS_MODE=fallback")
                env_lines.append("WLR_NO_HARDWARE_CURSORS=1")
                os.makedirs(os.path.dirname(env_path), exist_ok=True)
                with open(env_path, "w") as ef:
                    ef.write("\n".join(env_lines) + "\n")

                # 5. Configure SDDM cursor theme
                sddm_dir = "/mnt/etc/sddm.conf.d"
                os.makedirs(sddm_dir, exist_ok=True)
                sddm_theme_conf = f"{sddm_dir}/theme.conf"
                sddm_body = "[Theme]\nCurrent=Pulsar\nCursorTheme=MacTahoe-dark\nCursorSize=24\n"
                with open(sddm_theme_conf, "w") as sf:
                    sf.write(sddm_body)

                # 6. Configure user skeleton and existing home directories
                for target_home in ["/mnt/etc/skel", "/mnt/root"] + glob.glob("/mnt/home/*"):
                    if os.path.isdir(target_home):
                        os.makedirs(f"{target_home}/.icons/default", exist_ok=True)
                        with open(f"{target_home}/.icons/default/index.theme", "w") as f:
                            f.write("[Icon Theme]\nName=Default\nComment=Default Cursor Theme\nInherits=MacTahoe-dark,Adwaita\n")
                        xres_path = f"{target_home}/.Xresources"
                        xres_content = ""
                        if os.path.isfile(xres_path):
                            with open(xres_path, "r") as xf:
                                xres_content = xf.read()
                        if "Xcursor.theme" not in xres_content:
                            with open(xres_path, "a") as xf:
                                xf.write("\nXcursor.theme: MacTahoe-dark\nXcursor.size: 24\n")
                        if os.path.basename(target_home) == "live":
                            subprocess.run(["chroot", "/mnt", "chown", "-R", "live:live", "/home/live"], capture_output=True)

                exec_cmd(["chroot", "/mnt", "glib-compile-schemas", "/usr/share/glib-2.0/schemas/"])
                exec_cmd(["chroot", "/mnt", "dconf", "update"])

                # Configure zRAM kernel module and enable pulsaros-optimizer.service
                try:
                    os.makedirs("/mnt/etc/modules-load.d", exist_ok=True)
                    with open("/mnt/etc/modules-load.d/zram.conf", "w") as zf:
                        zf.write("zram\n")
                    exec_cmd(["chroot", "/mnt", "systemctl", "enable", "pulsaros-optimizer.service"])
                    subprocess.run(["chroot", "/mnt", "systemctl", "enable", "NetworkManager.service"], capture_output=True)
                    subprocess.run(["chroot", "/mnt", "systemctl", "enable", "qemu-guest-agent.service"], capture_output=True)
                    try:
                        if os.path.exists("/mnt/usr/lib/systemd/system/ufw.service") or os.path.exists("/mnt/etc/systemd/system/ufw.service"):
                            exec_cmd(["chroot", "/mnt", "systemctl", "enable", "ufw.service"])
                    except Exception:
                        pass
                    log_msg("✅ Enabled pulsaros-optimizer.service, ufw.service and zram module in target system.")
                except Exception as opt_err:
                    log_msg(f"Notice: optimizer service setup: {opt_err}")
            except Exception as dconf_err:
                _safe_console_print(f"Warning: dconf/schema update failed (non-fatal): {dconf_err}")

            # ──────────────────────────────────────────────────────────
            
            # 1. Touch the setup flag file first while everything is still mounted cleanly
            GLib.idle_add(self.update_progress, 0.95, "Creating setup flag...")
            if "TEST_MODE" not in os.environ:
                try:
                    os.makedirs("/mnt/etc", exist_ok=True)
                    with open("/mnt/etc/pulsar-need-setup", "w") as f:
                        pass
                except Exception as touch_err:
                    _safe_console_print(f"Warning: Failed to create setup flag: {touch_err}")

            # 2. Copy installation logs to target filesystem for persistence
            if "TEST_MODE" not in os.environ:
                try:
                    os.makedirs("/mnt/var/log/pulsaros", exist_ok=True)
                    os.chmod("/mnt/var/log/pulsaros", 0o755)
                    if os.path.exists(log_file):
                        shutil.copy2(log_file, "/mnt/var/log/pulsaros/installer.log")
                    for aux_log in glob.glob("/var/log/pulsaros/*.log") + glob.glob("/tmp/pulsaros-*.log"):
                        if os.path.isfile(aux_log):
                            shutil.copy2(aux_log, f"/mnt/var/log/pulsaros/{os.path.basename(aux_log)}")
                    for plog in glob.glob("/mnt/var/log/pulsaros/*"):
                        try:
                            os.chmod(plog, 0o644)
                        except Exception:
                            pass
                    log_msg("Installation logs saved to /mnt/var/log/pulsaros/")
                except Exception as log_copy_err:
                    _safe_console_print(f"Notice: Failed to copy installation logs to target: {log_copy_err}")

            # 2b. Purge package manager caches to free gigabytes of space on target filesystem
            if "TEST_MODE" not in os.environ:
                GLib.idle_add(self.update_progress, 0.98, "Cleaning package caches to free disk space...")
                log_msg("Purging downloaded package cache on target disk...")
                try:
                    if is_arch:
                        subprocess.run(["chroot", "/mnt", "pacman", "-Scc", "--noconfirm"], capture_output=True)
                        for pkg_f in glob.glob("/mnt/var/cache/pacman/pkg/*.pkg.tar.*"):
                            try:
                                os.remove(pkg_f)
                            except Exception:
                                pass
                    else:
                        subprocess.run(["chroot", "/mnt", "apt-get", "clean"], capture_output=True)
                        for deb_f in glob.glob("/mnt/var/cache/apt/archives/*.deb"):
                            try:
                                os.remove(deb_f)
                            except Exception:
                                pass
                    for tfile in glob.glob("/mnt/tmp/*"):
                        try:
                            if os.path.isdir(tfile):
                                shutil.rmtree(tfile, ignore_errors=True)
                            else:
                                os.remove(tfile)
                        except Exception:
                            pass
                    for vtfile in glob.glob("/mnt/var/tmp/*"):
                        try:
                            if os.path.isdir(vtfile):
                                shutil.rmtree(vtfile, ignore_errors=True)
                            else:
                                os.remove(vtfile)
                        except Exception:
                            pass
                    log_msg("✅ Package cache successfully purged on target.")
                except Exception as purge_err:
                    log_msg(f"Notice: Package cache purge skipped: {purge_err}")

            # 3. Cleanup and unmount all filesystems
            cleanup_mounts(is_efi)
            
            GLib.idle_add(self.on_installation_completed)
            
        except Exception as err:
            # The failure handler itself must be failure-proof: if reporting or
            # cleanup raise (unwritable console/log, busy mounts...), the user
            # must still see the real installation error and the mounts must
            # still be cleaned up. (Observed live: an EIO from print() inside
            # log_msg skipped cleanup_mounts entirely and left the target
            # mounted after a false "INSTALLATION FAILED".)
            try:
                log_msg(f"INSTALLATION FAILED: {err}")
            except Exception:
                pass
            try:
                cleanup_mounts(is_efi)
            except Exception as cleanup_err:
                try:
                    log_msg(f"Warning: cleanup after failed install reported: {cleanup_err}")
                except Exception:
                    pass
            GLib.idle_add(self.on_installation_failed, str(err))
        finally:
            # Restart udisks2 automount daemon so the system goes back to normal state
            if "TEST_MODE" not in os.environ:
                subprocess.run(["systemctl", "start", "udisks2.service"], capture_output=True)

    def _send_logs_via_flydrop(self):
        log_file = "/tmp/pulsaros-install.log"
        if not os.path.exists(log_file):
            log_file = "/tmp/pulsar-recovery.log"
        self._popen_as_user(f"flydrop send '{log_file}' || flydrop '{log_file}' || flydrop")

    def on_installation_completed(self):
        self._stop_feature_carousel()
        self.update_progress(1.0, "Pulsar OS has been successfully installed!")
        if hasattr(self, "btn_finish_flydrop"):
            self.btn_finish_flydrop.set_visible(True)
        self.btn_install_action.set_label("Restart System")
        self.btn_install_action.add_css_class("suggested-action")
        self.btn_install_action.remove_css_class("secondary-action")

    def on_installation_failed(self, error):
        self._stop_feature_carousel()
        self.update_progress(0.0, "Installation failed.")
        
        # Read the log file to display inside the textview
        log_content = ""
        for lf in ["/var/log/pulsaros/installer.log", "/tmp/pulsaros-install.log", "/var/log/pulsaros/packages.log", "/tmp/pulsaros-packages.log"]:
            if os.path.exists(lf):
                try:
                    with open(lf, "r") as f:
                        log_content = f.read()
                    if log_content:
                        break
                except Exception:
                    pass
        
        if not log_content:
            log_content = f"Error details:\n{error}"
            
        buffer = self.error_log_text.get_buffer()
        buffer.set_text(log_content)
        
        # Scroll to the bottom of the log
        GLib.idle_add(self._scroll_log_to_bottom)
        
        self.stack.set_visible_child_name("install_error")

    def _scroll_log_to_bottom(self):
        buffer = self.error_log_text.get_buffer()
        mark = buffer.get_insert()
        self.error_log_text.scroll_to_mark(mark, 0.0, True, 0.5, 1.0)
        return False


class RecoveryApp(Adw.Application):
    def __init__(self):
        super().__init__(
            application_id="es.inled.pulsaros.recovery",
            flags=Gio.ApplicationFlags.NON_UNIQUE
        )

    def do_activate(self):
        try:
            Adw.StyleManager.get_default().set_color_scheme(Adw.ColorScheme.FORCE_DARK)
        except Exception:
            pass
        win = RecoveryWindow(self)
        win.present()


if __name__ == "__main__":
    if "--demo-error" in sys.argv:
        os.environ["DEMO_FAIL"] = "1"
        sys.argv.append("--demo")
    if "--demo" in sys.argv:
        os.environ["DEMO_MODE"] = "1"
        os.environ["TEST_MODE"] = "1"
    if "--test" in sys.argv:
        os.environ["TEST_MODE"] = "1"
    app = RecoveryApp()
    filtered_args = [arg for arg in sys.argv if arg not in ("--demo", "--demo-error", "--test")]
    sys.exit(app.run(filtered_args))
