#!/bin/bash
# The viewer window end to end, headless and isolated (own Xvfb, own D-Bus, fake HOME): open a PDF that has highlights,
# select one, remove it, undo, redo, save, and check with qpdf that the saved file really lost that annotation.
# usage: viewer_flow_test.sh <build-dir> <fixture.pdf with 3 highlights>   (exit 77 = skipped: no xvfb-run)
set -uo pipefail
B="$(realpath "$1")"; SRC="$(realpath "$2")"
command -v xvfb-run >/dev/null || { echo "skip: no xvfb-run"; exit 77; }
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
mkdir -p "$T/home" "$T/run"; chmod 700 "$T/run"; cp "$SRC" "$T/doc.pdf"
count() { qpdf --json=2 "$1" | python3 -c 'import json,sys; j=json.load(sys.stdin); print(sum(1 for v in j["qpdf"][1].values() if isinstance(v,dict) and "\"/Subtype\": \"/Highlight\"" in json.dumps(v.get("value",""))))'; }
before=$(count "$T/doc.pdf")
export XDG_RUNTIME_DIR="$T/run" HOME="$T/home" XDG_CONFIG_HOME="$T/home/.config" XDG_CACHE_HOME="$T/home/.cache" XDG_DATA_HOME="$T/home/.local/share"
export GIO_USE_VOLUME_MONITOR=unix UIKIT_APPEARANCE=light LANG=en_US.UTF-8 UIKIT_RENDERER=gl SDL_VIDEODRIVER=x11 PULSAR_FILES_LIBEXEC="$B"
export FILES_VIEWER_DEMO="wait:1,state,hlpick:1:1,hlremove,state,undo,state,redo,state,save,wait:2,state,quit"
timeout 60 env -u WAYLAND_DISPLAY -u DISPLAY -u DBUS_SESSION_BUS_ADDRESS -u SSH_AUTH_SOCK \
  xvfb-run -a -s "-screen 0 1280x800x24" dbus-run-session -- "$B/pulsar-files" --viewer "$T/doc.pdf" 2>"$T/log" >/dev/null
fail=0
ok() { if eval "$2"; then echo "ok:   $1"; else echo "FAIL: $1"; fail=1; fi; }
mapfile -t S < <(grep FILES_VIEWER_STATE "$T/log")
ok "five state lines" '[ ${#S[@]} -eq 5 ]'
ok "opened with 3 highlights from the file" '[[ "${S[0]}" == *"file=3 removed=0"* ]]'
ok "removing one: removed=1, undoable, dirty" '[[ "${S[1]}" == *"removed=1 undo=1 redo=0"* && "${S[1]}" == *"dirty=1"* ]]'
ok "undo brings it back (redo=1)" '[[ "${S[2]}" == *"removed=0 undo=0 redo=1"* ]]'
ok "redo removes it again" '[[ "${S[3]}" == *"removed=1 undo=1 redo=0"* ]]'
ok "after saving the view reloads clean (2 in the file)" '[[ "${S[4]}" == *"file=2 removed=0 undo=0"* ]]'
ok "the PDF on disk had $before highlights and now has $((before-1))" '[ "$(count "$T/doc.pdf")" -eq $((before-1)) ]'
ok "qpdf --check passes" 'qpdf --check "$T/doc.pdf" >/dev/null 2>&1'
exit $fail
