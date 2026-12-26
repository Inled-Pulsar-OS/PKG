"""The command line end to end: init, validate, pack, install (folder, archive, URL, catalogue), update, remove, ..."""
import functools
import http.server
import json
import os
import shutil
import subprocess
import threading
import unittest
from pathlib import Path

from helpers import Sandbox, TEMPLATE, make_zip, setup_path

setup_path()
from pulsar_widgetkit import archive, catalog, core, store  # noqa: E402

ID = "org.example.test"


class Web:
    """A static file server on loopback (the only place plain http is accepted)."""

    def __init__(self, root: Path):
        handler = functools.partial(http.server.SimpleHTTPRequestHandler, directory=str(root))
        handler.log_message = lambda *a, **k: None
        self.server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), handler)
        self.thread = threading.Thread(target=self.server.serve_forever, daemon=True)
        self.thread.start()
        self.base = f"http://127.0.0.1:{self.server.server_address[1]}"

    def close(self):
        self.server.shutdown()
        self.server.server_close()


class Basics(Sandbox):
    def test_init_creates_a_valid_widget(self):
        os.chdir(self.tmp)
        rc, out, err = self.run_cli("init", "com.mydomain.clock", "--name", "My Clock", "--author", "Me <me@x.org>")
        self.assertEqual(rc, 0, err)
        m = json.loads((self.tmp / "com.mydomain.clock" / "widget.json").read_text())
        self.assertEqual((m["id"], m["name"], m["author"], m["apiVersion"]), ("com.mydomain.clock", {"en": "My Clock"}, "Me <me@x.org>", 2))
        rc, out, err = self.run_cli("validate", self.tmp / "com.mydomain.clock")
        self.assertEqual(rc, 0, err)
        self.assertIn("OK", out)

    def test_init_refuses_bad_ids_and_existing_folders(self):
        os.chdir(self.tmp)
        for bad in ("hello", "Com.Mydomain.Clock", "../x.y", "a.b/c", "com.my_domain.clock", "-x.y"):
            rc, out, err = self.run_cli("init", bad)
            self.assertNotEqual(rc, 0, bad)
            self.assertFalse(Path(bad).exists())
        self.assertEqual(self.run_cli("init", "com.a.b")[0], 0)
        self.assertEqual(self.run_cli("init", "com.a.b")[0], 1)

    def test_validate_reports_problems(self):
        d = self.make_widget(manifest=self.manifest(permissions=["exec:../x", "network"]), version="1.0")
        rc, out, err = self.run_cli("validate", d)
        self.assertEqual(rc, 1)
        self.assertIn("permissions[0]", err)
        self.assertIn("version", err)
        rc, out, err = self.run_cli("validate", d, "--json")
        data = json.loads(out)
        self.assertFalse(data["ok"])
        self.assertTrue(data["errors"])

    def test_validate_missing_entry_and_bad_locale(self):
        d = self.make_widget()
        (d / "widget.js").unlink()
        (d / "locale" / "xx.json").write_text("[1]")
        rc, out, err = self.run_cli("validate", d)
        self.assertEqual(rc, 1)
        self.assertIn("widget.js is missing", err)
        self.assertIn("flat object of strings", err)

    def test_validate_lints_permissions_against_code(self):
        d = self.make_widget(js="import Soup from 'gi://Soup'; import GLib from 'gi://GLib';\n"
                                "export default {create(host){ GLib.spawn_command_line_sync('ls'); host.exec(['x']); return {actor:null}; }};\n")
        rc, out, err = self.run_cli("validate", d)
        self.assertIn("no `network` permission is declared", err)
        self.assertIn("no `exec` permission", err)
        self.assertIn("blocking call", err)
        rc, out, err = self.run_cli("validate", d, "-W")
        self.assertEqual(rc, 1)

    def test_validate_flags_declared_but_unused_and_fast_timers(self):
        d = self.make_widget(manifest=self.manifest(permissions=["network"]),
                             js="import GLib from 'gi://GLib';\nexport default {create(host){ GLib.timeout_add(GLib.PRIORITY_DEFAULT, 16, () => 1); return {actor:{}}; }};\n")
        rc, out, err = self.run_cli("validate", d)
        self.assertIn("declares `network` but no code seems to use it", err)
        self.assertIn("timer under 1 s", err)

    def test_legacy_v1_validates_with_a_warning(self):
        d = self.make_widget(manifest={"spec": 1, "id": ID, "hosts": {"desktop": {"size": [200, 140]}}, "permissions": ["exec:codexbar"]})
        rc, out, err = self.run_cli("validate", d)
        self.assertEqual(rc, 0, err)
        self.assertIn("legacy manifest", err)

    def test_validate_an_archive(self):
        a = self.pack(self.make_widget())
        rc, out, err = self.run_cli("validate", a)
        self.assertEqual(rc, 0, err)
        bad = make_zip(self.tmp / "bad.pulsarwidget", [(f"{ID}/widget.json", "{}"), (f"{ID}/../x.js", "")])
        self.assertEqual(self.run_cli("validate", bad)[0], 1)

    def test_version_and_help(self):
        rc, out, err = self.run_cli("--version")
        self.assertIn("API 2.0", out)
        self.assertEqual(self.run_cli()[0], 0)

    def test_link_and_unlink(self):
        d = self.make_widget()
        self.assertEqual(self.run_cli("link", d)[0], 0)
        self.assertTrue((self.user / ID).is_symlink())
        self.assertEqual(self.run_cli("link", d)[0], 0)
        rc, out, err = self.run_cli("list", "--json")
        self.assertIn("link", json.loads(out)[0]["from"])
        d2 = self.make_widget(version="2.0.0")
        rc, out, err = self.run_cli("install", self.pack(d2), "--yes", "--force")
        self.assertEqual(rc, 1)   # will not replace a dev link
        self.assertIn("development link", err)
        self.assertEqual(self.run_cli("unlink", ID)[0], 0)
        self.assertFalse((self.user / ID).exists())


class Install(Sandbox):
    def test_install_from_folder_and_archive(self):
        d = self.make_widget()
        rc, out, err = self.run_cli("install", d, "--yes")
        self.assertEqual(rc, 0, err)
        self.assertTrue((self.user / ID / "widget.json").is_file())
        self.assertIn("No special permissions", out)
        rec = store.installed_record(ID)
        self.assertEqual(rec["version"], "1.0.0")
        self.assertEqual(rec["origin"]["type"], "folder")
        shutil.rmtree(self.user / ID)
        a = self.pack(d)
        rc, out, err = self.run_cli("install", a, "--yes")
        self.assertEqual(rc, 0, err)
        self.assertIn(archive.sha256_file(a), out)
        self.assertEqual(store.installed_record(ID)["sha256"], archive.sha256_file(a))
        # files are normal, nothing executable
        for f in (self.user / ID).rglob("*"):
            if f.is_file():
                self.assertEqual(f.stat().st_mode & 0o111, 0)

    def test_install_needs_confirmation(self):
        d = self.make_widget()
        rc, out, err = self.run_cli("install", d)
        self.assertEqual(rc, 1)            # stdin is not a terminal under test
        self.assertIn("--yes", err)
        self.assertFalse((self.user / ID).exists())

    def test_permissions_are_shown_and_consent_recorded(self):
        d = self.make_widget(manifest=self.manifest(permissions=["network:api.example.org", "exec:codexbar", "notifications"]))
        rc, out, err = self.run_cli("install", d, "--yes")
        self.assertEqual(rc, 0, err)
        self.assertIn("HIGH", out)
        self.assertIn("Run the program codexbar", out)
        self.assertIn("Connect to api.example.org", out)
        c = store.consent_record(ID)
        self.assertEqual(c["permissions"], ["exec:codexbar", "network:api.example.org", "notifications"])
        self.assertEqual(c["via"], "cli")
        self.assertEqual(self.run_cli("revoke", ID)[0], 0)
        self.assertIsNone(store.consent_record(ID))
        self.assertEqual(self.run_cli("grant", ID, "--yes")[0], 0)
        self.assertEqual(store.consent_record(ID)["via"], "grant")

    def test_same_version_downgrade_and_upgrade(self):
        self.assertEqual(self.run_cli("install", self.make_widget(version="1.2.0"), "--yes")[0], 0)
        rc, out, err = self.run_cli("install", self.make_widget(version="1.2.0"), "--yes")
        self.assertEqual(rc, 0)
        self.assertIn("already installed", out)
        rc, out, err = self.run_cli("install", self.make_widget(version="1.1.0"), "--yes")
        self.assertEqual(rc, 1)
        self.assertIn("older", err)
        self.assertEqual(self.run_cli("install", self.make_widget(version="1.1.0"), "--yes", "--force")[0], 0)
        self.assertEqual(self.run_cli("install", self.make_widget(version="2.0.0"), "--yes")[0], 0)
        self.assertEqual(json.loads((self.user / ID / "widget.json").read_text())["version"], "2.0.0")
        self.assertFalse(any(p.name.startswith(".") for p in self.user.iterdir()), "no staging leftovers")

    def test_update_announces_new_permissions(self):
        self.run_cli("install", self.make_widget(version="1.0.0"), "--yes")
        d = self.make_widget(version="1.1.0", manifest=self.manifest(permissions=["network"]))
        rc, out, err = self.run_cli("install", d, "--yes")
        self.assertEqual(rc, 0, err)
        self.assertIn("did not have before", out)

    def test_install_rejects_archives_whose_id_does_not_match(self):
        z = make_zip(self.tmp / "x.pulsarwidget", [
            ("org.example.other/widget.json", json.dumps(self.manifest(id=ID))), ("org.example.other/widget.js", "x")])
        rc, out, err = self.run_cli("install", z, "--yes")
        self.assertEqual(rc, 1)
        self.assertFalse((self.user / "org.example.other").exists())
        self.assertFalse((self.user / ID).exists())

    def test_install_rejects_invalid_packages(self):
        d = self.make_widget(manifest=self.manifest(refreshInterval=-5))
        rc, out, err = self.run_cli("install", d, "--yes")
        self.assertEqual(rc, 1)
        self.assertFalse(self.user.exists() and any(self.user.iterdir()))

    def test_unsupported_api(self):
        z = make_zip(self.tmp / "f.pulsarwidget", [(f"{ID}/widget.json", json.dumps({"apiVersion": 3, "id": ID})), (f"{ID}/widget.js", "x")])
        self.assertEqual(self.run_cli("install", z, "--yes")[0], 1)

    def test_remove(self):
        self.run_cli("install", self.make_widget(), "--yes")
        (self.config / ID).mkdir(parents=True)
        (self.config / ID / "settings.json").write_text("{}")
        self.assertEqual(self.run_cli("remove", ID, "--yes")[0], 0)
        self.assertFalse((self.user / ID).exists())
        self.assertIsNone(store.installed_record(ID))
        self.assertTrue((self.config / ID / "settings.json").exists(), "settings survive a plain remove")
        self.run_cli("install", self.make_widget(), "--yes")
        self.assertEqual(self.run_cli("remove", ID, "--yes", "--purge")[0], 0)
        self.assertFalse((self.config / ID).exists())
        self.assertEqual(self.run_cli("remove", ID, "--yes")[0], 1)

    def test_remove_refuses_system_packages_and_bad_ids(self):
        sysd = self.system / "org.sys.pkg"
        sysd.mkdir(parents=True)
        (sysd / "widget.json").write_text("{}")
        rc, out, err = self.run_cli("remove", "org.sys.pkg", "--yes")
        self.assertEqual(rc, 1)
        self.assertIn("package manager", err)
        for bad in ("../x", "..", "a/b", "/etc", "UPPER.case", ""):
            self.assertEqual(self.run_cli("remove", bad, "--yes")[0], 1, bad)
        self.assertTrue(sysd.exists())

    def test_list_info_enable_disable(self):
        self.run_cli("install", self.make_widget(), "--yes")
        rc, out, err = self.run_cli("list")
        self.assertIn(ID, out)
        self.assertEqual(self.run_cli("enable", ID, "--host", "desktop")[0], 0)
        self.assertEqual(self.run_cli("enable", ID, "--host", "nc")[0], 0)
        rc, out, err = self.run_cli("list", "--json")
        self.assertEqual(json.loads(out)[0]["placement"], ["desktop", "nc"])
        self.assertEqual(self.run_cli("disable", ID, "--host", "desktop")[0], 0)
        self.assertEqual(store.placement(ID), ["nc"])
        self.assertEqual(self.run_cli("disable", ID)[0], 0)
        self.assertEqual(store.placement(ID), [])
        rc, out, err = self.run_cli("info", ID)
        self.assertIn(ID, out)
        self.assertEqual(self.run_cli("enable", "org.nope.nope")[0], 1)

    def test_enable_only_the_hosts_the_widget_declares(self):
        self.run_cli("install", self.make_widget(manifest=self.manifest(hosts={"nc": {"size": "full"}})), "--yes")
        self.assertEqual(self.run_cli("enable", ID, "--host", "desktop")[0], 1)
        self.assertEqual(self.run_cli("enable", ID, "--host", "nc")[0], 0)

    def test_reload_touches_the_manifest(self):
        self.run_cli("install", self.make_widget(), "--yes")
        m = self.user / ID / "widget.json"
        os.utime(m, (1, 1))
        self.assertEqual(self.run_cli("reload", ID)[0], 0)
        self.assertGreater(m.stat().st_mtime, 1000)

    def test_settings_command(self):
        self.run_cli("install", self.make_widget(), "--yes")
        self.assertEqual(self.run_cli("settings", ID, "set", "scale", "120")[0], 0)
        self.assertEqual(self.run_cli("settings", ID, "set", "use24h", "no")[0], 0)
        self.assertEqual(self.run_cli("settings", ID, "set", "tint", "text")[0], 0)
        stored = json.loads((self.config / ID / "settings.json").read_text())
        self.assertEqual(stored, {"scale": 120, "tint": "text", "use24h": False})
        for bad in (("scale", "999"), ("scale", "abc"), ("scale", "12.5"), ("tint", "purple"), ("use24h", "maybe"), ("greeting", "x" * 30), ("nope", "1")):
            rc, out, err = self.run_cli("settings", ID, "set", *bad)
            self.assertEqual(rc, 1, bad)
        self.assertEqual(json.loads((self.config / ID / "settings.json").read_text()), stored, "invalid values change nothing")
        rc, out, err = self.run_cli("settings", ID, "get", "scale")
        self.assertEqual(out.strip(), "120")
        self.assertEqual(self.run_cli("settings", ID, "reset", "scale")[0], 0)
        self.assertNotIn("scale", json.loads((self.config / ID / "settings.json").read_text()))
        self.assertEqual(self.run_cli("settings", ID, "reset")[0], 0)
        self.assertEqual(json.loads((self.config / ID / "settings.json").read_text()), {})


class Remote(Sandbox):
    def setUp(self):
        super().setUp()
        self.site = self.tmp / "site"
        self.site.mkdir()
        self.web = Web(self.site)
        self.addCleanup(self.web.close)

    def publish(self, version="1.0.0", **manifest_over):
        d = self.make_widget(version=version, manifest=self.manifest(**manifest_over))
        z = self.pack(d, self.tmp / f"dist-{version}")
        shutil.copy(z, self.site / z.name)
        return z

    def index(self):
        rc, out, err = self.run_cli("index", self.site, "-o", self.site / "index.json", "--name", "Test catalogue")
        self.assertEqual(rc, 0, err)
        os.environ["PULSAR_WIDGET_CATALOG"] = f"{self.web.base}/index.json"
        return json.loads((self.site / "index.json").read_text())

    def test_index_install_search_update(self):
        z1 = self.publish("1.0.0")
        idx = self.index()
        rel = idx["widgets"][0]["versions"][0]
        self.assertEqual(rel["sha256"], archive.sha256_file(z1))
        self.assertEqual(rel["url"], z1.name)
        rc, out, err = self.run_cli("search", "greeting")
        self.assertEqual(self.run_cli("search", "hello")[0], 0)
        self.assertEqual(self.run_cli("search", "zzzzzz")[0], 1)
        rc, out, err = self.run_cli("install", ID, "--yes")
        self.assertEqual(rc, 0, err)
        self.assertEqual(store.installed_record(ID)["origin"]["type"], "catalog")
        # a newer release appears
        self.publish("1.1.0")
        self.index()
        rc, out, err = self.run_cli("update", "--check")
        self.assertEqual(rc, 2)
        self.assertIn("1.0.0 -> 1.1.0", out)
        self.assertEqual(self.run_cli("update", ID, "--yes")[0], 0)
        self.assertEqual(json.loads((self.user / ID / "widget.json").read_text())["version"], "1.1.0")
        rc, out, err = self.run_cli("update", "--check")
        self.assertEqual(rc, 0)
        # an exact older version can be asked for
        self.assertEqual(self.run_cli("install", ID, "--yes", "--version", "1.0.0", "--force")[0], 0)

    def test_hash_mismatch_aborts_and_installs_nothing(self):
        z = self.publish("1.0.0")
        self.index()
        data = json.loads((self.site / "index.json").read_text())
        data["widgets"][0]["versions"][0]["sha256"] = "0" * 64
        (self.site / "index.json").write_text(json.dumps(data))
        rc, out, err = self.run_cli("install", ID, "--yes")
        self.assertEqual(rc, 1)
        self.assertIn("SHA-256 mismatch", err)
        self.assertFalse((self.user / ID).exists())

    def test_tampered_archive_is_caught(self):
        z = self.publish("1.0.0")
        self.index()
        raw = bytearray((self.site / z.name).read_bytes())
        raw[100] ^= 0xFF
        (self.site / z.name).write_bytes(bytes(raw))
        rc, out, err = self.run_cli("install", ID, "--yes")
        self.assertEqual(rc, 1)
        self.assertIn("mismatch", err)

    def test_catalogue_lies_about_the_content(self):
        self.publish("1.0.0")
        self.index()
        data = json.loads((self.site / "index.json").read_text())
        data["widgets"][0]["versions"][0]["version"] = "9.9.9"
        (self.site / "index.json").write_text(json.dumps(data))
        rc, out, err = self.run_cli("install", ID, "--yes")
        self.assertEqual(rc, 1)
        self.assertIn("promised version 9.9.9", err)

    def test_url_install_requires_a_hash(self):
        z = self.publish("1.0.0")
        url = f"{self.web.base}/{z.name}"
        rc, out, err = self.run_cli("install", url, "--yes")
        self.assertEqual(rc, 1)
        self.assertIn("--sha256", err)
        self.assertEqual(self.run_cli("install", url, "--yes", "--sha256", "f" * 64)[0], 1)
        self.assertFalse((self.user / ID).exists())
        self.assertEqual(self.run_cli("install", url, "--yes", "--sha256", archive.sha256_file(z))[0], 0)
        self.assertEqual(store.installed_record(ID)["origin"]["type"], "url")

    def test_plain_http_to_the_internet_is_refused(self):
        rc, out, err = self.run_cli("install", "http://example.org/x.pulsarwidget", "--yes", "--sha256", "a" * 64)
        # not loopback: it is treated as a source that is not a file/folder/id/https URL, or refused by net.check_url
        self.assertEqual(rc, 1)
        from pulsar_widgetkit import net
        for bad in ("http://example.org/a", "ftp://x.org/a", "file:///etc/passwd", "gopher://x", "https:///nohost"):
            with self.assertRaises(net.FetchError, msg=bad):
                net.fetch(bad, 1000)

    def test_download_size_limit(self):
        from pulsar_widgetkit import net
        (self.site / "big.bin").write_bytes(b"x" * 5000)
        with self.assertRaisesRegex(net.FetchError, "larger than"):
            net.fetch(f"{self.web.base}/big.bin", 1000)
        self.assertEqual(len(net.fetch(f"{self.web.base}/big.bin", 6000)), 5000)

    def test_unreachable_or_invalid_catalogue(self):
        os.environ["PULSAR_WIDGET_CATALOG"] = f"{self.web.base}/missing.json"
        rc, out, err = self.run_cli("install", ID, "--yes")
        self.assertEqual(rc, 1)
        self.assertIn("not found", err)
        (self.site / "bad.json").write_text(json.dumps({"indexVersion": 1, "widgets": [{"id": "BAD"}]}))
        os.environ["PULSAR_WIDGET_CATALOG"] = f"{self.web.base}/bad.json"
        self.assertEqual(self.run_cli("install", ID, "--yes")[0], 1)
        (self.site / "junk.json").write_text("{nope")
        os.environ["PULSAR_WIDGET_CATALOG"] = f"{self.web.base}/junk.json"
        self.assertEqual(self.run_cli("install", ID, "--yes")[0], 1)

    def test_yanked_and_future_releases_are_skipped(self):
        z = self.publish("1.0.0")
        idx = self.index()
        w = idx["widgets"][0]
        base = w["versions"][0]
        w["versions"] = [dict(base, version="2.0.0", yanked=True), dict(base, version="3.0.0", apiVersion=3), dict(base, version="4.0.0", minApi="2.5"), base]
        (self.site / "index.json").write_text(json.dumps(idx))
        wid, release, url = catalog.find(ID)[0]["id"], catalog.find(ID)[1], None
        self.assertEqual(release["version"], "1.0.0")

    def test_relative_urls_cannot_escape_https_policy(self):
        z = self.publish("1.0.0")
        idx = self.index()
        idx["widgets"][0]["versions"][0]["url"] = "http://example.org/evil.pulsarwidget"
        (self.site / "index.json").write_text(json.dumps(idx))
        rc, out, err = self.run_cli("install", ID, "--yes")
        self.assertEqual(rc, 1)
        self.assertIn("not valid", err)   # the index schema only allows https:// or relative URLs

    def test_catalog_config_commands(self):
        self.assertEqual(self.run_cli("catalog", "add", "https://example.org/index.json")[0], 0)
        rc, out, err = self.run_cli("catalog", "list")
        self.assertIn("https://example.org/index.json", out)
        self.assertEqual(self.run_cli("catalog", "add", "http://example.org/index.json")[0], 1)
        self.assertEqual(self.run_cli("catalog", "remove", "https://example.org/index.json")[0], 0)
        self.assertIn(catalog.DEFAULT_CATALOG, self.run_cli("catalog", "list")[1])

    def test_index_refuses_bad_packages(self):
        make_zip(self.site / "bad.pulsarwidget", [(f"{ID}/widget.json", "{}"), (f"{ID}/widget.js", "x")])
        rc, out, err = self.run_cli("index", self.site, "-o", self.tmp / "i.json")
        self.assertEqual(rc, 1)


@unittest.skipUnless(shutil.which("gpg"), "gpg not installed")
class Signatures(Sandbox):
    def setUp(self):
        super().setUp()
        self.gnupg = self.tmp / "gnupg"
        self.gnupg.mkdir(mode=0o700)
        self._old = os.environ.get("GNUPGHOME")
        os.environ["GNUPGHOME"] = str(self.gnupg)
        self.addCleanup(lambda: os.environ.pop("GNUPGHOME") if self._old is None else os.environ.update(GNUPGHOME=self._old))
        r = subprocess.run(["gpg", "--batch", "--passphrase", "", "--quick-gen-key", "Test Publisher <t@example.org>", "default", "default", "never"],
                           capture_output=True, text=True)
        if r.returncode != 0:
            self.skipTest("gpg cannot create a key here: " + r.stderr[:100])
        out = subprocess.run(["gpg", "--batch", "--with-colons", "--list-keys"], capture_output=True, text=True).stdout
        self.fpr = next(l.split(":")[9] for l in out.splitlines() if l.startswith("fpr"))

    def trust(self, fpr):
        store.write_json(self.config / "config.json", {"trustedKeys": {"gpg": [fpr]}})

    def test_signed_install(self):
        d = self.make_widget()
        rc, out, err = self.run_cli("pack", d, "-o", self.tmp / "dist", "--sign", "gpg", "--key", self.fpr)
        self.assertEqual(rc, 0, err)
        a = self.tmp / "dist" / f"{ID}-1.0.0.pulsarwidget"
        sig = Path(str(a) + ".asc")
        self.assertTrue(sig.is_file())
        self.trust(self.fpr)
        rc, out, err = self.run_cli("install", a, "--sig", sig, "--yes")
        self.assertEqual(rc, 0, err)
        self.assertIn("Signature OK", out)
        self.assertEqual(self.run_cli("verify", a, "--sig", sig)[0], 0)

    def test_untrusted_key_or_modified_archive_fails(self):
        d = self.make_widget()
        self.run_cli("pack", d, "-o", self.tmp / "dist", "--sign", "gpg", "--key", self.fpr)
        a = self.tmp / "dist" / f"{ID}-1.0.0.pulsarwidget"
        sig = Path(str(a) + ".asc")
        self.trust("0" * 40)
        rc, out, err = self.run_cli("install", a, "--sig", sig, "--yes")
        self.assertEqual(rc, 1)
        self.assertIn("not in your trusted keys", err)
        self.assertFalse((self.user / ID).exists())
        self.trust(self.fpr)
        other = self.make_widget(version="1.0.1")
        shutil.copy(self.pack(other, self.tmp / "d2"), self.tmp / "d2" / "swapped.pulsarwidget")
        rc, out, err = self.run_cli("install", self.tmp / "d2" / "swapped.pulsarwidget", "--sig", sig, "--yes")
        self.assertEqual(rc, 1)
        self.assertIn("signature check failed", err)

    def test_require_signature(self):
        d = self.make_widget()
        a = self.pack(d)
        self.assertEqual(self.run_cli("install", a, "--yes", "--require-signature")[0], 1)
        self.assertFalse((self.user / ID).exists())


if __name__ == "__main__":
    unittest.main()
