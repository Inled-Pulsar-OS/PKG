# Writing a Files preview/viewer plugin

The formal rules are in [files-plugins.md](../../docs/files-plugins.md). This page is the friendly version: how to build a plugin
in about an hour, and what the sandbox will do to your program.

## The idea

A plugin is a **small program of yours** (any language) plus a **manifest** (a JSON file). Files starts your program when the
user opens a file your plugin handles, sends it requests as one JSON object per line on stdin, and reads one JSON reply per line
on stdout. Your program never draws anything: it answers with **pixels in a file**, **word boxes** and small JSON. Files draws,
scrolls, zooms and selects. So the same plugin works in the small preview and in the maximized viewer window.

Why a separate program? Parsing files is where programs get hacked. Your helper runs in a sandbox and cannot reach the network or
write outside its scratch folder, so a booby-trapped file cannot do much.

## Step 1: the manifest

Save as `/usr/share/pulsar-files/plugins/com.example.demo.plugin.json` (or, for testing, under `~/.local/share/pulsar-files/plugins/`, with the helper in `~/.local/lib/pulsar-files/plugins/<id>/`):

```json
{
  "api": 1,
  "id": "com.example.demo",
  "name": "Demo documents",
  "version": "1.0.0",
  "mime": ["application/x-demo"],
  "extensions": ["demo"],
  "capabilities": ["preview", "viewer", "text"],
  "provider": { "type": "helper", "exec": "libexec/demo-helper" },
  "limits": { "timeout_ms": 8000, "memory_mb": 512, "cpu_s": 20 }
}
```

Files clamps the limits to its own maximum. A manifest with an unknown capability, a helper that is not under
`/usr/lib/pulsar-files/plugins/<id>/` (`exec` is relative to it) or a bad id is ignored, and `pulsar-files --list-plugins` says why.

Capabilities: `preview` (small view), `viewer` (window), `edit` (can save), `text` (gives word boxes), `ocr` (Files may
run text recognition on your pixels), `print` (can export a PDF).

## Step 2: the helper

```python
#!/usr/bin/python3
import json, os, sys

scratch = os.environ["PULSAR_FILES_SCRATCH"]   # the only place you may write
for line in sys.stdin:
    req = json.loads(line)
    if req["op"] == "open":
        out = {"ok": True, "pages": 1, "page_sizes": [[612, 792]]}
    elif req["op"] == "render":
        w, h = 612, 792
        path = os.path.join(scratch, "page0.rgba")
        with open(path, "wb") as f:                      # "PFRG" raw pixel file
            f.write(b"PFRG" + w.to_bytes(4, "little") + h.to_bytes(4, "little") + bytes([255] * (w * h * 4)))
        out = {"ok": True, "file": path, "format": "rgba", "width": w, "height": h}
    elif req["op"] == "close":
        print(json.dumps({"ok": True, "id": req["id"]}), flush=True); break
    else:
        out = {"ok": False, "error": "unsupported"}
    out["id"] = req["id"]                                # always echo the id
    print(json.dumps(out), flush=True)
```

Operations: `open`, `render`, `text`, `save`, `export-pdf`, `export-png`, `close`. The field tables are in the spec.

## What the sandbox does to you

* `socket()` fails: no network, ever.
* You may write only in `$PULSAR_FILES_SCRATCH`; everywhere else is read-only or hidden.
* Memory, CPU time and file size are limited; you are killed after the timeout. Files shows "The viewer stopped working" and
  keeps the user's file untouched.
* Your environment is clean (no HOME secrets, no D-Bus).
* Do not rely on child processes that need the network, or on writing caches. Print errors as `{"ok":false,"error":"..."}`
  with text a normal person understands; it is shown to the user.

## Test it without risking your session

Run Files only inside its own display and bus, never on your real session:

```sh
env -u WAYLAND_DISPLAY -u DISPLAY -u DBUS_SESSION_BUS_ADDRESS \
  xvfb-run -a dbus-run-session -- pulsar-files --viewer some.demo
```

`pulsar-files/tests/run-viewer-headless.sh <build> <out> <file> <steps> <name>` does that and saves a screenshot.
`tests/session_test.cpp` and `tests/plugin_test.cpp` show how to drive a helper from C++; `tests/*_helper_test.py` talk to a helper
directly over stdin.

## Packaging

Put the helper in `/usr/lib/pulsar-files/plugins/<id>/libexec/`, the manifest in `/usr/share/pulsar-files/plugins/`. Declare
the runtime your helper needs as normal package dependencies. Do not write to Files' directories at run time.
