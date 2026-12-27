#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Pulsar OS Firewall - command line
---------------------------------
The machine-readable face of the firewall backend (UFW + the polkit helper). Settings (Privacy & Security >
Firewall) and the connection prompt talk to it; you can too. Output is JSON on stdout.

  pulsar-firewall status                      {installed, active, default_incoming, default_outgoing, rules[]}
  pulsar-firewall sockets                     applications listening on the network
  pulsar-firewall prefs                       {notify_on_new_ports, poll_interval_seconds}
  pulsar-firewall set-pref KEY true|false     change a preference
  pulsar-firewall act ACTION [ARGS...]        privileged helper (polkit): enable | disable | init-defaults |
                                              allow|deny|reject PORT PROTO [COMMENT] | delete PORT PROTO
  pulsar-firewall decide DECISION --port N --proto tcp|udp [--app NAME] [--binary PATH]
                                              remember the answer to a connection prompt
                                              (DECISION = allow | block | temporary); "allow" also opens the port
  pulsar-firewall                             opens Settings on the Firewall panel
"""
import argparse
import json
import os
import sys

os.environ.setdefault("PULSAR_FIREWALL_UNTRANSLATED", "1")
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import core  # noqa: E402


def out(obj, code=0):
    sys.stdout.write(json.dumps(obj) + "\n")
    sys.stdout.flush()
    sys.exit(code)


def decide(argv):
    ap = argparse.ArgumentParser(prog="pulsar-firewall decide")
    ap.add_argument("decision", choices=["allow", "block", "temporary"])
    ap.add_argument("--port", type=int, required=True)
    ap.add_argument("--proto", default="tcp", choices=["tcp", "udp"])
    ap.add_argument("--app", default="")
    ap.add_argument("--binary", default="")
    a = ap.parse_args(argv)
    if not 1 <= a.port <= 65535:
        out({"ok": False, "message": "invalid port"}, 2)
    core.save_decision(f"{a.port}/{a.proto}", a.decision)
    if a.app:
        core.save_decision(f"app:{a.app}", a.decision)
    if a.binary:
        core.save_decision(f"bin:{a.binary}", a.decision)
    if a.decision == "allow":
        ok, msg = core.run_helper("allow", str(a.port), a.proto, a.app or "Custom App")
        out({"ok": ok, "message": msg}, 0 if ok else 1)
    out({"ok": True, "message": ""})


def main(argv):
    if not argv:
        for settings in ("/usr/bin/system-settings", "/usr/bin/gnome-control-center"):
            if os.path.exists(settings):
                os.execv(settings, [settings, "--panel", "firewall"])
        sys.stderr.write(__doc__)
        return 2
    cmd, rest = argv[0], argv[1:]
    if cmd == "status":
        out(core.get_ufw_status())
    if cmd == "sockets":
        out(core.get_listening_sockets(core.get_ufw_status()))
    if cmd == "prefs":
        out(core.load_preferences())
    if cmd == "set-pref" and len(rest) == 2 and rest[1] in ("true", "false"):
        prefs = core.load_preferences()
        prefs[rest[0]] = rest[1] == "true"
        core.save_preferences(prefs)
        out(prefs)
    if cmd == "act" and rest:
        ok, msg = core.run_helper(rest[0], *rest[1:])
        out({"ok": ok, "message": msg}, 0 if ok else 1)
    if cmd == "decide":
        decide(rest)
    sys.stderr.write(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
