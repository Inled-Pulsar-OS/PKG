#!/bin/bash
# Pulsar OS - Files package asset preparer: builds the app against the installed pulsar-uikit.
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
# Nautilus; /etc/xdg is read first, so this keeps archives in File Roller and folders in Files.
if [ -f "$SCRIPT_DIR/portal/gnome-mimeapps.list" ]; then
    install -Dm644 "$SCRIPT_DIR/portal/gnome-mimeapps.list" \
        "$STAGE_DIR/etc/xdg/gnome-mimeapps.list"
fi

# XDG Desktop Portal backend
if [ -f "$SCRIPT_DIR/portal/pulsar-files-portal" ]; then
    install -Dm755 "$SCRIPT_DIR/portal/pulsar-files-portal" \
        "$STAGE_DIR/usr/lib/pulsar-files-portal/pulsar-files-portal"
    # org.freedesktop.FileManager1 ("Show in folder" from Kdenlive, file-roller, browsers...) handled by Files
    install -Dm755 "$SCRIPT_DIR/portal/pulsar-filemanager1" \
        "$STAGE_DIR/usr/lib/pulsar-files-portal/pulsar-filemanager1"
    install -Dm644 "$SCRIPT_DIR/portal/org.freedesktop.FileManager1.service" \
        "$STAGE_DIR/usr/share/dbus-1/services/org.freedesktop.FileManager1.service"
    install -Dm644 "$SCRIPT_DIR/portal/org.freedesktop.impl.portal.desktop.pulsar-files.service" \
        "$STAGE_DIR/usr/share/dbus-1/services/org.freedesktop.impl.portal.desktop.pulsar-files.service"
    install -Dm644 "$SCRIPT_DIR/portal/pulsar-files.portal" \
        "$STAGE_DIR/usr/share/xdg-desktop-portal/portals/pulsar-files.portal"
    mkdir -p "$STAGE_DIR/etc/xdg/xdg-desktop-portal"
    install -Dm644 "$SCRIPT_DIR/portal/portals.conf" \
        "$STAGE_DIR/etc/xdg/xdg-desktop-portal/portals.conf"
    cat << "CONF" > "$STAGE_DIR/etc/xdg/xdg-desktop-portal/gnome-portals.conf"
[preferred]
org.freedesktop.impl.portal.FileChooser=pulsar-files;gnome;gtk;
default=gnome;gtk;
org.freedesktop.impl.portal.Secret=oo7-portal;gnome-keyring;
CONF
    mkdir -p "$STAGE_DIR/usr/share/xdg-desktop-portal"
    install -Dm644 "$SCRIPT_DIR/portal/portals.conf" \
        "$STAGE_DIR/usr/share/xdg-desktop-portal/pulsar-portals.conf"
    # /usr/share/xdg-desktop-portal/gnome-portals.conf belongs to gnome-session: only
    # the /etc copy (higher priority) is shipped, so upgrades have no file conflict.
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
cat << "EOF_SVC" > "$STAGE_DIR/usr/lib/systemd/user/pulsar-files-portal.service"
[Unit]
Description=Pulsar OS Files Portal Backend
PartOf=graphical-session.target

[Service]
Type=dbus
BusName=org.freedesktop.impl.portal.desktop.pulsar-files
ExecStart=/usr/lib/pulsar-files-portal/pulsar-files-portal
Restart=on-failure
EOF_SVC

# Icons across standard resolutions
for sz in 16x16 24x24 32x32 48x48 64x64 96x96 128x128 256x256 512x512; do
    if [ -f "$SCRIPT_DIR/data/icons/${sz}/pulsar-files.png" ]; then
        install -Dm644 "$SCRIPT_DIR/data/icons/${sz}/pulsar-files.png" \
            "$STAGE_DIR/usr/share/icons/hicolor/${sz}/apps/pulsar-files.png"
    fi
done

# Ensure icon in MacTahoe theme for Search Hub
mkdir -p "$STAGE_DIR/usr/share/icons/MacTahoe-blue/apps/scalable"
if [ -f "$SCRIPT_DIR/data/icons/512x512/pulsar-files.png" ]; then
    install -Dm644 "$SCRIPT_DIR/data/icons/512x512/pulsar-files.png" \
        "$STAGE_DIR/usr/share/icons/MacTahoe-blue/apps/scalable/pulsar-files.png"
fi


# Old command names keep working: `finder`/`files` -> pulsar-files (scripts, shortcuts and muscle memory).
ln -sf pulsar-files "$STAGE_DIR/usr/bin/finder"
ln -sf pulsar-files "$STAGE_DIR/usr/bin/files"

# One-shot per-user migration from the old names (settings dir, dock favourites, default-app entries).
install -Dm755 "$SCRIPT_DIR/portal/pulsar-files-migrate" "$STAGE_DIR/usr/lib/pulsar-files/pulsar-files-migrate"
install -Dm644 /dev/stdin "$STAGE_DIR/etc/xdg/autostart/pulsar-files-migrate.desktop" << "EOF_AUTOSTART"
[Desktop Entry]
Type=Application
Name=Files settings migration
Exec=/usr/lib/pulsar-files/pulsar-files-migrate
NoDisplay=true
X-GNOME-Autostart-Phase=Initialization
OnlyShowIn=GNOME;Pulsar;
EOF_AUTOSTART

echo "✅ pulsar-files prepared in staging."
