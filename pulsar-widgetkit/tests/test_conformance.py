"""The Python rules agree with the JS core on every shared fixture."""
import json
import unittest

from helpers import fixture_path, setup_path

setup_path()
from pulsar_widgetkit import core  # noqa: E402

CASES = fixture_path("manifests.json")


@unittest.skipUnless(CASES.is_file(), "Pulsar-Liquid-Glass fixtures not next to this package")
class Conformance(unittest.TestCase):
    def test_fixtures(self):
        data = json.loads(CASES.read_text(encoding="utf-8"))
        self.assertGreater(len(data["cases"]), 50)
        for c in data["cases"]:
            with self.subTest(c["name"]):
                res = core.validate_manifest(c["manifest"], c["dirName"])
                self.assertEqual(res["ok"], c["valid"], res["errors"])
                self.assertEqual(sorted({e["path"] for e in res["errors"]}), c["errorPaths"])


@unittest.skipUnless(CASES.is_file(), "Pulsar-Liquid-Glass fixtures not next to this package")
class SchemaAgreement(unittest.TestCase):
    """The published JSON Schema accepts what the loader accepts (v2 fixtures) and rejects broken ones."""

    @classmethod
    def setUpClass(cls):
        from helpers import LG
        from pulsar_widgetkit import jsonschema_lite
        cls.lite = jsonschema_lite
        cls.schema = json.loads((LG / "schema" / "widget.schema.json").read_text(encoding="utf-8"))
        cls.cases = json.loads(CASES.read_text(encoding="utf-8"))["cases"]

    def test_schema_uses_only_supported_keywords(self):
        self.assertEqual(self.lite.check_keywords(self.schema), [])

    def test_valid_v2_fixtures_pass_the_schema(self):
        for c in self.cases:
            if not c["valid"] or c["manifest"].get("apiVersion") != 2:
                continue
            errs = self.lite.validate(c["manifest"], self.schema)
            with self.subTest(c["name"]):
                if c.get("schema") == "fail":
                    self.assertTrue(errs, "expected the schema to be stricter than the loader here")
                else:
                    self.assertEqual(errs, [])

    def test_schema_rejects_invalid_v2_fixtures_unless_cross_field(self):
        for c in self.cases:
            if c["valid"] or not isinstance(c["manifest"], dict) or c["manifest"].get("apiVersion") != 2:
                continue
            with self.subTest(c["name"]):
                errs = self.lite.validate(c["manifest"], self.schema)
                if c.get("schema") == "pass":
                    self.assertEqual(errs, [], "flagged cross-field, but the schema rejects it: drop the flag")
                else:
                    self.assertTrue(errs, "the schema accepted an invalid manifest")

    def test_index_schema_is_valid_json_and_supported(self):
        from helpers import LG
        idx = json.loads((LG / "schema" / "index.schema.json").read_text(encoding="utf-8"))
        self.assertEqual(self.lite.check_keywords(idx), [])
