#!/bin/bash
# Builds a fake machine for the Applications folder tests and screenshots under $1:
#   home/                  fake $HOME with a user launcher and two macOS bundles (XML and binary Info.plist, real .icns)
#   share/                 fake /usr/share with desktop entries; share/flatpak/exports/... a Flatpak launcher
#   mac/Sys.app            a bundle in the fake /Applications
#   bin/                   FAKE pacman, pkexec, flatpak, gsettings: they only log to $1/calls.log and never touch the host
set -euo pipefail
F="$(realpath -m "${1:?usage: make_apps_fixture.sh <dir>}")"
rm -rf "$F"
mkdir -p "$F"/{home/.local/share/applications,home/Applications,share/applications,share/flatpak/exports/share/applications,mac,bin,state}
: > "$F/calls.log"
python3 -I - "$F" <<'PY'
import sys, os, struct, plistlib
from PIL import Image, ImageDraw
F = sys.argv[1]
def png(path, size, color):
    im = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle((size*0.06, size*0.06, size*0.94, size*0.94), radius=size*0.22, fill=color)
    d.ellipse((size*0.3, size*0.3, size*0.7, size*0.7), fill=(255, 255, 255, 230))
    im.save(path)
def icns(path, color):
    chunks = b""
    for typ, size in ((b"ic07", 128), (b"ic08", 256), (b"ic09", 512)):
        tmp = path + ".tmp.png"
        png(tmp, size, color)
        data = open(tmp, "rb").read(); os.remove(tmp)
        chunks += typ + struct.pack(">I", len(data) + 8) + data
    open(path, "wb").write(b"icns" + struct.pack(">I", len(chunks) + 8) + chunks)
def bundle(root, name, info, color, fmt):
    app = os.path.join(root, name + ".app")
    os.makedirs(app + "/Contents/Resources")
    with open(app + "/Contents/Info.plist", "wb") as f:
        plistlib.dump(info, f, fmt=fmt)
    icns(app + "/Contents/Resources/" + info["CFBundleIconFile"] + ".icns", color)
    open(app + "/Contents/MacOS-stub", "wb").write(b"\0" * 300000)
bundle(F + "/home/Applications", "CotEditor", {"CFBundleName": "CotEditor", "CFBundleDisplayName": "Cot Editor & Co", "CFBundleIconFile": "AppIcon",
       "CFBundleShortVersionString": "4.8.1", "CFBundleIdentifier": "com.coteditor.CotEditor", "CFBundleVersion": "500"}, (231, 76, 60, 255), plistlib.FMT_XML)
bundle(F + "/home/Applications", "Ünicode Tool", {"CFBundleName": "Ünicode Tool ✓", "CFBundleIconFile": "icon.icns",
       "CFBundleShortVersionString": "1.2", "CFBundleIdentifier": "org.example.uni"}, (52, 152, 219, 255), plistlib.FMT_BINARY)
bundle(F + "/mac", "Sys", {"CFBundleName": "Sys Utility", "CFBundleIconFile": "AppIcon", "CFBundleShortVersionString": "9.0"}, (46, 204, 113, 255), plistlib.FMT_XML)
for n, c in (("pulsar-files", (80, 140, 255, 255)), ("firefox", (255, 140, 0, 255)), ("gedit", (120, 90, 200, 255)), ("mytool", (90, 90, 90, 255)), ("flatapp", (200, 60, 150, 255)),
             ("pulsaros-theme-app", (30, 30, 30, 255)), ("gnome-shell-ext", (10, 120, 120, 255)), ("player", (220, 40, 40, 255))):
    for sz in (64, 128):
        d = f"{F}/share/icons/hicolor/{sz}x{sz}/apps"
        os.makedirs(d, exist_ok=True)
        png(f"{d}/{n}.png", sz, c)
PY
desk() { # file name icon extra...
  local f="$1" n="$2" i="$3"; shift 3
  { echo "[Desktop Entry]"; echo "Type=Application"; echo "Name=$n"; echo "Icon=$i"; echo "Exec=true"; echo "Comment=$n comment"; for l in "$@"; do echo "$l"; done; } > "$f"
}
desk "$F/share/applications/firefox.desktop" "Firefox" firefox "Name[es]=Firefox web"
desk "$F/share/applications/gedit.desktop" "Text Editor" gedit "Name[es]=Editor de texto"
desk "$F/share/applications/pulsar-files.desktop" "Files" pulsar-files
desk "$F/share/applications/pulsaros-theme-app.desktop" "Pulsar Theme" pulsaros-theme-app
desk "$F/share/applications/gnome-shell-ext.desktop" "Shell Extensions" gnome-shell-ext
desk "$F/share/applications/player.desktop" "Player" player
desk "$F/share/applications/hidden.desktop" "Hidden" firefox "NoDisplay=true"
desk "$F/share/applications/orphan.desktop" "Orphan" firefox
desk "$F/share/flatpak/exports/share/applications/org.test.Flat.desktop" "Flat App" flatapp
desk "$F/home/.local/share/applications/mytool.desktop" "My Tool" mytool
# --- fake programs: log, never act ---
cat > "$F/bin/pacman" <<'SH'
#!/bin/bash
D="$(dirname "$0")/.."; echo "pacman $*" >> "$D/calls.log"
own() { case "$(basename "$1")" in firefox.desktop) echo firefox;; gedit.desktop) echo gedit;; pulsar-files.desktop) echo pulsar-files;; pulsaros-theme-app.desktop) echo pulsaros-theme;; gnome-shell-ext.desktop) echo gnome-shell-extensions;; player.desktop) echo video-player;; *) return 1;; esac; }
case "$1" in
 -Qo) shift; rc=0; for p in "$@"; do if n=$(own "$p"); then echo "$p is owned by $n 1.2.3-1"; else echo "error: No package owns $p"; rc=1; fi; done; exit $rc;;
 -Qi) shift; for n in "$@"; do printf 'Name            : %s\nVersion         : 1.2.3-1\nInstalled Size  : 12.50 MiB\nInstall Date    : Mon 01 Jan 2024 10:00:00 AM UTC\n\n' "$n"; done;;
 -Qlq) printf '/usr/\n/usr/bin/%s\n/usr/share/applications/%s.desktop\n' "$2" "$2";;
 -Rnsp) echo "$4"; [ "$4" = gedit ] && echo gtksourceview;;
 -Rns) echo "UNINSTALLED $*" >> "$D/calls.log";;
 *) exit 1;;
esac
SH
cat > "$F/bin/pkexec" <<'SH'
#!/bin/bash
D="$(dirname "$0")/.."; echo "pkexec $*" >> "$D/calls.log"; cmd="$1"; shift; exec "$D/bin/$cmd" "$@"
SH
cat > "$F/bin/flatpak" <<'SH'
#!/bin/bash
D="$(dirname "$0")/.."; echo "flatpak $*" >> "$D/calls.log"
case "$1" in list) printf 'org.test.Flat\t2.0\t33.5 MB\n';; uninstall) echo "UNINSTALLED $*" >> "$D/calls.log";; esac
SH
cat > "$F/bin/gsettings" <<'SH'
#!/bin/bash
D="$(dirname "$0")/.."; echo "gsettings $*" >> "$D/calls.log"
case "$1" in get) cat "$D/state/favorites" 2>/dev/null || echo "['pulsar-files.desktop', 'firefox.desktop']";; set) echo "$4" > "$D/state/favorites";; esac
SH
chmod +x "$F"/bin/*
echo "fixture ready: $F"
