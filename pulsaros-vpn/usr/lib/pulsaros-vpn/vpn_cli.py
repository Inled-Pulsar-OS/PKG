#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Pulsar VPN & Phone - command line
---------------------------------
Machine-readable face of the Tailscale manager and the phone bridge daemon. Settings (Network > Tailscale and
Pulsar Phone) talks to it; you can too. Output is one JSON object on stdout.

  pulsar-vpn status                      Tailscale state, tailnet peers, pairing link, bridge/streams state
  pulsar-vpn qr                          pairing QR as rows of 0/1 modules ({"rows": [...]}), needs qrencode
  pulsar-vpn connect                     tailscale up; {"ok", "auth_url"} (auth_url: open it to log in)
  pulsar-vpn disconnect                  tailscale down (polkit)
  pulsar-vpn stream pc|phone start|stop  PC -> phone or phone -> PC streaming (bridge daemon)
  pulsar-vpn inhibit-sleep on|off        keep the PC awake while the phone is connected
  pulsar-vpn sync-apps                   copy the phone's apps into the desktop menu
  pulsar-vpn remote-desktop HOST IP      ask a tailnet PC for remote desktop access ({"allowed", "view_url"})
  pulsar-vpn ssh IP                      open a terminal with ssh to a tailnet PC
  pulsar-vpn ensure-bridge               start the bridge daemon if nothing listens on its port
  pulsar-vpn                             opens Settings > Pulsar Phone

PULSAR_BRIDGE_URL / PULSAR_REMOTE_PORT override the local bridge address / the peers' bridge port (tests).
"""
import json
import os
import shutil
import socket
import subprocess
import sys
import urllib.error
import urllib.parse
import urllib.request

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from tailscale_manager import TailscaleManager  # noqa: E402
from bridge_daemon import get_or_create_token, get_local_ip, DEFAULT_PORT  # noqa: E402

BRIDGE_URL = os.environ.get("PULSAR_BRIDGE_URL", f"http://127.0.0.1:{DEFAULT_PORT}")


def out(obj, code=0):
    sys.stdout.write(json.dumps(obj) + "\n")
    sys.stdout.flush()
    sys.exit(code)


def bridge(path, payload=None, timeout=0.8):
    """JSON from the bridge daemon, or None when it is not answering."""
    headers = {"X-Pulsar-Token": get_or_create_token()}
    data = None
    if payload is not None:
        data = json.dumps(payload).encode("utf-8")
        headers["Content-Type"] = "application/json"
    try:
        req = urllib.request.Request(BRIDGE_URL + path, data=data, headers=headers)
        with urllib.request.urlopen(req, timeout=timeout) as resp:
            return json.loads(resp.read().decode("utf-8"))
    except Exception:
        return None


def pair_uri(ts):
    lan_ip = get_local_ip()
    vpn_ip = ts.get("ip") or ""
    host = socket.gethostname()
    vpn_param = f"&vpn_ip={vpn_ip}" if vpn_ip else ""
    return (f"pulsar://pair?ip={lan_ip}{vpn_param}&port={DEFAULT_PORT}&token={get_or_create_token()}"
            f"&alias={urllib.parse.quote(host)}"), lan_ip, host


def status():
    ts = TailscaleManager().get_status()
    uri, lan_ip, host = pair_uri(ts)
    pc = bridge("/api/stream/pc-to-phone/status")
    phone = bridge("/api/stream/phone-to-pc/status")
    inhibit = bridge("/api/system/inhibit-sleep")
    up = any(x is not None for x in (pc, phone, inhibit))
    peers = [p for p in ts.get("peers", []) if p.get("hostname") and p.get("hostname") != host]
    return {
        "tailscale": {k: ts.get(k) for k in ("installed", "running", "backend_state", "ip", "hostname", "magic_dns", "auth_url", "error")},
        "peers": peers,
        "host": host,
        "lan_ip": lan_ip,
        "port": DEFAULT_PORT,
        "pair_uri": uri,
        "qrencode": shutil.which("qrencode") is not None,
        "bridge": {
            "up": up,
            "pc_stream": bool((pc or {}).get("active")),
            "phone_stream": bool((phone or {}).get("running")),
            "phones": (phone or {}).get("phones", []),
            "inhibit_sleep": bool((inhibit or {}).get("enabled")),
        },
    }


def qr():
    ts = TailscaleManager().get_status()
    uri, _lan, _host = pair_uri(ts)
    exe = shutil.which("qrencode")
    if not exe:
        out({"ok": False, "error": "qrencode_missing"}, 1)
    res = subprocess.run([exe, "-t", "ASCII", "-m", "0", "-o", "-", uri], stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                         text=True, timeout=5)
    if res.returncode != 0:
        out({"ok": False, "error": "qrencode_failed"}, 1)
    rows = []
    for line in res.stdout.splitlines():
        if line.strip():
            rows.append("".join("1" if line[i] == "#" else "0" for i in range(0, len(line) - 1, 2)))
    out({"ok": bool(rows), "rows": rows, "uri": uri})


def connect():
    ts = TailscaleManager()
    if not ts.is_installed():
        out({"ok": False, "error": "not_installed"}, 1)
    url = ts.start_connection()
    if ts.last_error:
        out({"ok": False, "error": ts.last_error, "detail": getattr(ts, "last_detail", "")}, 1)
    out({"ok": True, "auth_url": url})


def disconnect():
    ts = TailscaleManager()
    if not ts.is_installed():
        out({"ok": False, "error": "not_installed"}, 1)
    ok = ts.stop_connection()
    out({"ok": ok, "error": None if ok else "disconnect_failed"}, 0 if ok else 1)


def stream(which, action):
    path = {"pc": "/api/stream/pc-to-phone/", "phone": "/api/stream/phone-to-pc/"}.get(which)
    if not path or action not in ("start", "stop"):
        return usage()
    res = bridge(path + action, {}, timeout=3.0)
    out({"ok": res is not None, "error": None if res is not None else "bridge_down"}, 0 if res is not None else 1)


def inhibit(state):
    if state not in ("on", "off"):
        return usage()
    res = bridge("/api/system/inhibit-sleep", {"enabled": state == "on"}, timeout=3.0)
    out({"ok": res is not None, "error": None if res is not None else "bridge_down"}, 0 if res is not None else 1)


def sync_apps():
    try:
        import app_sync
        ok, count, msg = app_sync.sync_phone_apps()
    except Exception as e:  # noqa: BLE001
        out({"ok": False, "count": 0, "message": str(e)}, 1)
    out({"ok": bool(ok), "count": int(count or 0), "message": msg or ""}, 0 if ok else 1)


def remote_desktop(host, ip):
    ts = TailscaleManager().get_status()
    me = socket.gethostname()
    payload = json.dumps({"requester_hostname": me, "requester_ip": ts.get("ip") or get_local_ip()}).encode("utf-8")
    req = urllib.request.Request(f"http://{ip}:{os.environ.get('PULSAR_REMOTE_PORT', DEFAULT_PORT)}/api/remote-desktop/request", data=payload,
                                 headers={"Content-Type": "application/json"})
    try:
        with urllib.request.urlopen(req, timeout=35.0) as resp:
            data = json.loads(resp.read().decode("utf-8"))
        if data.get("allowed"):
            out({"ok": True, "allowed": True, "view_url": data.get("viewUrl", "")})
        out({"ok": True, "allowed": False, "reason": data.get("reason", "")})
    except urllib.error.HTTPError as e:
        out({"ok": False, "error": "denied" if e.code == 403 else f"http_{e.code}"}, 1)
    except Exception as e:  # noqa: BLE001
        out({"ok": False, "error": "unreachable", "detail": str(e)}, 1)


def ssh(ip):
    for t in ["gnome-terminal", "ptyxis", "kgx", "alacritty", "kitty", "x-terminal-emulator", "xterm"]:
        exe = shutil.which(t)
        if exe:
            user = os.environ.get("USER", "")
            target = f"{user}@{ip}" if user else ip
            try:
                subprocess.Popen([exe, "--", "ssh", "-o", "StrictHostKeyChecking=accept-new", target],
                                 stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, start_new_session=True)
            except OSError as e:
                out({"ok": False, "error": "launch_failed", "detail": str(e)}, 1)
            out({"ok": True, "terminal": t})
    out({"ok": False, "error": "no_terminal"}, 1)


def ensure_bridge():
    try:
        with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
            s.settimeout(0.5)
            if s.connect_ex(("127.0.0.1", DEFAULT_PORT)) == 0:
                out({"ok": True, "started": False})
    except OSError:
        pass
    script = os.path.join(os.path.dirname(os.path.abspath(__file__)), "bridge_daemon.py")
    if not os.path.isfile(script):
        out({"ok": False, "error": "daemon_missing"}, 1)
    subprocess.Popen([sys.executable, script], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, start_new_session=True)
    out({"ok": True, "started": True})


def usage():
    sys.stderr.write(__doc__)
    return 2


def main(argv):
    if not argv:
        for settings in ("/usr/bin/system-settings", "/usr/bin/gnome-control-center"):
            if os.path.exists(settings):
                os.execv(settings, [settings, "--panel", "phone"])
        return usage()
    cmd, a = argv[0], argv[1:]
    if cmd == "status":
        out(status())
    if cmd == "qr":
        qr()
    if cmd == "connect":
        connect()
    if cmd == "disconnect":
        disconnect()
    if cmd == "stream" and len(a) == 2:
        return stream(a[0], a[1])
    if cmd == "inhibit-sleep" and len(a) == 1:
        return inhibit(a[0])
    if cmd == "sync-apps":
        sync_apps()
    if cmd == "remote-desktop" and len(a) == 2:
        remote_desktop(a[0], a[1])
    if cmd == "ssh" and len(a) == 1:
        ssh(a[0])
    if cmd == "ensure-bridge":
        ensure_bridge()
    return usage()


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
