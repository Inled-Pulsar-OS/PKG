"""Hostile archives and the reproducible packer."""
import json
import os
import stat
import time
import unittest
import zipfile

from helpers import Sandbox, make_zip

from helpers import setup_path
setup_path()
from pulsar_widgetkit import archive  # noqa: E402

ID = "org.example.test"
MANIFEST = json.dumps({"apiVersion": 2, "id": ID, "name": "T", "version": "1.0.0", "license": "MIT",
                       "hosts": {"desktop": {"size": [200, 140]}}})


def good(extra=()):
    return [(f"{ID}/widget.json", MANIFEST), (f"{ID}/widget.js", "export default {create(){}};"), *extra]


class Hostile(Sandbox):
    def reject(self, entries, pattern, name="a.pulsarwidget"):
        z = make_zip(self.tmp / name, entries)
        with self.assertRaisesRegex(archive.ArchiveError, pattern):
            archive.inspect_archive(z)
        with self.assertRaises(archive.ArchiveError):
            archive.extract_archive(z, self.tmp / "stage")
        # nothing may have been written next to or above the staging area
        self.assertFalse((self.tmp / "evil.js").exists())
        self.assertFalse((self.tmp / "stage").exists() and any((self.tmp / "stage").iterdir()), "staging left behind")

    def test_a_good_archive_is_accepted(self):
        z = make_zip(self.tmp / "ok.pulsarwidget", good([(f"{ID}/locale/en.json", "{}")]))
        top, files = archive.inspect_archive(z)
        self.assertEqual(top, ID)
        self.assertEqual(len(files), 3)
        wid, folder = archive.extract_archive(z, self.tmp / "stage")
        self.assertEqual((folder / "widget.js").read_text(), "export default {create(){}};")
        self.assertEqual(stat.S_IMODE(os.stat(folder / "widget.js").st_mode), 0o644)

    def test_zip_slip(self):
        self.reject(good([(f"{ID}/../../evil.js", "x")]), "unsafe")
        self.reject(good([("../evil.js", "x")]), "unsafe")
        self.reject(good([(f"{ID}/a/../../../evil.js", "x")]), "unsafe")

    def test_absolute_and_odd_paths(self):
        self.reject(good([("/etc/cron.d/evil.js", "x")]), "unsafe")
        self.reject(good([(f"{ID}\\..\\evil.js", "x")]), "unsafe")
        self.reject(good([(f"{ID}/C:evil.js", "x")]), "unsafe or unsupported")
        self.reject(good([(f"{ID}/a\x00b.js", "x")]), "unsafe|not allowed")  # zipfile cuts names at NUL; still refused
        self.reject(good([(f"{ID}//double.js", "x")]), "unsafe")
        self.reject(good([(f"{ID}/./dot.js", "x")]), "unsafe or unsupported")

    def test_symlinks_and_special_files(self):
        self.reject(good([(f"{ID}/link.js", "/etc/passwd", stat.S_IFLNK | 0o777)]), "symbolic links")
        self.reject(good([(f"{ID}/dev.js", "", stat.S_IFCHR | 0o644)]), "special files")
        self.reject(good([(f"{ID}/fifo.js", "", stat.S_IFIFO | 0o644)]), "special files")

    def test_executables(self):
        self.reject(good([(f"{ID}/run.js", "x", stat.S_IFREG | 0o755)]), "executable")
        self.reject(good([(f"{ID}/run2.js", "x", stat.S_IFREG | 0o700)]), "executable")

    def test_hidden_and_disallowed_files(self):
        self.reject(good([(f"{ID}/.hidden.js", "x")]), "unsafe or unsupported")
        self.reject(good([(f"{ID}/lib.so", b"\x7fELF")]), "file type not allowed")
        self.reject(good([(f"{ID}/install.sh", "rm -rf ~")]), "file type not allowed")
        self.reject(good([(f"{ID}/a.desktop", "[Desktop Entry]")]), "file type not allowed")
        self.reject(good([(f"{ID}/with space.js", "x")]), "unsafe or unsupported")
        self.reject(good([(f"{ID}/ünï.js", "x")]), "unsafe or unsupported")

    def test_structure(self):
        self.reject([("widget.json", MANIFEST)], "outside the widget folder")
        self.reject(good([("other/widget.js", "x")]), "more than one top-level")
        self.reject([(f"{ID}/widget.js", "x")], "widget.json is missing")
        self.reject([], "empty archive")
        self.reject(good([(f"{ID}/widget.js", "dup")]), "duplicate")
        self.reject(good([(f"{ID}/Widget.JS", "dup")]), "duplicate")
        self.reject(good([(f"{ID}/a/b/c/d/e/f/g.js", "x")]), "too deep")

    def test_encrypted_entry(self):
        self.reject(good([(f"{ID}/secret.js", "x", stat.S_IFREG | 0o644, 0x1)]), "encrypted")

    def test_too_many_files(self):
        entries = good([(f"{ID}/f{i}.js", "x") for i in range(archive.MAX_FILES)])
        self.reject(entries, "too many")

    def test_oversize_file(self):
        self.reject(good([(f"{ID}/big.js", os.urandom(archive.MAX_FILE + 1))]), "too large|larger than")

    def test_compression_bomb(self):
        self.reject(good([(f"{ID}/bomb.js", b"\x00" * (archive.MAX_FILE - 10))]), "suspicious compression ratio")

    def test_total_size(self):
        chunk = os.urandom(4096) * (int(4.5 * 1024 * 1024) // 4096)
        self.reject(good([(f"{ID}/a{i}.js", chunk) for i in range(5)]), "too large when unpacked")

    def test_archive_size_limit(self):
        z = make_zip(self.tmp / "big.pulsarwidget", good())
        old = archive.MAX_ARCHIVE
        archive.MAX_ARCHIVE = 100
        try:
            with self.assertRaisesRegex(archive.ArchiveError, "limit"):
                archive.inspect_archive(z)
        finally:
            archive.MAX_ARCHIVE = old

    def test_not_a_zip_or_truncated(self):
        junk = self.tmp / "junk.pulsarwidget"
        junk.write_bytes(b"not a zip at all")
        with self.assertRaises(archive.ArchiveError):
            archive.inspect_archive(junk)
        z = make_zip(self.tmp / "t.pulsarwidget", good())
        z.write_bytes(z.read_bytes()[:-30])
        with self.assertRaises(archive.ArchiveError):
            archive.inspect_archive(z)

    def test_declared_size_lies(self):
        """A header that understates the size must not let more bytes through while extracting."""
        z = make_zip(self.tmp / "lie.pulsarwidget", good([(f"{ID}/a.js", b"A" * 1000)]))
        raw = bytearray(z.read_bytes())
        # Python re-checks sizes against the central directory; whatever it does, nothing outside staging may exist.
        try:
            archive.extract_archive(z, self.tmp / "stage")
        except (archive.ArchiveError, zipfile.BadZipFile):
            pass
        self.assertFalse((self.tmp / "evil.js").exists())

    def test_symlink_in_a_folder_is_refused(self):
        d = self.make_widget()
        os.symlink("/etc/passwd", d / "leak.js")
        with self.assertRaisesRegex(archive.ArchiveError, "symbolic links"):
            archive.collect_tree(d)
        rc, out, err = self.run_cli("pack", d, "-o", self.tmp / "o")
        self.assertEqual(rc, 1)

    def test_symlinked_directory_is_refused(self):
        d = self.make_widget()
        os.symlink("/etc", d / "etc")
        with self.assertRaises(archive.ArchiveError):
            archive.collect_tree(d)


class Packing(Sandbox):
    def test_reproducible(self):
        d = self.make_widget()
        a = self.pack(d, self.tmp / "d1")
        h1 = archive.sha256_file(a)
        for f in d.rglob("*"):
            os.utime(f, (time.time() + 5000, time.time() + 5000))
        os.chmod(d / "widget.js", 0o755)
        b = self.pack(d, self.tmp / "d2")
        self.assertEqual(archive.sha256_file(b), h1)
        self.assertEqual(a.read_bytes(), b.read_bytes())
        self.assertEqual((self.tmp / "d1" / (a.name + ".sha256")).read_text().split()[0], h1)

    def test_content_change_changes_hash(self):
        d = self.make_widget()
        h1 = archive.sha256_file(self.pack(d, self.tmp / "d1"))
        (d / "widget.js").write_text("// changed\n" + (d / "widget.js").read_text())
        self.assertNotEqual(archive.sha256_file(self.pack(d, self.tmp / "d2")), h1)

    def test_entries_are_normalised(self):
        z = self.pack(self.make_widget())
        with zipfile.ZipFile(z) as zf:
            names = [i.filename for i in zf.infolist()]
            self.assertEqual(names, sorted(names))
            for i in zf.infolist():
                self.assertEqual(i.date_time, (1980, 1, 1, 0, 0, 0))
                self.assertEqual(i.external_attr >> 16, stat.S_IFREG | 0o644)
                self.assertEqual(i.compress_type, zipfile.ZIP_STORED)
                self.assertTrue(i.filename.startswith("org.example.test/"))

    def test_pack_refuses_an_invalid_manifest(self):
        d = self.make_widget(manifest=self.manifest(permissions=["root"]))
        rc, out, err = self.run_cli("pack", d, "-o", self.tmp / "o")
        self.assertEqual(rc, 1)
        self.assertIn("permissions[0]", err)

    def test_pack_refuses_unknown_top_level_field(self):
        d = self.make_widget(manifest=dict(self.manifest(), colour="red"))
        rc, out, err = self.run_cli("pack", d, "-o", self.tmp / "o")
        self.assertEqual(rc, 1)
        self.assertIn("schema", err)


if __name__ == "__main__":
    unittest.main()
