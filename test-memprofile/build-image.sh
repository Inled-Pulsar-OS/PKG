#!/bin/bash
# Builds a clean Arch test VM image (root.img + initramfs.img + vmlinuz) in $OUT
# using docker (archlinux:latest) and the HOST kernel modules (read-only).
# Installs the real files of ../pulsaros-essential and runs the real
# "Memory/fluidity stack" block of the PKGBUILD .install. Nothing touches the host.
# Usage: build-image.sh <outdir>
set -euo pipefail
OUT="$(realpath -m "${1:?outdir}")"; mkdir -p "$OUT"
HERE="$(cd "$(dirname "$0")" && pwd)"; PKG="$(cd "$HERE/.." && pwd)"
KVER="$(uname -r)"
cp "/usr/lib/modules/$KVER/vmlinuz" "$OUT/vmlinuz"
docker run --rm \
  -v "$OUT":/out -v "$PKG/pulsaros-essential":/src:ro -v "$HERE":/test:ro \
  -v "$PKG/arch/pkgbuilds/pulsaros-essential/pulsaros-essential.install":/inst/pe.install:ro \
  -v "/usr/lib/modules/$KVER":"/usr/lib/modules/$KVER":ro \
  -e KVER="$KVER" archlinux:latest bash -euxc '
pacman -Syu --noconfirm --needed zram-generator power-profiles-daemon stress-ng python kmod util-linux mkinitcpio e2fsprogs dbus-broker sudo
# --- the real package files (only the payload this change adds/edits)
cp -a /src/usr/lib/systemd/. /usr/lib/systemd/
cp -a /src/usr/lib/sysctl.d/. /usr/lib/sysctl.d/
cp -a /src/usr/lib/tmpfiles.d/. /usr/lib/tmpfiles.d/
cp -a /src/usr/bin/pulsaros-optimizer /usr/bin/ && cp /src/etc/systemd/system/pulsaros-optimizer.service /etc/systemd/system/
# --- test user with linger (user manager without a desktop)
useradd -m testuser; mkdir -p /var/lib/systemd/linger; touch /var/lib/systemd/linger/testuser
# --- run the real install-script block that enables oomd/ppd/tmpfiles
awk "/Memory\\/fluidity stack/{f=1} f&&/systemctl start power-profiles-daemon/{print; exit} f{print}" /inst/pe.install > /tmp/block.sh
echo "=== block from .install ==="; cat /tmp/block.sh
# systemctl enable works offline in a chroot-like container; start/tmpfiles fail harmlessly (|| true)
bash /tmp/block.sh || true
# --- in-VM test runner, started once at boot
install -m755 /test/vm-inside.sh /usr/local/bin/vm-inside.sh
cat > /etc/systemd/system/vmtest.service <<UNIT
[Unit]
Description=memprofile VM test
After=multi-user.target systemd-user-sessions.service systemd-oomd.service systemd-zram-setup@zram0.service
Wants=multi-user.target
[Service]
Type=oneshot
ExecStart=/usr/local/bin/vm-inside.sh
StandardOutput=tty
StandardError=tty
TTYPath=/dev/ttyS0
[Install]
WantedBy=multi-user.target
UNIT
systemctl enable vmtest.service; systemctl mask console-getty.service serial-getty@ttyS0.service getty@tty1.service
systemctl disable systemd-networkd systemd-resolved 2>/dev/null || true
echo "root:root" | chpasswd
# --- initramfs with virtio + ext4 (host modules, read-only)
cat > /tmp/mk.conf <<MK
MODULES=(virtio virtio_pci virtio_blk ext4)
BINARIES=()
FILES=()
HOOKS=(base udev)
MK
mkinitcpio -c /tmp/mk.conf -k "$KVER" -g /out/initramfs.img
# --- ext4 image of the container filesystem, with host modules copied in
mkdir -p /stage && tar -C / --exclude=./proc --exclude=./sys --exclude=./dev --exclude=./out --exclude=./stage --exclude=./src --exclude=./test --exclude=./inst --exclude=./usr/lib/modules/* -cf - . | tar -C /stage -xf -
mkdir -p /stage/{proc,sys,dev,run,tmp} /stage/usr/lib/modules; cp -a "/usr/lib/modules/$KVER" /stage/usr/lib/modules/
chmod 644 /out/initramfs.img; rm -f /stage/etc/machine-id /stage/.dockerenv /stage/run/.containerenv; systemd-firstboot --root=/stage --force --timezone=UTC --locale=C.UTF-8 --root-password=root --setup-machine-id; rm -f /out/root.img; truncate -s 3G /out/root.img; mke2fs -q -t ext4 -d /stage -L root /out/root.img; chmod 644 /out/root.img
'
ls -la "$OUT"
