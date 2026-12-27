"""vpn_cli.py against SIMULATED Tailscale and bridge. Nothing here talks to a real tailnet, account or phone:
the `tailscale` and `pkexec` found on PATH are the FAKE scripts written below (marked FAKE), and the bridge is a
throw-away HTTP server on a random local port. HOME is a temp dir."""
import http.server
import json
import os
import stat
import subprocess
import sys
import tempfile
import threading
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
CLI = str(HERE.parent / "usr/lib/pulsaros-vpn/vpn_cli.py")

FAKE_TAILSCALE = """#!/bin/sh
# FAKE tailscale for tests. State comes from $FAKE_TS_STATE (a file with the JSON `status --json` should print).
echo "$@" >> "$FAKE_TS_LOG"
case "$1" in
  status) cat "$FAKE_TS_STATE"; exit "${FAKE_TS_RC:-0}";;
  up|down) exit 0;;
esac
exit 1
"""
FAKE_PKEXEC = """#!/bin/sh
# FAKE pkexec for tests: runs the command as the current user, no authentication.
exec "$@"
"""

RUNNING = {"BackendState": "Running", "Self": {"HostName": "this-pc", "DNSName": "this-pc.example.ts.net.", "TailscaleIPs": ["100.64.0.1"]},
           "Peer": {"k1": {"HostName": "other-pc", "OS": "linux", "TailscaleIPs": ["100.64.0.2"], "Online": True},
                    "k2": {"HostName": "old-mac", "OS": "darwin", "TailscaleIPs": ["100.64.0.3"], "Online": False}}}
NEEDS_LOGIN = {"BackendState": "NeedsLogin", "AuthURL": "https://login.example.invalid/a/abc", "Self": {}}


class Bridge(http.server.BaseHTTPRequestHandler):
    calls = []
    state = {"pc": False, "phone": False, "inhibit": False}

    def log_message(self, *a):
        pass

    def _send(self, obj, code=200):
        body = json.dumps(obj).encode()
        self.send_response(code)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        if not self.headers.get("X-Pulsar-Token"):
            return self._send({}, 401)
        s = Bridge.state
        if self.path == "/api/stream/pc-to-phone/status":
            return self._send({"active": s["pc"]})
        if self.path == "/api/stream/phone-to-pc/status":
            return self._send({"running": s["phone"], "phones": [{"name": "Test Phone", "ip": "192.0.2.9", "width": 720, "height": 1600}]})
        if self.path == "/api/system/inhibit-sleep":
            return self._send({"enabled": s["inhibit"]})
        self._send({}, 404)

    def do_POST(self):
        n = int(self.headers.get("Content-Length") or 0)
        body = json.loads(self.rfile.read(n) or b"{}")
        Bridge.calls.append((self.path, body))
        s = Bridge.state
        if self.path.startswith("/api/stream/pc-to-phone/"):
            s["pc"] = self.path.endswith("start")
        elif self.path.startswith("/api/stream/phone-to-pc/"):
            s["phone"] = self.path.endswith("start")
        elif self.path == "/api/system/inhibit-sleep":
            s["inhibit"] = bool(body.get("enabled"))
        elif self.path == "/api/remote-desktop/request":
            return self._send({"allowed": True, "viewUrl": "http://127.0.0.1:1/view"})
        self._send({"ok": True})


class Cli(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = Path(tempfile.mkdtemp(prefix="pulsar-vpn-cli-"))
        cls.bin = cls.tmp / "bin"
        cls.bin.mkdir()
        for name, text in (("tailscale", FAKE_TAILSCALE), ("pkexec", FAKE_PKEXEC)):
            p = cls.bin / name
            p.write_text(text)
            p.chmod(p.stat().st_mode | stat.S_IXUSR)
        cls.state = cls.tmp / "ts.json"
        cls.log = cls.tmp / "ts.log"
        cls.server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Bridge)
        threading.Thread(target=cls.server.serve_forever, daemon=True).start()
        cls.env = dict(os.environ, HOME=str(cls.tmp), PATH=f"{cls.bin}:{os.environ['PATH']}", FAKE_TS_STATE=str(cls.state),
                       FAKE_TS_LOG=str(cls.log), PULSAR_BRIDGE_URL=f"http://127.0.0.1:{cls.server.server_address[1]}",
                       XDG_CONFIG_HOME=str(cls.tmp / ".config"))

    @classmethod
    def tearDownClass(cls):
        cls.server.shutdown()

    def run_cli(self, *args, state=None, rc="0", env=None):
        if state is not None:
            self.state.write_text(json.dumps(state))
        e = dict(self.env, FAKE_TS_RC=rc, **(env or {}))
        p = subprocess.run([sys.executable, CLI, *args], env=e, capture_output=True, text=True, timeout=60)
        try:
            return p.returncode, json.loads(p.stdout.strip().splitlines()[-1])
        except Exception:
            self.fail(f"no JSON from {args}: {p.stdout!r} {p.stderr!r}")

    def test_status_connected(self):
        rc, s = self.run_cli("status", state=RUNNING)
        self.assertEqual(rc, 0)
        self.assertTrue(s["tailscale"]["running"])
        self.assertEqual(s["tailscale"]["ip"], "100.64.0.1")
        self.assertEqual([p["hostname"] for p in s["peers"]], ["other-pc", "old-mac"])
        self.assertTrue(s["bridge"]["up"] and not s["bridge"]["pc_stream"])
        self.assertEqual(s["bridge"]["phones"][0]["name"], "Test Phone")
        self.assertIn("vpn_ip=100.64.0.1", s["pair_uri"])
        self.assertIn("token=", s["pair_uri"])

    def test_status_needs_login(self):
        rc, s = self.run_cli("status", state=NEEDS_LOGIN)
        self.assertEqual(s["tailscale"]["backend_state"], "NeedsLogin")
        self.assertTrue(s["tailscale"]["auth_url"].startswith("https://"))
        self.assertFalse(s["tailscale"]["running"])

    def test_status_tailscale_down_and_bridge_down(self):
        rc, s = self.run_cli("status", state={}, rc="1", env={"PULSAR_BRIDGE_URL": "http://127.0.0.1:9"})
        self.assertTrue(s["tailscale"]["installed"] and not s["tailscale"]["running"])
        self.assertFalse(s["bridge"]["up"])

    def test_status_not_installed(self):
        rc, s = self.run_cli("status", env={"PATH": "/usr/bin:/bin"} if not os.path.exists("/usr/bin/tailscale") else {"PATH": str(self.tmp / "empty")})
        self.assertFalse(s["tailscale"]["installed"])

    def test_qr_rows_are_square(self):
        rc, q = self.run_cli("qr", state=RUNNING)
        if rc != 0:
            self.skipTest("qrencode not installed")
        self.assertTrue(q["ok"] and len(q["rows"]) > 20)
        self.assertTrue(all(len(r) == len(q["rows"]) for r in q["rows"]))

    def test_streams_and_inhibit(self):
        self.assertEqual(self.run_cli("stream", "pc", "start", state=RUNNING)[0], 0)
        self.assertTrue(self.run_cli("status")[1]["bridge"]["pc_stream"])
        self.run_cli("stream", "pc", "stop")
        self.assertFalse(self.run_cli("status")[1]["bridge"]["pc_stream"])
        self.run_cli("stream", "phone", "start")
        self.assertTrue(self.run_cli("status")[1]["bridge"]["phone_stream"])
        self.run_cli("stream", "phone", "stop")
        self.run_cli("inhibit-sleep", "on")
        self.assertTrue(self.run_cli("status")[1]["bridge"]["inhibit_sleep"])
        self.run_cli("inhibit-sleep", "off")
        rc, r = self.run_cli("stream", "pc", "start", env={"PULSAR_BRIDGE_URL": "http://127.0.0.1:9"})
        self.assertEqual((rc, r["error"]), (1, "bridge_down"))

    def test_connect_disconnect_call_tailscale(self):
        self.log.write_text("")
        rc, r = self.run_cli("connect", state=NEEDS_LOGIN)
        self.assertTrue(r["ok"])
        self.assertEqual(r["auth_url"], NEEDS_LOGIN["AuthURL"])
        rc, r = self.run_cli("disconnect", state=RUNNING)
        self.assertEqual(rc, 0)
        calls = self.log.read_text()
        self.assertIn("up --operator", calls)
        self.assertIn("down", calls)

    def test_remote_desktop(self):
        port = str(self.server.server_address[1])
        # PULSAR_REMOTE_PORT points at the fake bridge: the real port 8989 might be a live daemon on this machine
        rc, r = self.run_cli("remote-desktop", "x", "127.0.0.1", env={"PULSAR_REMOTE_PORT": port})
        self.assertEqual((rc, r["allowed"], r["view_url"]), (0, True, "http://127.0.0.1:1/view"))
        rc, r = self.run_cli("remote-desktop", "x", "127.0.0.1", env={"PULSAR_REMOTE_PORT": "9"})
        self.assertEqual((rc, r["error"]), (1, "unreachable"))

    def test_usage(self):
        p = subprocess.run([sys.executable, CLI, "bogus"], env=self.env, capture_output=True, text=True)
        self.assertEqual(p.returncode, 2)


if __name__ == "__main__":
    unittest.main()
