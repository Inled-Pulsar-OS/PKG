#!/bin/bash
# Pulsar OS - Finder package asset preparer: builds the app against the installed pulsar-uikit.
set -euo pipefail
STAGE_DIR="$(realpath -m "${1:?usage: prepare-assets.sh <staging-dir>}")"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
WORK_DIR="$(mktemp -d)"
trap 'rm -rf "$WORK_DIR"' EXIT

cmake -S "$SCRIPT_DIR" -B "$WORK_DIR/build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr -Wno-dev
cmake --build "$WORK_DIR/build" -j"$(nproc)"
DESTDIR="$STAGE_DIR" cmake --install "$WORK_DIR/build"

# Default file manager associations
if [ -f "$SCRIPT_DIR/portal/mimeapps.list" ]; then
    install -Dm644 "$SCRIPT_DIR/portal/mimeapps.list" \
        "$STAGE_DIR/usr/share/applications/mimeapps.list"
fi

# gnome-session's gnome-mimeapps.list (desktop-specific, higher priority than mimeapps.list) points archives to
# Nautilus; /etc/xdg is read first, so this keeps archives in File Roller and folders in Finder.
if [ -f "$SCRIPT_DIR/portal/gnome-mimeapps.list" ]; then
    install -Dm644 "$SCRIPT_DIR/portal/gnome-mimeapps.list" \
        "$STAGE_DIR/etc/xdg/gnome-mimeapps.list"
fi

# XDG Desktop Portal backend
if [ -f "$SCRIPT_DIR/portal/pulsar-finder-portal" ]; then
    install -Dm755 "$SCRIPT_DIR/portal/pulsar-finder-portal" \
        "$STAGE_DIR/usr/lib/pulsar-finder-portal/pulsar-finder-portal"
    # org.freedesktop.FileManager1 ("Show in folder" from Kdenlive, file-roller, browsers...) handled by Finder
    install -Dm755 "$SCRIPT_DIR/portal/pulsar-filemanager1" \
        "$STAGE_DIR/usr/lib/pulsar-finder-portal/pulsar-filemanager1"
    install -Dm644 "$SCRIPT_DIR/portal/org.freedesktop.FileManager1.service" \
        "$STAGE_DIR/usr/share/dbus-1/services/org.freedesktop.FileManager1.service"
    install -Dm644 "$SCRIPT_DIR/portal/org.freedesktop.impl.portal.desktop.finder.service" \
        "$STAGE_DIR/usr/share/dbus-1/services/org.freedesktop.impl.portal.desktop.finder.service"
    install -Dm644 "$SCRIPT_DIR/portal/finder.portal" \
        "$STAGE_DIR/usr/share/xdg-desktop-portal/portals/finder.portal"
    mkdir -p "$STAGE_DIR/etc/xdg/xdg-desktop-portal"
    install -Dm644 "$SCRIPT_DIR/portal/portals.conf" \
        "$STAGE_DIR/etc/xdg/xdg-desktop-portal/portals.conf"
    cat << "CONF" > "$STAGE_DIR/etc/xdg/xdg-desktop-portal/gnome-portals.conf"
[preferred]
org.freedesktop.impl.portal.FileChooser=finder;gnome;gtk;
default=gnome;gtk;
org.freedesktop.impl.portal.Secret=oo7-portal;gnome-keyring;
CONF
    mkdir -p "$STAGE_DIR/usr/share/xdg-desktop-portal"
    install -Dm644 "$SCRIPT_DIR/portal/portals.conf" \
        "$STAGE_DIR/usr/share/xdg-desktop-portal/pulsar-portals.conf"
    install -Dm644 "$STAGE_DIR/etc/xdg/xdg-desktop-portal/gnome-portals.conf" \
        "$STAGE_DIR/usr/share/xdg-desktop-portal/gnome-portals.conf"
fi

# Environment variables for GTK / Chrome / Electron to use portal file chooser
mkdir -p "$STAGE_DIR/etc/profile.d"
cat << "EOF_PROFILE" > "$STAGE_DIR/etc/profile.d/pulsar-portal.sh"
#!/bin/sh
export GTK_USE_PORTAL=1
EOF_PROFILE
chmod 755 "$STAGE_DIR/etc/profile.d/pulsar-portal.sh"

mkdir -p "$STAGE_DIR/etc/environment.d"
echo "GTK_USE_PORTAL=1" > "$STAGE_DIR/etc/environment.d/10-pulsar-portal.conf"

# Systemd user service
mkdir -p "$STAGE_DIR/usr/lib/systemd/user"
cat << "EOF_SVC" > "$STAGE_DIR/usr/lib/systemd/user/pulsar-finder-portal.service"
[Unit]
Description=Pulsar OS Finder Portal Backend
PartOf=graphical-session.target

[Service]
Type=dbus
BusName=org.freedesktop.impl.portal.desktop.finder
ExecStart=/usr/lib/pulsar-finder-portal/pulsar-finder-portal
Restart=on-failure
EOF_SVC

# Icons across standard resolutions
for sz in 16x16 24x24 32x32 48x48 64x64 96x96 128x128 256x256 512x512; do
    if [ -f "$SCRIPT_DIR/data/icons/${sz}/finder.png" ]; then
        install -Dm644 "$SCRIPT_DIR/data/icons/${sz}/finder.png" \
            "$STAGE_DIR/usr/share/icons/hicolor/${sz}/apps/finder.png"
    fi
done

# Ensure icon in MacTahoe theme for Spotlight
mkdir -p "$STAGE_DIR/usr/share/icons/MacTahoe-blue/apps/scalable"
if [ -f "$SCRIPT_DIR/data/icons/512x512/finder.png" ]; then
    install -Dm644 "$SCRIPT_DIR/data/icons/512x512/finder.png" \
        "$STAGE_DIR/usr/share/icons/MacTahoe-blue/apps/scalable/finder.png"
fi


echo "✅ finder prepared in staging."
