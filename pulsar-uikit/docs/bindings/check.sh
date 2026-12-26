#!/usr/bin/env bash
# Compiles and runs every example of the bindings docs against an installed (or build-tree) libuikit_c, each one in a
# private Xvfb + D-Bus session (tests/isolated-session.sh), and saves a screenshot per example.
#   docs/bindings/check.sh [outdir]          (default: ./build/bindings-check)
# Finding the library: an installed pulsar-uikit works as is. For a build tree set
#   UIKIT_C_LIB_DIR=<build>/src/capi   UIKIT_INCLUDE_DIR=<repo>/include   LD_LIBRARY_PATH=<build>/src/capi:<build>/src
# Needs: a C compiler, python3, cargo (optional: skipped when missing), Xvfb, dbus-run-session.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root="$(cd "$here/../.." && pwd)"
out="$(realpath -m "${1:-build/bindings-check}")"
session="$root/tests/isolated-session.sh"
mkdir -p "$out"
fail=0

run_example() { # name, command...
    local name="$1"; shift
    rm -f "$out/$name.png"
    if UIKIT_SCREENSHOT="$out/$name.png" UIKIT_SCREENSHOT_FRAMES=8 timeout 90 "$session" "$@" >"$out/$name.log" 2>&1 \
       && [ -s "$out/$name.png" ]; then echo "ok    $name"; else echo "FAIL  $name (see $out/$name.log)"; fail=1; fi
}

# ---- the code in the pages is the code that runs ------------------------------------------------------------------------------
python3 - "$here" "$root" <<'PY' || fail=1
import re, sys, pathlib
here, root = map(pathlib.Path, sys.argv[1:3])
bad = 0
for page in sorted(here.glob("*.md")):
    text = page.read_text()
    for m in re.finditer(r"<!-- example: (\S+) -->\n```\w*\n(.*?)\n```", text, re.S):
        want = (root / m.group(1)).read_text().rstrip("\n")
        if m.group(2) != want:
            print(f"FAIL  {page.name}: block for {m.group(1)} differs from the file"); bad = 1
print("ok    page examples match the files" if not bad else "")
sys.exit(bad)
PY

# ---- C ---------------------------------------------------------------------------------------------------------------
cflags=(); libs=()
if [ -n "${UIKIT_C_LIB_DIR:-}" ]; then
    cflags=(-I"${UIKIT_INCLUDE_DIR:-$root/include}"); libs=(-L"$UIKIT_C_LIB_DIR" -luikit_c)
else
    read -r -a cflags <<<"$(pkg-config --cflags uikit-c)"; read -r -a libs <<<"$(pkg-config --libs uikit-c)"
fi
for src in "$here"/examples/*.c; do
    name="$(basename "$src" .c)"
    cc -std=c99 -Wall -Wextra -Wpedantic -Werror "${cflags[@]}" "$src" -o "$out/c-$name" "${libs[@]}"
    run_example "c-$name" "$out/c-$name"
done

# ---- Python (the examples in bindings/python/examples; nothing to compile) ------------------------------------------------
for src in hello counter form list; do
    run_example "python-$src" env PYTHONPATH="$root/bindings/python" python3 "$root/bindings/python/examples/$src.py"
done

# ---- Rust --------------------------------------------------------------------------------------------------------------------
if command -v cargo >/dev/null; then
    export CARGO_TARGET_DIR="${CARGO_TARGET_DIR:-$out/cargo-target}"
    ( cd "$root/bindings/rust" && cargo build --offline --examples -q )
    for src in hello counter form; do
        run_example "rust-$src" "$CARGO_TARGET_DIR/debug/examples/$src"
    done
else
    echo "skip  rust (cargo not found)"
fi
exit $fail
