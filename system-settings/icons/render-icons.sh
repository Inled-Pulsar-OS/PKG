#!/bin/bash
# Regenerates icons/<name>.png (white glyph, trimmed to a square, 64 px) from icons/svg/<name>.svg.
# Needs rsvg-convert and ImageMagick. The PNGs are what the app ships and draws on its coloured tiles.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")"
tmp="$(mktemp -d)"; trap 'rm -rf "$tmp"' EXIT
for svg in svg/*.svg; do
    name="$(basename "$svg" .svg)"
    # symbolic icons are drawn in a dark colour (or currentColor): make them white
    sed -E 's/fill="#[0-9a-fA-F]{3,6}"/fill="#ffffff"/g; s/fill="currentColor"/fill="#ffffff"/g; s/class="ColorScheme-Text"//g; s/<svg /<svg fill="#ffffff" /' "$svg" > "$tmp/$name.svg"
    rsvg-convert -w 512 -h 512 -b none "$tmp/$name.svg" -o "$tmp/$name-big.png"
    magick "$tmp/$name-big.png" -background none -trim +repage -gravity center -extent "%[fx:max(w,h)]x%[fx:max(w,h)]" \
        -resize 64x64 -strip "$name.png"
done
