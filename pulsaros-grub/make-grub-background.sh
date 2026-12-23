#!/bin/bash
# ==============================================================================
# Genera el fondo de GRUB de Pulsar OS a partir del wallpaper por defecto.
# Reproducible: ./make-grub-background.sh   (necesita ImageMagick)
#
#   origen : ../pulsaros-essential/usr/share/backgrounds/pulsar-os-default.jpeg
#   salida : usr/share/pulsaros-grub/background.jpg  (1920x1080, desenfocado)
#
# GRUB no puede desenfocar en tiempo de arranque, así que el blur se hornea
# en la imagen. Se recorta a 16:9 (cover), se desenfoca y se oscurece un poco
# para que el menú sea legible.
# ==============================================================================
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
SRC="${1:-$HERE/../pulsaros-essential/usr/share/backgrounds/pulsar-os-default.jpeg}"
OUT="${2:-$HERE/usr/share/pulsaros-grub/background.jpg}"
IM=magick; command -v magick >/dev/null 2>&1 || IM=convert
mkdir -p "$(dirname "$OUT")"
# Reducir primero (más rápido y blur más suave), luego recortar y desenfocar.
$IM "$SRC" -resize 1920x1080^ -gravity center -extent 1920x1080 \
    -blur 0x18 -brightness-contrast -14x-4 \
    -strip -sampling-factor 4:2:0 -interlace none -quality 88 "$OUT"
echo "OK: $OUT ($(stat -c %s "$OUT") bytes)"
