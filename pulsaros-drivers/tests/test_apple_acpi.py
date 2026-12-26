#!/usr/bin/python3
"""Tests for pulsaros-apple-acpi with a synthetic firmware table (no Apple data) and a fake root.
Run: python3 tests/test_apple_acpi.py   (needs no root, touches nothing outside a temp dir)"""
import atexit, os, shutil, struct, subprocess, sys, tempfile, unittest

HERE = os.path.dirname(os.path.abspath(__file__))
BIN = os.path.join(os.path.dirname(HERE), "usr/lib/pulsaros-drivers/apple-acpi/pulsaros-apple-acpi")

LOOP = (b"\xa2\x24\x91\x91\x93P141\x0b\xe0\x02\x93P142\x0b\xe0\x02\x91\x93P143\x0b\xe0\x02\x93P144\x0b\xe0\x02")


def table(body=b"", oem_id=b"SDUsbLpt", loop=True):
    data = b"\x08XXXX" + (LOOP if loop else b"") + b"\x08RST1\x00" + body
    n = 36 + len(data)
    hdr = b"SSDT" + struct.pack("<I", n) + b"\x01\x00" + b"APPLE " + oem_id + struct.pack("<I", 0x1000) + b"INTL" + struct.pack("<I", 0x20100915)
    t = bytearray(hdr + data)
    t[9] = (-sum(t)) & 0xFF
    return bytes(t)


REFIND = '''timeout 5
menuentry "Pulsar OS" {
    volume PULSAR_OS
    loader /@/boot/vmlinuz-linux
    initrd /@/boot/amd-ucode.img
    initrd /@/boot/initramfs-linux.img
    options "root=UUID=abc rw quiet splash"
    submenuentry "Boot to single-user mode" {
        options "root=UUID=abc rw single"
    }
}

menuentry "Arch Linux" {
    volume "Arch Linux"
    loader /boot/vmlinuz-linux
    initrd /boot/initramfs-linux.img
    options "root=PARTUUID=5028fa50 rw add_efi_memmap"
    disabled
}

menuentry "Pulsar OS Recovery" {
    loader /@/boot/vmlinuz-recovery
    initrd /@/boot/initramfs-recovery.img
    options "boot=live components quiet"
}
'''


def run(root, *args):
    env = dict(os.environ, PULSAROS_APPLE_ACPI_ROOT=root, PULSAROS_APPLE_ACPI_ROOT_IDS="abc")
    return subprocess.run([sys.executable, BIN] + list(args), env=env, capture_output=True, text=True)


def make_root(vendor="Apple Inc.", tbl=None):
    root = tempfile.mkdtemp(prefix="apple-acpi-test-")
    atexit.register(shutil.rmtree, root, True)
    for d in ("sys/class/dmi/id", "sys/firmware/acpi/tables", "boot/efi/EFI/refind"):
        os.makedirs(os.path.join(root, d))
    open(os.path.join(root, "sys/class/dmi/id/sys_vendor"), "w").write(vendor + "\n")
    open(os.path.join(root, "sys/firmware/acpi/tables/SSDT3"), "wb").write(tbl if tbl is not None else table())
    open(os.path.join(root, "boot/initramfs-linux.img"), "wb").write(b"x")
    open(os.path.join(root, "boot/efi/EFI/refind/refind.conf"), "w").write(REFIND)
    return root


def conf(root):
    return open(os.path.join(root, "boot/efi/EFI/refind/refind.conf")).read()


class Patch(unittest.TestCase):
    def setUp(self):
        import importlib.machinery, importlib.util
        l = importlib.machinery.SourceFileLoader("pa", BIN)
        spec = importlib.util.spec_from_loader("pa", l)
        self.pa = importlib.util.module_from_spec(spec)
        l.exec_module(self.pa)

    def test_patch_changes_only_the_constants_revision_and_checksum(self):
        t = table(); p = self.pa.patch_table(t)
        self.assertEqual(len(t), len(p))
        diff = [i for i in range(len(t)) if t[i] != p[i]]
        self.assertEqual(len(diff), 4 + 1 + 1)  # four constants, OEM revision byte, checksum
        self.assertEqual(sum(p) & 0xFF, 0)
        self.assertEqual(struct.unpack("<I", p[24:28])[0], 0x1001)

    def test_classify(self):
        t = table()
        self.assertEqual(self.pa.classify([("x", t)])[0], "needed")
        self.assertEqual(self.pa.classify([("x", self.pa.patch_table(t))])[0], "active")
        self.assertEqual(self.pa.classify([("x", table(loop=False))])[0], "none")
        self.assertEqual(self.pa.classify([("x", table(oem_id=b"OtherTbl"))])[0], "none")

    def test_bad_checksum_refused(self):
        t = bytearray(table()); t[9] ^= 1
        with self.assertRaises(ValueError):
            self.pa.patch_table(bytes(t))

    def test_cpio_layout(self):
        img = self.pa.build_cpio(b"AMLDATA")
        self.assertTrue(img.startswith(b"070701"))
        self.assertIn(b"kernel/firmware/acpi/" + self.pa.AML_NAME.encode() + b"\0", img)
        self.assertIn(b"TRAILER!!!", img)
        self.assertEqual(len(img) % 512, 0)
        if subprocess.run(["which", "cpio"], capture_output=True).returncode == 0:
            r = subprocess.run(["cpio", "-t"], input=img, capture_output=True)
            self.assertIn(b"kernel/firmware/acpi/" + self.pa.AML_NAME.encode(), r.stdout)


class EndToEnd(unittest.TestCase):
    def test_apply_registers_once_and_revert_cleans(self):
        root = make_root()
        r = run(root, "apply"); self.assertEqual(r.returncode, 0, r.stderr)
        self.assertTrue(os.path.exists(os.path.join(root, "boot/pulsaros-acpi-override.img")))
        c = conf(root)
        self.assertEqual(c.count("initrd=\\@\\boot\\pulsaros-acpi-override.img"), 2)  # main + submenu
        self.assertIn('options "boot=live components quiet"', c)  # recovery entry untouched
        self.assertIn('options "root=PARTUUID=5028fa50 rw add_efi_memmap"', c)  # stock sample entry untouched
        run(root, "apply")
        self.assertEqual(conf(root), c)  # idempotent
        run(root, "revert")
        self.assertNotIn("pulsaros-acpi-override", conf(root))
        self.assertFalse(os.path.exists(os.path.join(root, "boot/pulsaros-acpi-override.img")))

    def test_not_apple_does_nothing(self):
        root = make_root(vendor="Framework")
        run(root, "apply")
        self.assertEqual(conf(root), REFIND)
        self.assertFalse(os.path.exists(os.path.join(root, "boot/pulsaros-acpi-override.img")))

    def test_table_without_the_loop_does_nothing(self):
        root = make_root(tbl=table(loop=False))
        run(root, "apply")
        self.assertEqual(conf(root), REFIND)

    def test_already_patched_table_keeps_registration_without_rewriting(self):
        root = make_root()
        run(root, "apply")
        import importlib.machinery, importlib.util
        l = importlib.machinery.SourceFileLoader("pa", BIN); s = importlib.util.spec_from_loader("pa", l)
        m = importlib.util.module_from_spec(s); l.exec_module(m)
        open(os.path.join(root, "sys/firmware/acpi/tables/SSDT3"), "wb").write(m.patch_table(table()))
        r = run(root, "apply"); self.assertEqual(r.returncode, 0)
        self.assertEqual(conf(root).count("pulsaros-acpi-override"), 2)

    def test_initramfs_missing_means_entry_left_alone(self):
        root = make_root()
        os.remove(os.path.join(root, "boot/initramfs-linux.img"))
        run(root, "apply")
        self.assertEqual(conf(root), REFIND)

    def test_entry_of_another_root_is_left_alone(self):
        root = make_root()
        env = dict(os.environ, PULSAROS_APPLE_ACPI_ROOT=root, PULSAROS_APPLE_ACPI_ROOT_IDS="zzz")
        subprocess.run([sys.executable, BIN, "apply"], env=env, capture_output=True, text=True)
        self.assertEqual(conf(root), REFIND)

    def test_dry_run_changes_nothing(self):
        root = make_root()
        run(root, "apply", "--dry-run")
        self.assertEqual(conf(root), REFIND)
        self.assertFalse(os.path.exists(os.path.join(root, "boot/pulsaros-acpi-override.img")))


if __name__ == "__main__":
    unittest.main(verbosity=2)
