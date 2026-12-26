#!/bin/bash
# ==============================================================================
# Pulsar OS - Essential Package Asset Preparer
# ==============================================================================
# Descarga y compila Fildem HUD, descarga el fondo de pantalla oficial
# y estructura las reglas de sudoers y polkit sin clave.
# ==============================================================================

set -e

STAGE_DIR="$(realpath -m "$1")"
TEMP_BUILD="/tmp/pulsaros-essential-build"
FILDEM_REPO="https://github.com/InledGroup/Fildem"
SRC_BG_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/usr/share/backgrounds"

# ==============================================================================
# REGLAS DE SEGURIDAD (sudo y polkit sin password para entorno live)
# ==============================================================================

echo "🔐 Estructurando reglas de Sudoers y Polkit sin password para usuario live..."
mkdir -p "$STAGE_DIR/etc/sudoers.d"
echo "live ALL=(ALL) NOPASSWD:ALL" > "$STAGE_DIR/etc/sudoers.d/live"

mkdir -p "$STAGE_DIR/etc/polkit-1/rules.d"
cat <<EOF > "$STAGE_DIR/etc/polkit-1/rules.d/90-pulsaros-nopasswd.rules"
polkit.addRule(function(action, subject) {
    if (action.id == "org.freedesktop.policykit.exec" &&
        (subject.isInGroup("wheel") || subject.isInGroup("sudo") || subject.user == "live")) {
        return polkit.Result.YES;
    }
});
EOF

# ==============================================================================
# CONFIGURACIÓN DE RED BÁSICA
# ==============================================================================
mkdir -p "$STAGE_DIR/etc/network"
cat <<EOF > "$STAGE_DIR/etc/network/interfaces"
auto lo
iface lo inet loopback
# Ethernet/Wi-Fi are managed by NetworkManager. A hard-coded "eth0" made networking.service fail on every
# machine whose NIC is not called eth0 (ens3, enp0s1...).
EOF

# ==============================================================================
# FONDO DE PANTALLA OFICIAL Y COLECCIÓN COMPLETA DE FONDOS APPLE MACOS
# ==============================================================================
echo "📥 Preparando fondos de pantalla oficiales de Pulsar OS..."
mkdir -p "$STAGE_DIR/usr/share/backgrounds/macos" "$STAGE_DIR/usr/share/gnome-background-properties"
chmod 1777 "$STAGE_DIR/usr/share/backgrounds/macos" 2>/dev/null || true

# Los fondos de macOS (Apple Inc.) NO se preinstalan por motivos de copyright;
# se descargan bajo demanda desde https://github.com/InledLabs/pulsaros-wallpapers.
rm -rf "$STAGE_DIR/usr/share/backgrounds/macos"/* 2>/dev/null || true
rm -f "$STAGE_DIR/usr/share/gnome-background-properties/pulsar-macos-wallpapers.xml" 2>/dev/null || true

for bg in pulsar-os-default.jpeg pulsar-os-default-blurred.jpeg; do
    # The copy tracked in this repo wins over whatever is installed on the build host.
    if [ -f "$SRC_BG_DIR/$bg" ]; then
        cp -f "$SRC_BG_DIR/$bg" "$STAGE_DIR/usr/share/backgrounds/"
    elif [ -f "/usr/share/backgrounds/$bg" ]; then
        cp -n "/usr/share/backgrounds/$bg" "$STAGE_DIR/usr/share/backgrounds/"
    fi
done


# Solo incluimos los fondos propios de Pulsar OS en la preinstalación
if [ ! -f "$STAGE_DIR/usr/share/gnome-background-properties/pulsar-backgrounds.xml" ] && \
   [ -f "/usr/share/gnome-background-properties/pulsar-backgrounds.xml" ]; then
    cp -f "/usr/share/gnome-background-properties/pulsar-backgrounds.xml" "$STAGE_DIR/usr/share/gnome-background-properties/"
fi
if [ ! -f "$STAGE_DIR/usr/share/gnome-background-properties/pulsar-backgrounds.xml" ] && \
   [ -f "/usr/share/gnome-background-properties/pulsar-backgrounds.xml" ]; then
    cp -f "/usr/share/gnome-background-properties/pulsar-backgrounds.xml" "$STAGE_DIR/usr/share/gnome-background-properties/"
fi

# ==============================================================================
# SERVICIO DE COMPATIBILIDAD CON DOCKER Y CONTAINERD EN 9PFS (QEMU TEST)
# ==============================================================================
echo "🐳 Configurando servicio docker-9pfs-mount para compatibilidad en QEMU..."
mkdir -p "$STAGE_DIR/etc/systemd/system"
cat <<'EOF' > "$STAGE_DIR/etc/systemd/system/docker-9pfs-mount.service"
[Unit]
Description=Mount tmpfs on /var/lib/docker and /var/lib/containerd for 9pfs compatibility
DefaultDependencies=no
After=local-fs.target
Before=docker.service containerd.service

[Service]
Type=oneshot
ExecStart=/bin/bash -c 'if grep -q " 9p " /proc/mounts; then mkdir -p /var/lib/docker /var/lib/containerd && (mountpoint -q /var/lib/docker || mount -t tmpfs -o size=2G tmpfs /var/lib/docker) && (mountpoint -q /var/lib/containerd || mount -t tmpfs -o size=1G tmpfs /var/lib/containerd); fi'
RemainAfterExit=yes

[Install]
RequiredBy=docker.service containerd.service
WantedBy=multi-user.target
EOF

# Configurar asociaciones de aplicaciones predeterminadas en mimeapps.list
mkdir -p "$STAGE_DIR/etc/xdg"
cat <<EOF > "$STAGE_DIR/etc/xdg/mimeapps.list"
[Default Applications]
inode/directory=pulsar-files.desktop
x-scheme-handler/trash=pulsar-files.desktop
text/html=seafari.desktop
x-scheme-handler/http=seafari.desktop
x-scheme-handler/https=seafari.desktop
x-scheme-handler/about=seafari.desktop
x-scheme-handler/unknown=seafari.desktop
video/mp4=video-player.desktop
video/x-matroska=video-player.desktop
video/webm=video-player.desktop
video/quicktime=video-player.desktop
video/x-msvideo=video-player.desktop
application/vnd.debian.binary-package=es.inled.AppInstall.desktop
application/x-debian-package=es.inled.AppInstall.desktop
application/x-zstd=es.inled.AppInstall.desktop
application/x-ms-dos-executable=pulsar-windows.desktop
application/x-msdownload=pulsar-windows.desktop
application/exe=pulsar-windows.desktop
application/x-exe=pulsar-windows.desktop
application/x-msi=pulsar-windows.desktop
application/vnd.microsoft.portable-executable=pulsar-windows.desktop
EOF

# NOTE: /etc/modprobe.d/pulsaros-nvidia-hibernate.conf belongs to pulsaros-global-menu and
# /etc/systemd/sleep.conf.d/pulsaros-hibernate.conf to pulsaros-hibernate. Shipping them here too made dpkg
# refuse to upgrade this package ("trying to overwrite ... which is also in package") and pacman abort.

# ==============================================================================
# pulsar-goa-login: se COMPILA contra las libs de la distro destino (src/pulsar-goa-login.c).
# El binario precompilado de usr/bin esta enlazado contra Arch (libjpeg.so.8, libicuuc.so.78...) y
# no arranca en Debian. Si no hay cabeceras de goa-backend se deja el binario precompilado.
# ==============================================================================
GOA_SRC="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/src/pulsar-goa-login.c"
if [ -f "$GOA_SRC" ] && command -v pkg-config >/dev/null 2>&1 && pkg-config --exists goa-backend-1.0 gtk4; then
    echo "🔧 Compilando pulsar-goa-login contra las librerias del sistema..."
    mkdir -p "$STAGE_DIR/usr/bin"
    # shellcheck disable=SC2046
    gcc -O2 -Wall -o "$STAGE_DIR/usr/bin/pulsar-goa-login" "$GOA_SRC" $(pkg-config --cflags --libs goa-backend-1.0 gtk4)
    chmod 755 "$STAGE_DIR/usr/bin/pulsar-goa-login"
elif [ "${PULSAR_REQUIRE_GOA_BUILD:-0}" = 1 ]; then
    echo "ERROR: faltan libgoa-backend-1.0-dev/libgtk-4-dev para compilar pulsar-goa-login" >&2; exit 1
else
    echo "⚠️  Sin cabeceras goa-backend: se usa el binario precompilado de pulsar-goa-login"
fi

# Limpieza
rm -rf "$TEMP_BUILD"
echo "✅ Configuración de Pulsar OS Essential preparada en staging."
