#!/usr/bin/env bash
# Renders every page of the UIKit Gallery headless and saves PNGs (or, with --smoke, only checks that every page
# opens and renders without errors).
#
#   tools/gallery-screenshots.sh [options]
#     --binary PATH   uikit-gallery to run (default: $UIKIT_GALLERY, else build it with cmake in a temp directory)
#     --out DIR       where the PNGs go (default: docs/images/components)
#     --pages "a b"   only these page ids (default: all, from --list-pages)
#     --jobs N        parallel renders (default 4)
#     --smoke         render each page twice (window, bare/dark) into a temp dir and fail on any error or warning
#     --locale-dir D  catalogue directory for UIKIT_LOCALEDIR (default: next to the binary's build tree, if any)
#     --extra "args"  extra uikit-gallery arguments for every render, e.g. "--lang es" or "--accent purple"
#
# Output per page <id> (docs): <id>.png (light) and <id>-dark.png, page only. Plus gallery-light.png / gallery-dark.png,
# the whole window on the overview page, and gallery-<id>-light.png for a few full-window shots.
#
# Nothing touches your session: an Xvfb of its own, a private dbus session, an empty HOME, no inherited environment
# (so no DISPLAY / WAYLAND_DISPLAY), and GIO_USE_VOLUME_MONITOR=unix so GIO does not look at your disks.
set -euo pipefail

here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root="$(dirname "$here")"

if [ "${1:-}" = "--inner" ]; then
    # Runs inside the private dbus session. Args: binary out pages jobs smoke localedir display
    binary=$2 out=$3 pages=$4 jobs=$5 smoke=$6 localedir=$7 extra=$8
    mkdir -p "$out/logs"
    pids=()
    shot() { # name args...
        local name=$1; shift
        local png="$out/$name.png" log="$out/logs/$name.log"
        rm -f "$png"
        local rc=0

        UIKIT_LOCALEDIR="$localedir" timeout 90 "$binary" "$@" $extra --screenshot "$png" >"$log" 2>&1 || rc=$?
        # Lines produced by the sandboxed desktop services (portals, dbus, Mesa without a GPU) are not about uikit.
        local bad
        bad=$(grep -v -i -E 'xdg-desktop-portal|dbus-daemon|MESA|atk-bridge|Non-compatible display|connection to the bus|pipewire|^$' "$log" \
              | grep -i -E 'critical|fatal|assert|abort|segmentation|terminate called|runtime error|AddressSanitizer|uikit: failed|warning' || true)
        if [ "$rc" -ne 0 ] || [ ! -s "$png" ] || { [ "$smoke" = 1 ] && [ -n "$bad" ]; }; then
            echo "FAIL  $name (exit $rc, see $log)"
            [ -n "$bad" ] && echo "$bad" | head -3 | sed 's/^/        /'
            return 1
        fi
        echo "ok    $name"
    }
    run() { # name args...
        while [ "${#pids[@]}" -ge "$jobs" ]; do
            wait -n || true
            pids=("${pids[@]:1}")
        done
        shot "$@" & pids+=($!)
    }
    for id in $pages; do
        if [ "$smoke" = 1 ]; then
            run "$id" --page "$id" --appearance light
            run "$id-bare-dark" --page "$id" --appearance dark --bare
        else
            run "$id" --page "$id" --appearance light --bare
            run "$id-dark" --page "$id" --appearance dark --bare
        fi
    done
    if [ "$smoke" != 1 ]; then
        run gallery-light --page home --appearance light
        run gallery-dark --page home --appearance dark
        run gallery-button-light --page button --appearance light
        run gallery-materials-dark --page materials --appearance dark
    fi
    wait || true
    # Failures are counted from the FAIL lines by the caller (background jobs report through the pipe).
    exit 0
fi

binary="${UIKIT_GALLERY:-}"
out="$root/docs/images/components"
pages=""
jobs=4
smoke=0
localedir=""
extra=""
while [ $# -gt 0 ]; do
    case "$1" in
        --binary) binary=$2; shift 2 ;;
        --out) out=$2; shift 2 ;;
        --pages) pages=$2; shift 2 ;;
        --jobs) jobs=$2; shift 2 ;;
        --smoke) smoke=1; shift ;;
        --locale-dir) localedir=$2; shift 2 ;;
        --extra) extra=$2; shift 2 ;;
        -h|--help) sed -n '2,20p' "$0"; exit 0 ;;
        *) echo "unknown option $1" >&2; exit 2 ;;
    esac
done

for tool in Xvfb dbus-run-session; do
    command -v "$tool" >/dev/null || { echo "gallery-screenshots: $tool is required" >&2; exit 2; }
done

work="$(mktemp -d "${TMPDIR:-/tmp}/uikit-gallery-shots.XXXXXX")"
xvfb_pid=""
cleanup() {
    [ -n "$xvfb_pid" ] && kill "$xvfb_pid" 2>/dev/null || true
    rm -rf "$work"
}
trap cleanup EXIT

if [ -z "$binary" ]; then
    echo "Building uikit-gallery in $work/build ..."
    cmake -S "$root" -B "$work/build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DUIKIT_BUILD_TESTS=OFF >/dev/null
    cmake --build "$work/build" --target uikit-gallery >/dev/null
    binary="$work/build/applications/component_gallery/uikit-gallery"
    [ -n "$localedir" ] || localedir="$work/build/po/locale"
fi
binary="$(realpath "$binary")"
[ -x "$binary" ] || { echo "gallery-screenshots: $binary is not executable" >&2; exit 2; }
if [ -z "$localedir" ] && [ -d "$(dirname "$binary")/../../po/locale" ]; then
    localedir="$(realpath "$(dirname "$binary")/../../po/locale")"
fi
[ -n "$pages" ] || pages="$("$binary" --list-pages | cut -f1 | grep -v '^home$' | tr '\n' ' ')"

if [ "$smoke" = 1 ]; then out="$work/smoke"; fi
mkdir -p "$out" "$work/home" "$work/run" "$work/home/.config" "$work/home/.local/share"
chmod 700 "$work/run"
out="$(realpath "$out")"

# A display of our own, with room for tall pages. -displayfd picks a free display number.
exec 7>"$work/display"
Xvfb -screen 0 1920x1600x24 -nolisten tcp -displayfd 7 >"$work/xvfb.log" 2>&1 &
xvfb_pid=$!
for _ in $(seq 1 50); do [ -s "$work/display" ] && break; sleep 0.1; done
[ -s "$work/display" ] || { echo "gallery-screenshots: Xvfb did not start" >&2; cat "$work/xvfb.log" >&2; exit 1; }
display=":$(tr -d '\n' <"$work/display")"

log="$work/run.log"
env -i HOME="$work/home" XDG_RUNTIME_DIR="$work/run" XDG_CONFIG_HOME="$work/home/.config" \
    XDG_DATA_HOME="$work/home/.local/share" PATH=/usr/bin:/bin LANG=C.UTF-8 DISPLAY="$display" \
    SDL_VIDEO_DRIVER=x11 SDL_AUDIODRIVER=dummy GIO_USE_VOLUME_MONITOR=unix GSETTINGS_BACKEND=keyfile \
    dbus-run-session -- bash "${BASH_SOURCE[0]}" --inner "$binary" "$out" "$pages" "$jobs" "$smoke" "$localedir" "$extra" \
    2>&1 | grep -v -E 'xdg-desktop-portal|dbus-daemon|atk-bridge|^$' | tee "$log" || true

failures="$(grep -c '^FAIL' "$log" || true)"
total="$(grep -c -E '^(ok|FAIL)' "$log" || true)"
echo "$total renders, $failures failure(s)"
[ "$smoke" = 1 ] || echo "images in $out"
[ "$failures" = 0 ] && [ "$total" -gt 0 ]
