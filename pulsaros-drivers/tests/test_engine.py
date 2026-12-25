#!/usr/bin/python3
"""Tests for pulsaros-drivers. Run: python3 tests/test_engine.py  (needs no root, touches nothing)."""
import json, os, subprocess, sys, tempfile, unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
BIN = os.path.join(ROOT, "usr/bin/pulsaros-drivers")
ENV = dict(os.environ, PULSAROS_DRIVERS_DATA=os.path.join(ROOT, "usr/share/pulsaros-drivers"),
           PULSAROS_DRIVERS_LIB=os.path.join(ROOT, "usr/lib/pulsaros-drivers"),
           PULSAROS_DRIVERS_FAKE_PM="1", PULSAROS_DRIVERS_CONSENT="/nonexistent")


def status(fixture, *extra, rules=None):
    cmd = [sys.executable, BIN, "--fake-hw", os.path.join(HERE, "fixtures", fixture), "--json"]
    if rules:
        cmd += ["--rules", rules]
    cmd += list(extra) + ["status"] if extra == () else list(extra)
    out = subprocess.run(cmd if extra else cmd, capture_output=True, text=True, env=ENV)
    return out


def items(fixture):
    cmd = [sys.executable, BIN, "--fake-hw", os.path.join(HERE, "fixtures", fixture), "--json", "status"]
    r = subprocess.run(cmd, capture_output=True, text=True, env=ENV)
    assert r.returncode == 0, r.stderr
    return {i["id"]: i for i in json.loads(r.stdout)["items"]}


class Rules(unittest.TestCase):
    def test_rules_valid(self):
        r = subprocess.run([sys.executable, BIN, "rules-check"], capture_output=True, text=True, env=ENV)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)

    def test_macbook(self):
        i = items("macbook-air-6-2.json")
        self.assertEqual(i["broadcom-wl"]["status"], "ok")            # BCM4360 with the driver installed
        self.assertEqual(i["facetimehd"]["status"], "available")
        self.assertTrue(i["facetimehd"]["needs_consent"])
        self.assertEqual(i["apple-hardware"]["status"], "native")
        self.assertNotIn("broadcom-wl-optional", i)
        self.assertNotIn("nvidia-open", i)

    def test_macbook_without_driver_is_offered(self):
        fx = json.load(open(os.path.join(HERE, "fixtures/macbook-air-6-2.json")))
        fx["installed"] = []
        with tempfile.NamedTemporaryFile("w", suffix=".json", delete=False) as f:
            json.dump(fx, f)
        r = subprocess.run([sys.executable, BIN, "--fake-hw", f.name, "--json", "status"],
                           capture_output=True, text=True, env=ENV)
        it = {x["id"]: x for x in json.loads(r.stdout)["items"]}
        self.assertEqual(it["broadcom-wl"]["status"], "available")
        self.assertEqual(it["broadcom-wl"]["install"], "auto")
        os.unlink(f.name)

    def test_nvidia_optimus(self):
        i = items("asus-optimus.json")
        self.assertEqual(i["nvidia-open"]["status"], "available")      # RTX 3050 Ti: Ampere, open modules
        self.assertTrue(i["nvidia-open"]["needs_consent"])
        self.assertIn("nvidia-prime", i)                               # Intel + NVIDIA
        self.assertIn("intel-gpu", i)
        self.assertIn("asus-rog", i)
        self.assertIn("fingerprint-reader", i)                         # Goodix 27c6:6094
        for legacy in ("nvidia-580", "nvidia-470", "nvidia-390"):
            self.assertNotIn(legacy, i)

    def test_pascal_is_not_given_open_modules(self):
        i = items("pascal-desktop.json")
        self.assertIn("nvidia-580", i)
        self.assertEqual(i["nvidia-580"]["status"], "community")
        self.assertNotIn("nvidia-open", i)                             # group: legacy wins
        self.assertIn("realtek-firmware", i)
        self.assertIn("realtek-usb-wifi-community", i)
        self.assertIn("amd-audio-sof", i)

    def test_debian_names(self):
        i = items("hp-printer-debian.json")
        self.assertEqual(i["printer-hp"]["packages"], ["hplip"])
        self.assertEqual(i["intel-firmware"]["packages"], ["firmware-iwlwifi"])
        self.assertIn("firmware-updates", i)                           # Lenovo

    def test_bare_vm_installs_only_guest_tools(self):
        i = items("bare-qemu.json")
        self.assertEqual(sorted(i), ["qemu-guest"])
        j = items("bare-vm-nvidia-passthrough-lookalike.json")
        self.assertEqual(sorted(j), ["virtualbox-guest"])

    def test_dry_run_commands(self):
        r = subprocess.run([sys.executable, BIN, "--fake-hw", os.path.join(HERE, "fixtures/pascal-desktop.json"),
                            "--dry-run", "--json", "install", "realtek-firmware"],
                           capture_output=True, text=True, env=ENV)
        out = json.loads(r.stdout)
        self.assertEqual(out["result"], "installed")
        self.assertEqual(out["commands"][0].split()[:3], ["pacman", "-S", "--needed"])
        self.assertIn("linux-firmware-realtek", out["commands"][0])

    def test_consent_is_required(self):
        r = subprocess.run([sys.executable, BIN, "--fake-hw", os.path.join(HERE, "fixtures/asus-optimus.json"),
                            "--dry-run", "--json", "install", "nvidia-open"],
                           capture_output=True, text=True, env=ENV)
        self.assertEqual(json.loads(r.stdout)["result"], "needs-consent")
        self.assertEqual(json.loads(r.stdout)["commands"], [])

    def test_community_packages_are_never_installed(self):
        r = subprocess.run([sys.executable, BIN, "--fake-hw", os.path.join(HERE, "fixtures/pascal-desktop.json"),
                            "--dry-run", "--json", "install", "nvidia-580", "--accept"],
                           capture_output=True, text=True, env=ENV)
        self.assertEqual(json.loads(r.stdout)["result"], "community-only")

    def test_apply_auto_skips_ask_and_consent(self):
        r = subprocess.run([sys.executable, BIN, "--fake-hw", os.path.join(HERE, "fixtures/asus-optimus.json"),
                            "--dry-run", "--json", "apply", "--force"], capture_output=True, text=True, env=ENV)
        cmds = " ".join(json.loads(r.stdout)["commands"])
        self.assertIn("linux-firmware-intel", cmds)                    # auto
        self.assertNotIn("nvidia", cmds)                               # ask + consent: never silent

    def test_offline_marks_pending_and_installs_nothing(self):
        with tempfile.TemporaryDirectory() as d:
            env = dict(ENV, PULSAROS_DRIVERS_OFFLINE="1", PULSAROS_DRIVERS_STATE=d)
            r = subprocess.run([sys.executable, BIN, "--fake-hw", os.path.join(HERE, "fixtures/pascal-desktop.json"),
                                "--json", "apply"], capture_output=True, text=True, env=env)
            out = json.loads(r.stdout)
            self.assertEqual(out["commands"], [])
            self.assertIn("realtek-firmware", out["pending"])
            self.assertTrue(os.path.exists(os.path.join(d, "state.json")))

    def test_unchanged_hardware_does_nothing(self):
        with tempfile.TemporaryDirectory() as d:
            env = dict(ENV, PULSAROS_DRIVERS_STATE=d)
            cmd = [sys.executable, BIN, "--fake-hw", os.path.join(HERE, "fixtures/bare-qemu.json"), "--json", "apply"]
            first = subprocess.run(cmd, capture_output=True, text=True, env=env)
            self.assertIn("qemu-guest-agent", " ".join(json.loads(first.stdout)["commands"]))
            r = subprocess.run(cmd, capture_output=True, text=True, env=env)
            self.assertEqual(r.stdout.strip(), "")     # same digest, nothing pending: exits at once

    def test_rule_cannot_smuggle_a_command(self):
        with tempfile.TemporaryDirectory() as d:
            open(os.path.join(d, "x.toml"), "w").write(
                '[evil]\nbus="usb"\nvendor_ids="*"\ndevice_ids="*"\ninstall="auto"\n'
                'arch.packages=["foo; rm -rf /"]\n')
            r = subprocess.run([sys.executable, BIN, "--fake-hw", os.path.join(HERE, "fixtures/hp-printer-debian.json"),
                                "--distro", "arch", "--rules", d, "--dry-run", "--json", "apply", "--force"],
                               capture_output=True, text=True, env=ENV)
            self.assertNotEqual(r.returncode, 0)
            self.assertIn("refusing package name", r.stderr)


if __name__ == "__main__":
    unittest.main(verbosity=2)
