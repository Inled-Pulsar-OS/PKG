"""Shared test helpers (imported as a plain module: tests run from any directory)."""
import os
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
PKG_ROOT = HERE.parent
REPO = PKG_ROOT.parent
LIB = PKG_ROOT / "usr" / "lib" / "pulsar-widgetkit"
LG = REPO / "Pulsar-Liquid-Glass"


def setup_path():
    for p in (str(LIB), str(HERE)):
        if p not in sys.path:
            sys.path.insert(0, p)
    os.environ.setdefault("PULSAR_WIDGETKIT_DATA", str(PKG_ROOT / "usr" / "share" / "pulsar-widgetkit"))


def fixture_path(name):
    return LG / "tests" / "widgetkit" / "conformance" / name


import io
import json
import shutil
import stat
import tempfile
import unittest
import zipfile
from contextlib import redirect_stderr, redirect_stdout

TEMPLATE = PKG_ROOT / "usr" / "share" / "pulsar-widgetkit" / "templates" / "hello-widget" / "org.example.hello"
ENV_KEYS = ("PULSAR_WIDGETS_DIR", "PULSAR_WIDGETS_SYSTEM_DIR", "PULSAR_WIDGETS_CONFIG", "PULSAR_WIDGETS_STATE",
            "PULSAR_WIDGETS_CACHE", "PULSAR_WIDGET_GSETTINGS", "PULSAR_WIDGET_CATALOG")


class Sandbox(unittest.TestCase):
    """Every test gets its own HOME-like set of directories; nothing outside the temp dir is read or written."""

    def setUp(self):
        setup_path()
        self.tmp = Path(tempfile.mkdtemp(prefix="pw-test-"))
        self.addCleanup(shutil.rmtree, self.tmp, True)
        self.addCleanup(os.chdir, os.getcwd())      # tests that chdir into the temp dir must not leave us in a deleted one
        self._saved = {k: os.environ.get(k) for k in ENV_KEYS}
        self.addCleanup(self._restore)
        self.user = self.tmp / "user"
        self.system = self.tmp / "system"
        self.config = self.tmp / "config"
        os.environ.update({
            "PULSAR_WIDGETS_DIR": str(self.user), "PULSAR_WIDGETS_SYSTEM_DIR": str(self.system),
            "PULSAR_WIDGETS_CONFIG": str(self.config), "PULSAR_WIDGETS_STATE": str(self.tmp / "state"),
            "PULSAR_WIDGETS_CACHE": str(self.tmp / "cache"),
        })
        os.environ.pop("PULSAR_WIDGET_CATALOG", None)
        self.gs = self.tmp / "gs"
        self.gs.mkdir()
        script = self.tmp / "fake-gsettings"
        script.write_text('#!/bin/sh\nf="%s/$3"\nif [ "$1" = get ]; then [ -f "$f" ] && cat "$f" || echo "@as []"; else printf "%%s\\n" "$4" > "$f"; fi\n' % self.gs)
        script.chmod(0o755)
        os.environ["PULSAR_WIDGET_GSETTINGS"] = str(script)

    def _restore(self):
        for k, v in self._saved.items():
            if v is None:
                os.environ.pop(k, None)
            else:
                os.environ[k] = v

    # ---- helpers
    def run_cli(self, *argv):
        from pulsar_widgetkit import cli
        out, err = io.StringIO(), io.StringIO()
        with redirect_stdout(out), redirect_stderr(err):
            try:
                rc = cli.main([str(a) for a in argv])
            except SystemExit as e:
                rc = e.code
        return rc, out.getvalue(), err.getvalue()

    def manifest(self, **over):
        m = json.loads((TEMPLATE / "widget.json").read_text())
        m.update(over)
        return m

    def make_widget(self, wid="org.example.test", version="1.0.0", manifest=None, extra_files=None, js=None):
        """A valid widget folder under tmp/src/<wid>; returns its path."""
        d = self.tmp / "src" / wid
        if d.exists():
            shutil.rmtree(d)
        shutil.copytree(TEMPLATE, d)
        m = manifest or self.manifest()
        m = dict(m, id=wid, version=version)
        (d / "widget.json").write_text(json.dumps(m))
        if js is not None:
            (d / "widget.js").write_text(js)
        for rel, data in (extra_files or {}).items():
            (d / rel).parent.mkdir(parents=True, exist_ok=True)
            (d / rel).write_bytes(data if isinstance(data, bytes) else data.encode())
        return d

    def pack(self, folder, outdir=None):
        rc, out, err = self.run_cli("pack", folder, "-o", outdir or self.tmp / "dist")
        self.assertEqual(rc, 0, err)
        wid = json.loads((Path(folder) / "widget.json").read_text())
        files = sorted((outdir or self.tmp / "dist").glob(f"{wid['id']}-*.pulsarwidget"))
        return files[-1]


def make_zip(path, entries, comment=b""):
    """entries: (name, data[, mode[, flag_bits]]). Names are written exactly as given (no sanitising)."""
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as zf:
        for e in entries:
            name, data = e[0], e[1]
            mode = e[2] if len(e) > 2 else stat.S_IFREG | 0o644
            info = zipfile.ZipInfo(name, (2020, 1, 1, 0, 0, 0))
            info.create_system = 3
            info.external_attr = (mode or 0) << 16
            info.compress_type = zipfile.ZIP_DEFLATED
            zf.writestr(info, data)
            if len(e) > 3:
                info.flag_bits |= e[3]      # only the central directory carries it, which is what readers trust
        zf.comment = comment
    return Path(path)
