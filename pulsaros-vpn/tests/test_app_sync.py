"""Tests for the Pulsar Phone app-entry lifecycle. No phone, no real HOME."""
import http.server
import json
import os
import subprocess
import sys
import tempfile
import threading
import unittest
from pathlib import Path
from unittest import mock

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "usr/lib/pulsaros-vpn"))

_TMP_HOME = tempfile.mkdtemp(prefix="pulsar-test-home-")
os.environ["HOME"] = _TMP_HOME  # before anything resolves Path.home()
import app_sync  # noqa: E402


def entry(pkg, owner=None, runner=True):
    lines = ["[Desktop Entry]", "Type=Application", f"Name={pkg}",
             "Exec=/usr/bin/pulsar-phone-runner %s \"x\"" % pkg if runner else "Exec=/usr/bin/other",
             "Icon=phone"]
    if owner:
        lines.append(f"{app_sync.OWNER_KEY}={owner}")
    return "\n".join(lines) + "\n"


class Base(unittest.TestCase):
    def setUp(self):
        self.home = Path(tempfile.mkdtemp(prefix="pulsar-test-home-"))
        p = mock.patch.dict(os.environ, {"HOME": str(self.home)})
        p.start(); self.addCleanup(p.stop)
        self.db = mock.patch.object(app_sync, "_update_desktop_database")
        self.db_mock = self.db.start(); self.addCleanup(self.db.stop)
        self.apps = app_sync.desktop_dir(); self.apps.mkdir(parents=True)
        self.assertTrue(str(self.apps).startswith(str(self.home)))

    def names(self):
        return sorted(p.name for p in self.apps.glob("*.desktop"))


class OwnershipTests(Base):
    def test_removes_only_ours(self):
        (self.apps / "pulsar-phone-a.desktop").write_text(entry("a", "S1"))
        (self.apps / "pulsar-phone-legacy.desktop").write_text(entry("legacy"))          # legacy, runner exec
        (self.apps / "pulsar-phone-viewer.desktop").write_text(entry("v", runner=False))  # prefix but not ours
        (self.apps / "firefox.desktop").write_text(entry("ff", "S1"))                      # marker but no prefix
        (self.apps / "user-thing.desktop").write_text("[Desktop Entry]\nName=x\n")
        icons = app_sync.icons_dir(); icons.mkdir(parents=True)
        (icons / "a.png").write_bytes(b"x")
        n = app_sync.remove_owned_entries()
        self.assertEqual(n, 2)
        self.assertEqual(self.names(), ["firefox.desktop", "pulsar-phone-viewer.desktop", "user-thing.desktop"])
        self.assertFalse((icons / "a.png").exists())
        self.db_mock.assert_called()

    def test_keep_owner(self):
        (self.apps / "pulsar-phone-a.desktop").write_text(entry("a", "S1"))
        (self.apps / "pulsar-phone-b.desktop").write_text(entry("b", "S2"))
        app_sync.remove_owned_entries(keep_owner="S2")
        self.assertEqual(self.names(), ["pulsar-phone-b.desktop"])

    def test_nothing_changed_no_db_update(self):
        (self.apps / "user.desktop").write_text("x")
        app_sync.remove_owned_entries()
        self.db_mock.assert_not_called()

    def test_hostile_package_name_rejected(self):
        self.assertIsNone(app_sync._PKG_RE.match("../../evil"))
        self.assertIsNone(app_sync._PKG_RE.match("a/b"))
        self.assertTrue(app_sync._PKG_RE.match("com.android.chrome"))


class FakePhone(http.server.BaseHTTPRequestHandler):
    apps = []
    def log_message(self, *a): pass
    def do_GET(self):
        if self.path.startswith("/apps"):
            body = json.dumps({"apps": type(self).apps}).encode()
        else:
            body = b"PNGDATA"
        self.send_response(200); self.send_header("Content-Length", str(len(body))); self.end_headers()
        self.wfile.write(body)


class HttpSyncTests(Base):
    def setUp(self):
        super().setUp()
        self.srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), FakePhone)
        threading.Thread(target=self.srv.serve_forever, daemon=True).start()
        self.addCleanup(self.srv.server_close); self.addCleanup(self.srv.shutdown)
        p = mock.patch.object(app_sync, "PHONE_HTTP_PORT", self.srv.server_address[1]); p.start(); self.addCleanup(p.stop)

    def test_sync_creates_marked_entries_and_replaces_other_phone(self):
        (self.apps / "pulsar-phone-com.android.chrome.desktop").write_text(entry("com.android.chrome", "OLD"))
        (self.apps / "pulsar-phone-old.only.desktop").write_text(entry("old.only"))
        FakePhone.apps = [{"package": "com.a.one", "name": "One"}, {"package": "com.b.two", "name": "T\"w\no"},
                          {"package": "../bad", "name": "Bad"}]
        ok, n, _ = app_sync.sync_phone_apps_http("127.0.0.1", owner="NEW")
        self.assertTrue(ok); self.assertEqual(n, 2)
        self.assertEqual(self.names(), ["pulsar-phone-com.a.one.desktop", "pulsar-phone-com.b.two.desktop"])
        txt = (self.apps / "pulsar-phone-com.a.one.desktop").read_text()
        self.assertIn("X-Pulsar-Phone-Serial=NEW", txt)
        self.assertTrue((app_sync.icons_dir() / "com.a.one.png").exists())
        # second sync: app removed on the phone disappears from the menu
        FakePhone.apps = [{"package": "com.a.one", "name": "One"}]
        app_sync.sync_phone_apps_http("127.0.0.1", owner="NEW")
        self.assertEqual(self.names(), ["pulsar-phone-com.a.one.desktop"])
        self.assertFalse((app_sync.icons_dir() / "com.b.two.png").exists())

    def test_unplugged_during_sync_leaves_nothing(self):
        FakePhone.apps = [{"package": f"com.x.a{i}", "name": "A"} for i in range(5)]
        calls = {"n": 0}
        def cur():
            calls["n"] += 1
            return calls["n"] < 4
        ok, n, _ = app_sync.sync_phone_apps_http("127.0.0.1", owner="P", is_current=cur)
        self.assertFalse(ok)
        self.assertEqual(self.names(), [])


class AdbSyncTests(Base):
    def test_adb_path(self):
        def fake_run(cmd, **kw):
            out = ""
            if "query-activities" in " ".join(cmd):
                out = "Activity #1\ncom.android.chrome/com.google.chrome.Main\ncom.foo.bar/.A\n"
            elif cmd[-3:-1] == ["pull", cmd[-2]] or "pull" in cmd:
                Path(cmd[-1], "com.foo.bar.label").write_text("Foo Bar")
            elif "pm path" in " ".join(cmd):
                out = "package:/x"
            return subprocess.CompletedProcess(cmd, 0, out, "")
        with mock.patch.object(app_sync.subprocess, "run", fake_run), mock.patch.object(app_sync.time, "sleep"):
            ok, n, _ = app_sync.sync_phone_apps(serial="SER1")
        self.assertTrue(ok); self.assertEqual(n, 2)
        t = (self.apps / "pulsar-phone-com.foo.bar.desktop").read_text()
        self.assertIn("Name=Foo Bar", t); self.assertIn("X-Pulsar-Phone-Serial=SER1", t)


class LifecycleTests(Base):
    def setUp(self):
        super().setUp()
        self.t = 1000.0
        self.phones = []
        self.synced = []
        def sync(serial=None, phone_ip=None, owner=None, is_current=None, allow_adb_fallback=True):
            self.synced.append(owner)
            return app_sync._publish(owner, [(f"app.of.{owner}", "N", None)], is_current)
        self.sync = sync
        self.lc = app_sync.PhoneAppLifecycle(lambda: list(self.phones), sync_fn=sync,
                                             clock=lambda: self.t, empty_grace=20, resync_interval=900,
                                             retry_interval=60, recheck_interval=0)

    def ph(self, owner): return {"owner": owner, "ip": "10.0.0.1", "serial": None}

    def test_startup_with_stale_entries_and_no_phone(self):
        (self.apps / "pulsar-phone-com.android.chrome.desktop").write_text(entry("com.android.chrome", "OLD"))
        self.assertEqual(self.lc.tick(), "waiting")          # grace
        self.assertEqual(len(self.names()), 1)
        self.t += 21
        self.assertEqual(self.lc.tick(), "cleaned")
        self.assertEqual(self.names(), [])

    def test_connect_switch_disconnect(self):
        (self.apps / "pulsar-phone-stale.desktop").write_text(entry("stale", "OLD"))
        self.phones = [self.ph("A")]
        self.assertEqual(self.lc.tick(), "synced")
        self.assertEqual(self.names(), ["pulsar-phone-app.of.A.desktop"])
        self.assertEqual(self.lc.tick(), "idle")
        self.phones = [self.ph("B")]
        self.assertEqual(self.lc.tick(), "synced")
        self.assertEqual(self.names(), ["pulsar-phone-app.of.B.desktop"])
        self.phones = []
        self.lc.tick(); self.assertEqual(len(self.names()), 1)  # within grace (flap tolerance)
        self.phones = [self.ph("B")]; self.lc.tick()
        self.assertEqual(len(self.names()), 1)
        self.phones = []; self.lc.tick(); self.t += 25
        self.assertEqual(self.lc.tick(), "cleaned"); self.assertEqual(self.names(), [])
        self.assertEqual(self.lc.tick(), "waiting")

    def test_sticky_with_two_phones(self):
        self.phones = [self.ph("A"), self.ph("B")]
        self.lc.tick(); self.phones = [self.ph("B"), self.ph("A")]
        self.lc.tick()
        self.assertEqual(self.synced, ["A"])
        self.assertEqual(self.names(), ["pulsar-phone-app.of.A.desktop"])
        self.phones = [self.ph("B")]; self.lc.tick()   # A gone, B takes over
        self.assertEqual(self.names(), ["pulsar-phone-app.of.B.desktop"])

    def test_forced_cleanup_on_unregister(self):
        self.phones = [self.ph("A")]; self.lc.tick()
        self.phones = []; self.lc.wake(disconnected=True)
        self.assertEqual(self.lc.tick(), "cleaned"); self.assertEqual(self.names(), [])

    def test_unplug_while_syncing(self):
        self.phones = [self.ph("A")]
        def sync(serial=None, phone_ip=None, owner=None, is_current=None, allow_adb_fallback=True):
            self.phones = []  # unplugged mid-sync
            return app_sync._publish(owner, [("x.y", "N", None)], is_current)
        self.lc.sync_fn = sync
        self.assertEqual(self.lc.tick(), "failed")
        self.assertEqual(self.names(), [])

    def test_failed_sync_retries_later_and_listing_error_deletes_nothing(self):
        (self.apps / "pulsar-phone-x.desktop").write_text(entry("x", "A"))
        def boom(): raise RuntimeError("adb broke")
        self.lc.list_phones = boom
        self.t += 100
        self.assertEqual(self.lc.tick(), "error"); self.assertEqual(len(self.names()), 1)
        self.lc.list_phones = lambda: [self.ph("A")]
        self.lc.sync_fn = lambda **k: (False, 0, "x")
        self.assertEqual(self.lc.tick(), "failed")
        self.assertEqual(self.lc.tick(), "idle")
        self.t += 61
        self.assertEqual(self.lc.tick(), "failed")


if __name__ == "__main__":
    unittest.main()
