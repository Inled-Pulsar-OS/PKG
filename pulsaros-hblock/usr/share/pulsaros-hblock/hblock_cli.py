#!/usr/bin/env python3
"""
Pulsar HBlock - command line
----------------------------
The machine-readable face of the hblock backend. Settings (Privacy & Security > Ad Blocker) talks to it; you can
too. Everything is JSON on stdout and uses codes, never prose: the panel turns the codes into text.

  pulsaros-hblock overview             protection state, counts, per-list totals, history
  pulsaros-hblock config               lists (with their last status), allow and deny exceptions
  pulsaros-hblock status               just "is it on"
  pulsaros-hblock check DOMAIN         is DOMAIN blocked right now, and by which list
  pulsaros-hblock preview URL          download a list as the user and say what hblock would get out of it
  pulsaros-hblock action enable|disable|update
  pulsaros-hblock action apply --file CONFIG.json
                                       privileged (polkit asks): CONFIG.json = {"lists":[...],"allow":[],"deny":[]}
  pulsaros-hblock                      opens Settings on the Ad Blocker panel
"""
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.realpath(__file__)))

import hblock_core as core  # noqa: E402


def out(obj, code=0):
    sys.stdout.write(json.dumps(obj) + "\n")
    sys.stdout.flush()
    sys.exit(code)


def main(argv):
    if not argv:
        for settings in ("/usr/bin/system-settings", "/usr/bin/gnome-control-center"):
            if os.path.exists(settings):
                os.execv(settings, [settings, "--panel", "adblock"])
        sys.stderr.write(__doc__)
        return 2
    cmd, rest = argv[0], argv[1:]
    if cmd == "overview":
        out(core.get_overview())
    if cmd == "config":
        out(core.get_config())
    if cmd == "status":
        out(core.get_status())
    if cmd == "check" and rest:
        out(core.check_domain(rest[0]))
    if cmd == "preview" and rest:
        out(core.preview_list(rest[0]))
    if cmd == "action" and rest and rest[0] in ("enable", "disable", "update", "apply"):
        payload = None
        if rest[0] == "apply":
            if len(rest) < 3 or rest[1] != "--file":
                out({"ok": False, "code": "usage", "data": {}}, 2)
            try:
                with open(rest[2], encoding="utf-8") as f:
                    payload = json.load(f)
            except (OSError, ValueError):
                out({"ok": False, "code": "config_invalid", "data": {}}, 1)
        result = core.run_action(rest[0], payload)
        out(result, 0 if result.get("ok") else 1)
    sys.stderr.write(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
