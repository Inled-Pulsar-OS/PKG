# SPDX-License-Identifier: GPL-3.0-or-later
"""Optional detached signatures: gpg (.asc/.sig) and minisign (.minisig), both through their own command line.

A signature never replaces the SHA-256 check: it adds "who published this" on top of "these are the bytes".
Trust is explicit: the keys you list in config.json under "trustedKeys" (gpg fingerprints, minisign public keys).
"""

from __future__ import annotations

import os
import re
import shutil
import subprocess
from pathlib import Path


class SignatureError(Exception):
    pass


def _tool(env: str, name: str) -> str | None:
    return os.environ.get(env) or shutil.which(name)


def kind_of(sig: str | os.PathLike) -> str:
    s = str(sig).lower()
    if s.endswith(".minisig"):
        return "minisign"
    if s.endswith((".asc", ".sig", ".gpg")):
        return "gpg"
    raise SignatureError(f"unknown signature type: {sig} (use .asc/.sig for gpg or .minisig for minisign)")


def verify(archive: str | os.PathLike, sig: str | os.PathLike, trusted: dict) -> str:
    """Returns a description of who signed; raises SignatureError if it does not verify or the key is not trusted."""
    kind = kind_of(sig)
    if kind == "minisign":
        exe = _tool("PULSAR_WIDGET_MINISIGN", "minisign")
        if not exe:
            raise SignatureError("minisign is not installed")
        keys = trusted.get("minisign", [])
        for key in keys:
            r = subprocess.run([exe, "-V", "-q", "-m", str(archive), "-x", str(sig), "-P", key],
                               capture_output=True, text=True, timeout=30)
            if r.returncode == 0:
                return f"minisign key {key}"
        raise SignatureError("minisign signature is not valid for any trusted key" if keys else "no trusted minisign keys configured")
    exe = _tool("PULSAR_WIDGET_GPG", "gpg")
    if not exe:
        raise SignatureError("gpg is not installed")
    r = subprocess.run([exe, "--batch", "--no-tty", "--status-fd=1", "--verify", str(sig), str(archive)],
                       capture_output=True, text=True, timeout=60)
    fprs: list[str] = []
    good = False
    for line in r.stdout.splitlines():
        if line.startswith("[GNUPG:] GOODSIG"):
            good = True
        m = re.match(r"\[GNUPG:\] VALIDSIG (\S+)(?: \S+){7} (\S+)", line)
        if m:
            fprs += [m.group(1).upper(), m.group(2).upper()]
    if r.returncode != 0 or not good or not fprs:
        raise SignatureError("gpg: the signature is not valid")
    wanted = {k.replace(" ", "").upper() for k in trusted.get("gpg", [])}
    if not wanted:
        raise SignatureError("no trusted gpg fingerprints configured")
    for f in fprs:
        if f in wanted:
            return f"gpg key {f}"
    raise SignatureError(f"gpg: valid signature, but key {fprs[0]} is not in your trusted keys")


def sign(archive: str | os.PathLike, how: str, key: str) -> Path:
    """Creates <archive>.asc (gpg --detach-sign --armor, `key` is a key id) or <archive>.minisig (`key` is the secret key file)."""
    archive = Path(archive)
    if how == "gpg":
        exe = _tool("PULSAR_WIDGET_GPG", "gpg")
        if not exe:
            raise SignatureError("gpg is not installed")
        out = archive.with_name(archive.name + ".asc")
        out.unlink(missing_ok=True)
        r = subprocess.run([exe, "--batch", "--yes", "--armor", "--detach-sign", "-u", key, "-o", str(out), str(archive)],
                           capture_output=True, text=True, timeout=120)
    elif how == "minisign":
        exe = _tool("PULSAR_WIDGET_MINISIGN", "minisign")
        if not exe:
            raise SignatureError("minisign is not installed")
        out = archive.with_name(archive.name + ".minisig")
        r = subprocess.run([exe, "-S", "-s", key, "-m", str(archive), "-x", str(out)], capture_output=True, text=True, timeout=120)
    else:
        raise SignatureError(f"unknown signer {how!r}")
    if r.returncode != 0:
        raise SignatureError(f"{how} failed: {(r.stderr or r.stdout).strip()[:300]}")
    return out
