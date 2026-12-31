"""Dual-boot helper for the Pulsar OS installer: analyse a partition (read only) and shrink it.

analyze_partition() never writes anything. shrink_partition() is only called by the real installer
backend, after the user pressed Install on the final screen.

Supported for automatic shrinking: NTFS (Windows) and ext2/ext3/ext4 (Linux). Everything else
(macOS APFS/HFS+, BitLocker, LUKS, btrfs, ...) is reported as "not safe to resize automatically":
the installer then offers manual partitioning with GParted.
"""
import json
import re
import subprocess

GIB = 1024 ** 3
MIB = 1024 ** 2
MIN_PULSAR_BYTES = 25 * GIB


def _run(cmd, timeout=60, stdin=None):
    return subprocess.run(cmd, capture_output=True, text=True, timeout=timeout, input=stdin)


def _lsblk_bytes(path):
    try:
        return int(_run(["lsblk", "-b", "-n", "-d", "-o", "SIZE", path], 10).stdout.strip().splitlines()[0])
    except Exception:
        return 0


def _human_fs(fs):
    fs = (fs or "").lower()
    names = {
        "ntfs": "NTFS", "ext4": "ext4", "ext3": "ext3", "ext2": "ext2", "btrfs": "Btrfs", "xfs": "XFS",
        "vfat": "FAT32", "exfat": "exFAT", "apfs": "APFS", "hfsplus": "HFS+", "hfs": "HFS+",
        "crypto_luks": "LUKS (encrypted)", "bitlocker": "BitLocker (encrypted)", "swap": "swap",
    }
    return names.get(fs, fs.upper() if fs else "unknown")


def _not_resizable(fs):
    fs = (fs or "").lower()
    if fs in ("apfs", "hfsplus", "hfs"):
        return "macOS volumes (APFS/HFS+) cannot be resized safely from here. Use Disk Utility on macOS or GParted."
    if fs in ("bitlocker", "crypto_luks"):
        return "This partition is encrypted, so it cannot be resized automatically."
    if fs == "":
        return "The contents of this partition were not recognised."
    return f"{_human_fs(fs)} cannot be resized automatically."


def analyze_partition(part):
    """part: lsblk dict (needs "path" and "fstype"). Returns a dict, never raises.

    keys: ok (bool: can be shrunk), fs, size_b, used_b, max_give_b (bytes Pulsar OS can take), reason (why not).
    """
    path = part.get("path") or f"/dev/{part.get('name')}"
    fs = (part.get("fstype") or "").lower()
    info = {"ok": False, "fs": fs, "fs_name": _human_fs(fs), "path": path, "size_b": _lsblk_bytes(path),
            "used_b": 0, "max_give_b": 0, "reason": ""}
    try:
        if part.get("mountpoint") and not str(part.get("mountpoint")).startswith("/run/media"):
            info["reason"] = "This partition is in use by the live system."
            return info
        if fs == "ntfs":
            res = _run(["ntfsresize", "--info", "--no-progress-bar", path], 60)
            out = (res.stdout or "") + (res.stderr or "")
            m = re.search(r"You might resize at (\d+) bytes", out)
            if res.returncode != 0 or not m:
                low = out.lower()
                if "hibernat" in low or "fast restart" in low or "dirty" in low or "inconsisten" in low or "chkdsk" in low:
                    info["reason"] = ("Windows was not shut down completely (Fast Startup or hibernation). "
                                      "Start Windows, shut it down fully and try again, or use manual partitioning.")
                else:
                    info["reason"] = "The NTFS volume could not be checked safely. Use manual partitioning."
                return info
            min_fs = int(m.group(1))
            u = re.search(r"Space in use\s*:\s*(\d+) MB", out)
            info["used_b"] = int(u.group(1)) * MIB if u else min_fs
            # Windows needs breathing room: 5 % + 2 GiB above the minimum NTFS allows
            floor = int(min_fs * 1.05) + 2 * GIB
        elif fs in ("ext2", "ext3", "ext4"):
            res = _run(["dumpe2fs", "-h", path], 30)
            txt = res.stdout or ""
            bc = re.search(r"Block count:\s+(\d+)", txt)
            fb = re.search(r"Free blocks:\s+(\d+)", txt)
            bs = re.search(r"Block size:\s+(\d+)", txt)
            if res.returncode != 0 or not (bc and fb and bs):
                info["reason"] = "The filesystem could not be read. Use manual partitioning."
                return info
            used = (int(bc.group(1)) - int(fb.group(1))) * int(bs.group(1))
            info["used_b"] = used
            floor = int(used * 1.10) + 1 * GIB
        else:
            info["reason"] = _not_resizable(fs)
            return info
        give = (info["size_b"] - floor) // GIB * GIB
        if give < MIN_PULSAR_BYTES:
            info["reason"] = (f"Not enough free room: Pulsar OS needs at least {MIN_PULSAR_BYTES // GIB} GB "
                              f"and only {max(give, 0) // GIB} GB can be taken from this partition.")
            return info
        info["ok"] = True
        info["max_give_b"] = give
        return info
    except Exception as e:  # tools missing, timeouts, ...
        info["reason"] = f"Could not analyse this partition ({e.__class__.__name__}). Use manual partitioning."
        return info


def recommended_give_b(max_give_b):
    """Default amount for the slider: about half of what can be taken, between 25 and 128 GiB."""
    half = max_give_b // 2 // GIB * GIB
    return max(MIN_PULSAR_BYTES, min(half, 128 * GIB, max_give_b))


def _partition_geometry(disk_path, part_path):
    """(number, start_b, end_b) of part_path from parted, bytes."""
    num = re.search(r"(\d+)$", part_path).group(1)
    out = _run(["parted", "-m", "-s", disk_path, "unit", "B", "print"], 20).stdout
    for line in out.splitlines():
        f = line.rstrip(";").split(":")
        if len(f) >= 4 and f[0] == num:
            return int(num), int(f[1].rstrip("B")), int(f[2].rstrip("B"))
    raise RuntimeError(f"partition {part_path} not found in the partition table of {disk_path}")


def shrink_partition(disk_path, part_path, fs, give_b, log):
    """Shrink part_path (fs = 'ntfs' or ext2/3/4) so that give_b bytes become unallocated space after it.
    Returns (free_start_b, free_end_b): the unallocated region that now follows the partition.

    Order matters: filesystem first, partition table second. If the second step fails the filesystem is
    simply smaller than its partition, which is harmless. log(msg) receives progress lines.
    """
    fs = (fs or "").lower()
    num, start_b, end_b = _partition_geometry(disk_path, part_path)
    cur_b = end_b - start_b + 1
    give_b = (give_b // MIB) * MIB
    new_b = cur_b - give_b
    if new_b <= 0 or give_b < MIN_PULSAR_BYTES:
        raise RuntimeError("invalid shrink size")
    new_b = (new_b // MIB) * MIB                      # filesystem size, aligned
    new_end = start_b + new_b - 1

    log(f"Shrinking {part_path} ({fs}) from {cur_b // GIB} GB to {new_b // GIB} GB")
    if fs == "ntfs":
        r = _run(["ntfsresize", "--no-progress-bar", "-s", str(new_b), part_path], 3600, stdin="y\n")
        log((r.stdout or "").strip()[-400:])
        if r.returncode != 0:
            raise RuntimeError("ntfsresize failed: " + ((r.stderr or r.stdout or "").strip()[-300:]))
    elif fs in ("ext2", "ext3", "ext4"):
        r = _run(["e2fsck", "-f", "-y", part_path], 3600)
        if r.returncode not in (0, 1):
            raise RuntimeError("e2fsck found problems it could not fix: " + (r.stdout or "")[-300:])
        r = _run(["resize2fs", part_path, f"{new_b // 1024}K"], 3600)
        log((r.stdout or "").strip()[-300:])
        if r.returncode != 0:
            raise RuntimeError("resize2fs failed: " + ((r.stderr or r.stdout or "").strip()[-300:]))
    else:
        raise RuntimeError(f"{fs} cannot be shrunk automatically")

    r = _run(["parted", "---pretend-input-tty", disk_path, "unit", "B", "resizepart", str(num), f"{new_end}B"],
             120, stdin="Yes\nYes\n")
    log((r.stdout or "").strip()[-300:])
    if r.returncode != 0:
        raise RuntimeError("could not update the partition table: " + ((r.stderr or r.stdout or "").strip()[-300:]))
    _run(["partprobe", disk_path], 30)
    _run(["udevadm", "settle"], 60)
    return start_b + (new_b // MIB) * MIB, end_b      # (start, end) in bytes of the space freed after the partition
