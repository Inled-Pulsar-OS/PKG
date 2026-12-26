"""The packaged copies match their authoritative sources, and the shipped examples are valid."""
import filecmp
import json
import unittest
from pathlib import Path

from helpers import LG, PKG_ROOT, REPO, TEMPLATE, setup_path

setup_path()
from pulsar_widgetkit import core, package  # noqa: E402

SHARE = PKG_ROOT / "usr" / "share" / "pulsar-widgetkit"


@unittest.skipUnless(LG.is_dir(), "Pulsar-Liquid-Glass not next to this package")
class Sync(unittest.TestCase):
    def test_schemas_are_identical(self):
        for name in ("widget.schema.json", "index.schema.json"):
            self.assertTrue(filecmp.cmp(LG / "schema" / name, SHARE / "schema" / name, shallow=False),
                            f"{name} differs: run pulsar-widgetkit/sync-from-liquid-glass.sh")

    def test_template_is_identical(self):
        cmp = filecmp.dircmp(LG / "templates" / "hello-widget" / "org.example.hello", TEMPLATE)

        def walk(c):
            self.assertEqual((c.left_only, c.right_only, c.diff_files), ([], [], []), "template differs: run sync-from-liquid-glass.sh")
            for sub in c.subdirs.values():
                walk(sub)
        walk(cmp)

    def test_template_validates_without_warnings(self):
        rep = package.validate_folder(TEMPLATE, strict=True, check_name=True)
        self.assertEqual((rep.errors, rep.warnings), ([], []))

    def test_codexbar_validates(self):
        d = REPO / "pulsar-widget-codexbar" / "usr" / "share" / "pulsar-widgets" / "org.inled.codexbar"
        if not d.is_dir():
            self.skipTest("codexbar sources not present")
        rep = package.validate_folder(d, strict=True)
        self.assertEqual(rep.errors, [])
        # it keeps working on a host that only knows WidgetKit 1: spec 1 is still there and valid for the old rules
        m = json.loads((d / "widget.json").read_text())
        self.assertEqual(m["spec"], 1)
        old = core.validate_manifest({k: m[k] for k in ("spec", "id", "hosts", "permissions", "entry")}, "org.inled.codexbar")
        self.assertTrue(old["ok"], old["errors"])


class Core(unittest.TestCase):
    """A few rules mirrored from tests/widgetkit/core.test.mjs (the fixtures cover manifests)."""

    def test_settings_coercion(self):
        c = core.coerce_setting
        self.assertEqual(c({"type": "int", "min": 1, "max": 10}, 5), {"ok": True, "value": 5})
        self.assertFalse(c({"type": "int", "min": 1, "max": 10}, 11)["ok"])
        self.assertFalse(c({"type": "int", "min": 1, "max": 10}, 2.5)["ok"])
        self.assertFalse(c({"type": "int", "min": 1, "max": 10}, True)["ok"])
        self.assertFalse(c({"type": "bool"}, 1)["ok"])
        self.assertEqual(c({"type": "color"}, "#ABCDEF")["value"], "#abcdef")
        self.assertFalse(c({"type": "number", "min": 0, "max": 1}, float("nan"))["ok"])

    def test_resolve_drops_garbage(self):
        defs = [{"key": "n", "type": "int", "min": 1, "max": 9, "default": 3}]
        self.assertEqual(core.resolve_settings(defs, {"n": 99, "x": 1})["dropped"], ["n", "x"])
        self.assertEqual(core.resolve_settings(defs, "junk")["values"], {"n": 3})

    def test_semver(self):
        c = core.compare_versions
        self.assertEqual((c("1.2.3", "1.10.0"), c("1.0.0-alpha", "1.0.0"), c("1.0.0-alpha.2", "1.0.0-alpha.10"), c("x", "1.0.0")), (-1, -1, -1, None))

    def test_json_nan_rejected(self):
        with self.assertRaises(ValueError):
            core.load_json('{"a": NaN}')


if __name__ == "__main__":
    unittest.main()
