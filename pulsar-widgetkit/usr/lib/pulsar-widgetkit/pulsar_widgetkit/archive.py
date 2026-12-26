# SPDX-License-Identifier: GPL-3.0-or-later
"""Packing and safe unpacking of .pulsarwidget files (a zip with one top-level folder named like the widget id).

Everything an untrusted archive can do wrong is rejected here, before a single byte is written to its destination:
path traversal (zip-slip), absolute paths, symlinks and other special files, executable files, hidden files,
encrypted or exotic entries, duplicate names, too many or too large files, compression bombs, odd extensions.
"""

from __future__ import annotations

import hashlib
import os
import re
import shutil
import stat
import tempfile
import zipfile
from pathlib import Path

MAX_ARCHIVE = 10 * 1024 * 1024
MAX_FILES = 200
MAX_FILE = 5 * 1024 * 1024
MAX_TOTAL = 20 * 1024 * 1024
MAX_MANIFEST = 64 * 1024
MAX_DEPTH = 6
MAX_PATH = 200
MAX_RATIO = 500          # uncompressed / compressed, for files bigger than 1 MiB
EPOCH = (1980, 1, 1, 0, 0, 0)
EXTENSION = ".pulsarwidget"

ALLOWED_SUFFIXES = {".js", ".mjs", ".json", ".svg", ".png", ".jpg", ".jpeg", ".webp", ".txt", ".md", ".css"}
ALLOWED_BARE = re.compile(r"(LICENSE|LICENCE|COPYING|NOTICE|AUTHORS|README)[A-Za-z0-9._-]*", re.ASCII)
COMPONENT = re.compile(r"[A-Za-z0-9_][A-Za-z0-9._@+-]{0,99}", re.ASCII)


class ArchiveError(Exception):
    """The package or archive breaks a rule; the message says which."""


def sha256_file(path: str | os.PathLike) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 16), b""):
            h.update(chunk)
    return h.hexdigest()


def check_relpath(rel: str, *, is_dir: bool = False) -> None:
    """Rules for one path inside the package (relative to the widget folder, '/'-separated)."""
    if not rel or len(rel) > MAX_PATH:
        raise ArchiveError(f"bad path length: {rel[:60]!r}")
    if rel.startswith("/") or "\\" in rel or "\x00" in rel or re.search(r"[\x00-\x1f\x7f]", rel):
        raise ArchiveError(f"unsafe path: {rel!r}")
    parts = rel.split("/")
    if len(parts) > MAX_DEPTH:
        raise ArchiveError(f"path nested too deep: {rel!r}")
    for part in parts:
        if part in ("", ".", "..") or not COMPONENT.fullmatch(part):
            raise ArchiveError(f"unsafe or unsupported file name: {rel!r}")
    if not is_dir:
        name = parts[-1]
        suffix = os.path.splitext(name)[1].lower()
        if suffix not in ALLOWED_SUFFIXES and not ALLOWED_BARE.fullmatch(name):
            raise ArchiveError(f"file type not allowed in a widget package: {rel!r} (allowed: {', '.join(sorted(ALLOWED_SUFFIXES))})")


# ---------------------------------------------------------------- folders

def collect_tree(folder: str | os.PathLike) -> list[tuple[str, Path]]:
    """Regular files of a widget folder as (relative path, absolute path), sorted. Symlinks are refused."""
    root = Path(folder)
    if root.is_symlink() or not root.is_dir():
        raise ArchiveError(f"not a folder: {folder}")
    out: list[tuple[str, Path]] = []
    total = 0
    for dirpath, dirnames, filenames in os.walk(root, followlinks=False):
        dirnames.sort()
        for name in sorted(dirnames + filenames):
            full = Path(dirpath) / name
            rel = full.relative_to(root).as_posix()
            st = os.lstat(full)
            if stat.S_ISLNK(st.st_mode):
                raise ArchiveError(f"symbolic links are not allowed: {rel}")
            if stat.S_ISDIR(st.st_mode):
                check_relpath(rel, is_dir=True)
                continue
            if not stat.S_ISREG(st.st_mode):
                raise ArchiveError(f"not a regular file: {rel}")
            check_relpath(rel)
            if st.st_size > MAX_FILE:
                raise ArchiveError(f"file too large ({st.st_size} bytes, limit {MAX_FILE}): {rel}")
            total += st.st_size
            out.append((rel, full))
    if len(out) > MAX_FILES:
        raise ArchiveError(f"too many files ({len(out)}, limit {MAX_FILES})")
    if total > MAX_TOTAL:
        raise ArchiveError(f"package too large ({total} bytes, limit {MAX_TOTAL})")
    if not any(rel == "widget.json" for rel, _ in out):
        raise ArchiveError("widget.json is missing")
    return sorted(out)


def pack_folder(folder: str | os.PathLike, widget_id: str, out_file: str | os.PathLike) -> str:
    """Writes a reproducible archive and returns its SHA-256.

    Same input, same bytes: entries are sorted, timestamps fixed at 1980-01-01, modes fixed at 0644, files are
    stored uncompressed (the hash does not depend on the zlib version) and no extra fields are written.
    """
    files = collect_tree(folder)
    out = Path(out_file)
    tmp = out.with_name(out.name + ".part")
    with zipfile.ZipFile(tmp, "w", zipfile.ZIP_STORED) as zf:
        for rel, full in files:
            info = zipfile.ZipInfo(f"{widget_id}/{rel}", EPOCH)
            info.compress_type = zipfile.ZIP_STORED
            info.create_system = 3
            info.external_attr = (stat.S_IFREG | 0o644) << 16
            zf.writestr(info, full.read_bytes())
    if tmp.stat().st_size > MAX_ARCHIVE:
        tmp.unlink()
        raise ArchiveError(f"archive larger than the {MAX_ARCHIVE} byte limit")
    os.replace(tmp, out)
    return sha256_file(out)


# ---------------------------------------------------------------- archives

def _open(path: str | os.PathLike) -> zipfile.ZipFile:
    p = Path(path)
    if not p.is_file() or p.is_symlink():
        raise ArchiveError(f"not a file: {path}")
    if p.stat().st_size > MAX_ARCHIVE:
        raise ArchiveError(f"archive larger than the {MAX_ARCHIVE} byte limit")
    try:
        return zipfile.ZipFile(p)
    except (zipfile.BadZipFile, OSError, NotImplementedError) as e:
        raise ArchiveError(f"not a valid archive: {e}") from e


def inspect_archive(path: str | os.PathLike) -> tuple[str, list[zipfile.ZipInfo]]:
    """Checks every entry and returns (widget id folder, file entries). Raises ArchiveError."""
    with _open(path) as zf:
        infos = zf.infolist()
        if not infos:
            raise ArchiveError("empty archive")
        if len(infos) > MAX_FILES * 2:
            raise ArchiveError(f"too many entries ({len(infos)})")
        top: str | None = None
        seen: set[str] = set()
        seen_folded: set[str] = set()
        files: list[zipfile.ZipInfo] = []
        total = 0
        for info in infos:
            name = info.filename
            is_dir = name.endswith("/")
            bare = name.rstrip("/")
            if not bare:
                raise ArchiveError(f"bad entry name: {name!r}")
            if name.startswith("/") or "\\" in name or ".." in bare.split("/") or ":" in bare.split("/")[0]:
                raise ArchiveError(f"unsafe path in archive: {name!r}")
            head, _, rest = bare.partition("/")
            if top is None:
                top = head
            elif head != top:
                raise ArchiveError(f"more than one top-level entry ({top!r}, {head!r}): the archive must contain a single folder named like the widget id")
            if bare in seen or bare.lower() in seen_folded:
                raise ArchiveError(f"duplicate entry: {name!r}")
            seen.add(bare)
            seen_folded.add(bare.lower())
            if info.flag_bits & 0x1:
                raise ArchiveError(f"encrypted entry: {name!r}")
            if info.compress_type not in (zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED):
                raise ArchiveError(f"unsupported compression in {name!r}")
            mode = info.external_attr >> 16 if info.create_system == 3 else 0
            kind = stat.S_IFMT(mode)
            if kind and kind not in (stat.S_IFREG, stat.S_IFDIR):
                raise ArchiveError(f"symbolic links and special files are not allowed: {name!r}")
            if is_dir:
                if kind == stat.S_IFREG:
                    raise ArchiveError(f"entry looks like a folder but is a file: {name!r}")
                if rest:
                    check_relpath(rest, is_dir=True)
                continue
            if kind == stat.S_IFDIR:
                raise ArchiveError(f"entry looks like a file but is a folder: {name!r}")
            if mode & 0o111:
                raise ArchiveError(f"executable files are not allowed: {name!r}")
            if not rest:
                raise ArchiveError(f"file outside the widget folder: {name!r}")
            check_relpath(rest)
            if info.file_size > MAX_FILE:
                raise ArchiveError(f"file too large ({info.file_size} bytes, limit {MAX_FILE}): {name!r}")
            if info.file_size > (1 << 20) and info.compress_size * MAX_RATIO < info.file_size:
                raise ArchiveError(f"suspicious compression ratio: {name!r}")
            total += info.file_size
            files.append(info)
        if len(files) > MAX_FILES:
            raise ArchiveError(f"too many files ({len(files)}, limit {MAX_FILES})")
        if total > MAX_TOTAL:
            raise ArchiveError(f"package too large when unpacked ({total} bytes, limit {MAX_TOTAL})")
        assert top is not None
        if not any(i.filename == f"{top}/widget.json" for i in files):
            raise ArchiveError("widget.json is missing at the top of the widget folder")
        return top, files


def read_member(path: str | os.PathLike, member: str, limit: int = MAX_MANIFEST) -> bytes:
    with _open(path) as zf:
        data = zf.open(member).read(limit + 1)
    if len(data) > limit:
        raise ArchiveError(f"{member} is larger than {limit} bytes")
    return data


def extract_archive(path: str | os.PathLike, staging_parent: str | os.PathLike) -> tuple[str, Path]:
    """Unpacks into a fresh directory under `staging_parent` and returns (widget id, <staging>/<id>).

    The caller removes the staging directory (the parent of the returned folder). Output is written with
    exclusive creation, normal permissions (0644/0755), and real byte counts are enforced while reading.
    """
    top, files = inspect_archive(path)
    Path(staging_parent).mkdir(parents=True, exist_ok=True)
    stage = Path(tempfile.mkdtemp(prefix="unpack-", dir=staging_parent))
    try:
        target = stage / top
        target.mkdir(mode=0o755)
        total = 0
        with _open(path) as zf:
            for info in files:
                rel = info.filename[len(top) + 1:]
                dest = target / rel
                resolved = dest.resolve()
                if target.resolve() not in resolved.parents:
                    raise ArchiveError(f"entry escapes the widget folder: {info.filename!r}")
                dest.parent.mkdir(parents=True, exist_ok=True, mode=0o755)
                written = 0
                with zf.open(info) as src, open(dest, "xb") as out:
                    while True:
                        chunk = src.read(1 << 16)
                        if not chunk:
                            break
                        written += len(chunk)
                        total += len(chunk)
                        if written > MAX_FILE or total > MAX_TOTAL:
                            raise ArchiveError(f"{info.filename!r} expands beyond the allowed size")
                        out.write(chunk)
                os.chmod(dest, 0o644)
        return top, target
    except BaseException:
        shutil.rmtree(stage, ignore_errors=True)
        raise
