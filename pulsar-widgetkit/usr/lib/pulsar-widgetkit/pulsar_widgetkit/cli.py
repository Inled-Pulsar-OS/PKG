# SPDX-License-Identifier: GPL-3.0-or-later
"""The `pulsar-widget` command."""

from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import sys
import tempfile
import time
from pathlib import Path

from . import __version__, archive, catalog, core, net, package, paths, sigs, store
from .i18n import _
from .jsonschema_lite import validate as schema_validate

ID_RE = re.compile(r"[a-z0-9]+(\.[a-z0-9-]+)+", re.ASCII)
SHA_RE = re.compile(r"[0-9a-f]{64}", re.ASCII)


# What counts as "yes" at a prompt: the answers people actually type in the supported languages.
YES = {"y", "yes", "s", "si", "sí", "j", "ja", "o", "oui", "sim", "да", "д", "はい", "是", "نعم"}


class Fail(Exception):
    """A user-facing failure: printed as `error: ...`, exit status 1."""


def info(msg: str = "") -> None:
    print(msg)


def warn(msg: str) -> None:
    print(f"warning: {msg}", file=sys.stderr)


def confirm(question: str, assume_yes: bool) -> bool:
    if assume_yes:
        return True
    if not sys.stdin.isatty():
        raise Fail(_("Not a terminal: nothing was installed. Re-run with --yes to accept without asking."))
    try:
        return input(f"{question} [y/N] ").strip().lower() in YES
    except EOFError:
        return False


def require_id(value: str) -> str:
    if not ID_RE.fullmatch(value) or len(value) > core.LIMITS["id_max"]:
        raise Fail(f"{value!r} is not a valid widget id (reverse-DNS, lowercase, e.g. org.example.hello)")
    return value


# ---------------------------------------------------------------- init / link / validate / pack

def cmd_init(a) -> int:
    wid = a.id
    if not core.ID_V2.fullmatch(wid) or len(wid) > core.LIMITS["id_max"]:
        raise Fail(f"{wid!r} is not a valid widget id: use the reverse-DNS of a domain you control, lowercase (e.g. com.mydomain.clock)")
    template = paths.data_dir() / "templates" / "hello-widget" / "org.example.hello"
    if not template.is_dir():
        raise Fail(f"template not found at {template}")
    dest = Path(a.dir or ".") / wid
    if dest.exists():
        raise Fail(f"{dest} already exists")
    shutil.copytree(template, dest)
    mpath = dest / "widget.json"
    m = json.loads(mpath.read_text(encoding="utf-8"))
    m["id"] = wid
    if a.name:
        m["name"] = {"en": a.name}
    m["description"] = {"en": "Describe what your widget shows."}
    if a.author:
        m["author"] = a.author
    m["version"] = "0.1.0"
    mpath.write_text(json.dumps(m, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    info(_("Created {path}").format(path=dest))
    info(_("Next: `pulsar-widget link {path}` to try it in your desktop while you edit, `pulsar-widget validate {path}` to check it.").format(path=dest))
    return 0


def _folder_arg(p: str | None) -> Path:
    folder = Path(p or ".")
    if not folder.is_dir():
        raise Fail(f"not a folder: {folder}")
    return folder


def cmd_link(a) -> int:
    folder = _folder_arg(a.folder).resolve()
    rep = package.validate_folder(folder, check_name=False)
    if not rep.ok:
        _print_report(rep)
        raise Fail("fix the errors first")
    wid = rep.manifest["id"]
    link = paths.user_dir() / wid
    paths.user_dir().mkdir(parents=True, exist_ok=True)
    if link.is_symlink():
        if link.resolve() == folder:
            info(f"{wid} is already linked to {folder}")
            return 0
        raise Fail(f"{link} is already a link to {link.resolve()}; run `pulsar-widget unlink {wid}` first")
    if link.exists():
        raise Fail(f"{link} already exists (installed package); remove it first")
    os.symlink(folder, link)
    info(f"{link} -> {folder}")
    info(_("Place it from Edit Widgets… in the Notification Centre, or: pulsar-widget enable {id}").format(id=wid))
    info(_("Changes you save are picked up by the host within about a second. `pulsar-widget reload {id}` forces it.").format(id=wid))
    return 0


def cmd_unlink(a) -> int:
    link = paths.user_dir() / require_id(a.id)
    if not link.is_symlink():
        raise Fail(f"{link} is not a development link")
    link.unlink()
    info(f"removed {link}")
    return 0


def _print_report(rep: package.Report) -> None:
    for e in rep.errors:
        print(f"error: {e}", file=sys.stderr)
    for w in rep.warnings:
        print(f"warning: {w}", file=sys.stderr)


def _resolve_validate_target(target: str) -> tuple[package.Report, list]:
    """Returns (report, cleanups). Accepts a folder, a widget.json, or a .pulsarwidget."""
    p = Path(target)
    cleanups: list = []
    if p.is_file() and p.name == "widget.json":
        p = p.parent
    if p.is_dir():
        return package.validate_folder(p, strict=True, check_name=True), cleanups
    if p.is_file():
        rep = package.Report()
        try:
            top, tree = archive.extract_archive(p, paths.cache_dir() / "staging")
        except archive.ArchiveError as e:
            rep.errors.append(str(e))
            return rep, cleanups
        cleanups.append(tree.parent)
        rep = package.validate_folder(tree, strict=True, expect_id=top)
        return rep, cleanups
    raise Fail(f"no such folder or file: {target}")


def cmd_validate(a) -> int:
    rep, cleanups = _resolve_validate_target(a.target)
    try:
        failed = bool(rep.errors) or (a.warnings_as_errors and bool(rep.warnings))
        if a.json:
            norm = rep.normalized or {}
            print(json.dumps({"ok": not failed, "id": (rep.manifest or {}).get("id") if isinstance(rep.manifest, dict) else None,
                              "version": norm.get("version"), "errors": rep.errors, "warnings": rep.warnings}, indent=2))
        else:
            _print_report(rep)
            if not failed:
                m = rep.manifest or {}
                info(f"OK  {m.get('id')} {m.get('version', '')}  (apiVersion {rep.result['apiVersion']})".rstrip())
                perms = (rep.normalized or {}).get("permissions", [])
                if perms:
                    info(_("Permissions it asks for:"))
                    for line in package.format_permissions(perms):
                        info(line)
            else:
                print(f"FAILED: {len(rep.errors)} error(s), {len(rep.warnings)} warning(s)", file=sys.stderr)
        return 1 if failed else 0
    finally:
        for c in cleanups:
            shutil.rmtree(c, ignore_errors=True)


def cmd_pack(a) -> int:
    folder = _folder_arg(a.folder)
    rep = package.validate_folder(folder, strict=True)
    _print_report(rep)
    if not rep.ok or (a.warnings_as_errors and rep.warnings):
        raise Fail("not packing: fix the problems above")
    norm = rep.normalized
    if norm["apiVersion"] != 2:
        warn("packing a legacy (spec 1) widget; a v2 manifest is needed for the catalogue")
    wid = norm["id"]
    version = norm["version"] or "0.0.0"
    out_dir = Path(a.output or ".")
    out_dir.mkdir(parents=True, exist_ok=True)
    out = out_dir / f"{wid}-{version}{archive.EXTENSION}"
    digest = archive.pack_folder(folder, wid, out)
    (out_dir / f"{out.name}.sha256").write_text(f"{digest}  {out.name}\n", encoding="utf-8")
    info(f"{out}")
    info(f"sha256 {digest}")
    if a.sign:
        if not a.key:
            raise Fail("--sign needs --key (a gpg key id, or the minisign secret key file)")
        try:
            sig = sigs.sign(out, a.sign, a.key)
        except sigs.SignatureError as e:
            raise Fail(str(e)) from e
        info(f"signature {sig}")
    return 0


# ---------------------------------------------------------------- install

def _trusted() -> dict:
    t = store.config().get("trustedKeys")
    return t if isinstance(t, dict) else {}


def _download(url: str, name: str, limit: int, tmp: Path) -> Path:
    try:
        data = net.fetch(url, limit)
    except net.FetchError as e:
        raise Fail(str(e)) from e
    dest = tmp / name
    dest.write_bytes(data)
    return dest


def _installed_version(wid: str) -> str | None:
    d = paths.user_dir() / wid
    if not (d / "widget.json").is_file():
        return None
    m, _p = store.load_manifest(d)
    return m.get("version") if isinstance(m, dict) else None


def _swap_in(staged: Path, wid: str) -> None:
    """Puts the validated folder in the user's package directory with at most a moment where the old one is renamed."""
    root = paths.user_dir()
    root.mkdir(parents=True, exist_ok=True)
    new = root / f".{wid}.new"
    old = root / f".{wid}.old"
    for leftover in (new, old):
        if leftover.is_symlink():
            leftover.unlink()
        elif leftover.exists():
            shutil.rmtree(leftover)
    package.copy_tree(staged, new)
    final = root / wid
    if final.is_symlink():
        raise Fail(f"{final} is a development link (pulsar-widget unlink {wid}); not replacing it")
    try:
        if final.exists():
            os.replace(final, old)
        os.replace(new, final)
    except OSError as e:
        if old.exists() and not final.exists():
            os.replace(old, final)
        raise Fail(f"could not install into {final}: {e}") from e
    shutil.rmtree(old, ignore_errors=True)


def cmd_install(a) -> int:
    src = a.source
    tmp = Path(tempfile.mkdtemp(prefix="install-", dir=_ensure(paths.cache_dir())))
    try:
        return _install(a, src, tmp)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


def _ensure(p: Path) -> Path:
    p.mkdir(parents=True, exist_ok=True)
    return p


def _install(a, src: str, tmp: Path) -> int:
    expected_sha = a.sha256.lower() if a.sha256 else None
    if expected_sha and not SHA_RE.fullmatch(expected_sha):
        raise Fail("--sha256 must be 64 hexadecimal characters")
    source_desc = src
    want_id: str | None = None
    want_version: str | None = None
    sig_path: Path | None = Path(a.sig) if a.sig else None
    origin = {"type": "file", "ref": os.path.abspath(src)}
    staged: Path
    archive_path: Path | None = None

    if os.path.isdir(src):
        staged_src = Path(src)
        rep = package.validate_folder(staged_src, strict=True)
        _print_report(rep)
        if not rep.ok:
            raise Fail("the folder has errors")
        wid = rep.manifest["id"]
        staged = tmp / "folder" / wid
        package.copy_tree(staged_src, staged)
        origin = {"type": "folder", "ref": os.path.abspath(src)}
        digest = None
    else:
        if src.startswith(("https://", "http://")):
            if not expected_sha:
                raise Fail("installing from a URL needs --sha256 <hash> (the hash is how the download is verified)")
            archive_path = _download(src, "download" + archive.EXTENSION, archive.MAX_ARCHIVE, tmp)
            origin = {"type": "url", "ref": src}
        elif os.path.isfile(src):
            archive_path = Path(src)
        elif ID_RE.fullmatch(src):
            try:
                w, release, idx_url = catalog.find(src, a.version)
            except catalog.CatalogError as e:
                raise Fail(str(e)) from e
            want_id, want_version = w["id"], release["version"]
            expected_sha = release["sha256"]
            url = catalog.release_url(release, idx_url)
            info(_("Downloading {id} {version} from {url}").format(id=want_id, version=want_version, url=url))
            archive_path = _download(url, "download" + archive.EXTENSION, archive.MAX_ARCHIVE, tmp)
            if release.get("signature") and not sig_path:
                sig_url = net.join(idx_url, release["signature"])
                sig_path = _download(sig_url, "download" + archive.EXTENSION + (".minisig" if sig_url.endswith(".minisig") else ".asc"), 64 * 1024, tmp)
            origin = {"type": "catalog", "ref": idx_url, "url": url}
            source_desc = f"{src} ({idx_url})"
        else:
            raise Fail(f"{src!r} is not a folder, a file, an https:// URL or a widget id")
        digest = archive.sha256_file(archive_path)
        if expected_sha and digest != expected_sha:
            raise Fail(f"SHA-256 mismatch: expected {expected_sha}, got {digest}. Nothing was installed.")
        # signature
        require = a.require_signature or bool(store.config().get("requireSignature"))
        if sig_path:
            try:
                who = sigs.verify(archive_path, sig_path, _trusted())
                info(_("Signature OK: {who}").format(who=who))
            except sigs.SignatureError as e:
                raise Fail(f"signature check failed: {e}") from e
        elif require:
            raise Fail("a valid signature is required (config requireSignature / --require-signature) and none was found")
        try:
            wid, staged = archive.extract_archive(archive_path, tmp / "x")
        except archive.ArchiveError as e:
            raise Fail(f"rejected archive: {e}") from e
        rep = package.validate_folder(staged, strict=False, expect_id=wid)
        _print_report(rep)
        if not rep.ok:
            raise Fail("the package has errors; nothing was installed")

    norm = rep.normalized
    if want_id and wid != want_id:
        raise Fail(f"the catalogue promised {want_id} but the archive contains {wid}")
    if want_version and norm["version"] != want_version:
        raise Fail(f"the catalogue promised version {want_version} but the archive contains {norm['version']}")
    if norm["apiVersion"] not in core.SUPPORTED_API:
        raise Fail(f"unsupported apiVersion {norm['apiVersion']}")

    previous = _installed_version(wid)
    if previous and norm["version"] and not a.force:
        cmp = core.compare_versions(norm["version"], previous)
        if cmp == 0:
            info(_("{id} {version} is already installed (use --force to reinstall).").format(id=wid, version=previous))
            return 0
        if cmp == -1:
            raise Fail(f"{wid} {previous} is installed and {norm['version']} is older: use --force to downgrade")
    sysd = paths.system_dir() / wid
    if (sysd / "widget.json").is_file():
        warn(f"{wid} is also installed system-wide; your copy will take precedence")

    show_summary(norm, source_desc, digest, previous)
    old_consent = store.consent_record(wid) or {}
    new_perms = [p for p in norm["permissions"] if p["raw"] not in set(old_consent.get("permissions", []))]
    if previous and new_perms and old_consent:
        info(_("This update asks for permissions it did not have before:"))
        for line in package.format_permissions(new_perms):
            info(line)
    if not confirm(_("Install {name} {version}?").format(name=core.localized(norm["name"], _langs(), wid), version=norm["version"] or ""), a.yes):
        info(_("Cancelled. Nothing was installed."))
        return 1
    _swap_in(staged, wid)
    store.set_consent(wid, [p["raw"] for p in norm["permissions"]], norm["version"] or "", "cli", digest)
    store.set_installed(wid, {"version": norm["version"], "installedAt": store.now_iso(), "sha256": digest, "origin": origin})
    info(_("Installed {id} {version} in {path}").format(id=wid, version=norm["version"] or "", path=paths.user_dir() / wid))
    info(_("Place it: pulsar-widget enable {id}   (or Edit Widgets… in the Notification Centre)").format(id=wid))
    return 0


def _langs() -> list[str]:
    langs = [os.environ.get(v, "") for v in ("LANGUAGE", "LC_ALL", "LC_MESSAGES", "LANG")]
    out: list[str] = []
    for item in langs:
        out += [x for x in item.split(":") if x]
    return out


def show_summary(norm: dict, source: str, digest: str | None, previous: str | None) -> None:
    name = core.localized(norm["name"], _langs(), norm["id"])
    info("")
    info(f"  {name}  {norm['version'] or ''}" + (f"   (replaces {previous})" if previous else ""))
    desc = core.localized(norm.get("description") or "", _langs(), "")
    if desc:
        info(f"  {desc}")
    info(f"  id       {norm['id']}")
    info(f"  author   {norm.get('author') or '-'}    license {norm.get('license') or '-'}")
    where = [h for h, v in norm["hosts"].items() if v]
    info(f"  places   {', '.join(where) or '-'}")
    info(f"  source   {source}")
    if digest:
        info(f"  sha256   {digest}")
    info("  " + _("Permissions it asks for:"))
    for line in package.format_permissions(norm["permissions"], "    "):
        info(line)
    if any(p.get("risk") == "high" for p in norm["permissions"]):
        info("  " + _("Widgets are trusted code that runs inside your desktop shell, with your privileges. Install it only if you trust its author."))
    else:
        info("  " + _("Widgets run inside your desktop shell with your privileges; permissions are declared and shown, not sandboxed."))
    info("")


# ---------------------------------------------------------------- remove / list / info / search / update

def cmd_remove(a) -> int:
    wid = require_id(a.id)
    d = paths.user_dir() / wid
    if not d.exists() and not d.is_symlink():
        if (paths.system_dir() / wid / "widget.json").is_file():
            raise Fail(f"{wid} comes from a system package: remove it with your package manager (pacman -R / apt remove)")
        raise Fail(f"{wid} is not installed")
    if not confirm(_("Remove {id}?").format(id=wid), a.yes):
        info(_("Cancelled."))
        return 1
    for host in ("desktop", "nc"):
        try:
            store.place(wid, host, False)
        except (store.GSettingsError, ValueError, SyntaxError):
            pass
    if d.is_symlink():
        d.unlink()
    else:
        shutil.rmtree(d)
    store.revoke_consent(wid)
    store.set_installed(wid, None)
    if a.purge:
        for r in store.purge_widget_data(wid):
            info(f"deleted {r}")
    info(_("Removed {id}").format(id=wid))
    return 0


def _rows() -> list[dict]:
    rows = []
    for wid, (folder, where) in sorted(store.package_dirs().items()):
        m, problem = store.load_manifest(folder)
        res = core.validate_manifest(m, folder.name) if m is not None else None
        norm = res["normalized"] if res and res["ok"] else None
        rows.append({
            "id": wid, "from": where + (" (link)" if folder.is_symlink() else ""),
            "version": (m or {}).get("version") if isinstance(m, dict) else None,
            "apiVersion": res["apiVersion"] if res else None, "valid": bool(res and res["ok"]),
            "problem": problem or (res["errors"][0]["message"] if res and res["errors"] else None),
            "path": str(folder), "placement": store.placement(wid),
            "name": core.localized(norm["name"], _langs(), wid) if norm else wid,
        })
    return rows


def cmd_list(a) -> int:
    rows = _rows()
    if a.json:
        print(json.dumps(rows, indent=2))
        return 0
    if not rows:
        info(_("No widgets installed."))
        return 0
    w = max(len(r["id"]) for r in rows)
    for r in rows:
        state = ",".join(r["placement"]) or "-"
        flag = "" if r["valid"] else f"  INVALID: {r['problem']}"
        info(f"{r['id']:<{w}}  {str(r['version'] or '?'):<10} api{r['apiVersion'] or '?'}  {r['from']:<14} placed: {state}{flag}")
    return 0


def _consent_state(wid: str, perms: list[dict], where: str) -> str:
    if not perms:
        return _("no permissions to grant")
    if where == "system":
        return _("system package (trusted)")
    rec = store.consent_record(wid)
    approved = set((rec or {}).get("permissions", []))
    if rec and all(p["raw"] in approved for p in perms):
        return _("granted {when}").format(when=rec.get("grantedAt", ""))
    return _("NOT granted: run `pulsar-widget grant {id}`").format(id=wid)


def cmd_info(a) -> int:
    t = a.target
    where = "folder"
    folder: Path | None = None
    if Path(t).is_dir():
        folder = Path(t)
    elif ID_RE.fullmatch(t) and t in store.package_dirs():
        folder, where = store.package_dirs()[t]
    elif Path(t).is_file():
        top, tree = archive.extract_archive(t, paths.cache_dir() / "staging")
        try:
            return _info_folder(tree, "archive", top)
        finally:
            shutil.rmtree(tree.parent, ignore_errors=True)
    elif ID_RE.fullmatch(t):
        try:
            w, r, url = catalog.find(t)
        except catalog.CatalogError as e:
            raise Fail(str(e)) from e
        info(f"{w['id']}  {r['version']}  (catalogue {url})")
        info(f"  {core.localized(w['name'], _langs())}: {core.localized(w.get('description', ''), _langs())}")
        info(f"  author {w.get('author', '-')}   license {w.get('license', '-')}   size {r['size']} bytes   sha256 {r['sha256']}")
        info("  " + _("Permissions it asks for:"))
        for line in package.format_permissions([core.parse_permission(x) for x in r.get("permissions", [])], "    "):
            info(line)
        return 0
    else:
        raise Fail(f"no such widget, folder or file: {t}")
    return _info_folder(folder, where, folder.name)


def _info_folder(folder: Path, where: str, wid: str) -> int:
    m, problem = store.load_manifest(folder)
    if problem:
        raise Fail(problem)
    res = core.validate_manifest(m)
    if not res["ok"]:
        for e in res["errors"]:
            print(f"error: {e['path']}: {e['message']}", file=sys.stderr)
        return 1
    n = res["normalized"]
    info(f"{core.localized(n['name'], _langs(), wid)}  {n['version'] or ''}   [{n['id']}]")
    d = core.localized(n.get("description") or "", _langs())
    if d:
        info(f"  {d}")
    info(f"  apiVersion {n['apiVersion']}   author {n.get('author') or '-'}   license {n.get('license') or '-'}   homepage {n.get('homepage') or '-'}")
    dk = n["hosts"]["desktop"]
    nc = n["hosts"]["nc"]
    info(f"  desktop: {dk['size'] if dk else 'no'}{' sizes ' + str(dk['sizes']) if dk and len(dk['sizes']) > 1 else ''}   nc: {nc['kind'] + ' ' + str(nc['size']) if nc else 'no'}   refresh every {n['refreshInterval']} s")
    info(f"  location {folder}  ({where})")
    if n["settings"]:
        info("  settings: " + ", ".join(f"{s['key']} ({s['type']})" for s in n["settings"]))
    info("  " + _("Permissions it asks for:"))
    for line in package.format_permissions(n["permissions"], "    "):
        info(line)
    if where in ("user", "system"):
        info("  consent: " + _consent_state(n["id"], n["permissions"], where))
        info("  placed:  " + (", ".join(store.placement(n["id"])) or "-"))
        rec = store.installed_record(n["id"])
        if rec:
            info(f"  installed {rec.get('installedAt')} from {rec.get('origin', {}).get('ref')}")
    return 0


def cmd_search(a) -> int:
    hits = catalog.search(a.term)
    if not hits:
        info(_("Nothing found."))
        return 1
    for w, r, _url in hits:
        info(f"{w['id']}  {r['version']}  {core.localized(w['name'], _langs())}: {core.localized(w.get('description', ''), _langs())}")
    return 0


def cmd_update(a) -> int:
    ids = [require_id(i) for i in a.ids]
    mine = [wid for wid, (_f, where) in store.package_dirs().items() if where == "user" and not (paths.user_dir() / wid).is_symlink()]
    targets = ids or mine
    if ids:
        for wid in ids:
            if wid not in mine:
                raise Fail(f"{wid} is not one of your installed widgets")
    pending = []
    for wid in targets:
        current = _installed_version(wid)
        try:
            w, r, url = catalog.find(wid)
        except catalog.CatalogError as e:
            info(f"{wid}: {e}")
            continue
        if current and core.compare_versions(r["version"], current) == 1:
            pending.append((wid, current, r["version"]))
            info(f"{wid}: {current} -> {r['version']}")
        else:
            info(f"{wid}: up to date ({current})")
    if a.check or not pending or not (ids or a.all):
        if pending and not a.check:
            info(_("Run `pulsar-widget update --all` or `pulsar-widget update <id>` to install them."))
        return 0 if not pending else (2 if a.check else 0)
    rc = 0
    for wid, _cur, _new in pending:
        ns = argparse.Namespace(source=wid, yes=a.yes, force=False, sha256=None, sig=None, version=None, require_signature=a.require_signature)
        rc |= cmd_install(ns)
    return rc


# ---------------------------------------------------------------- enable / disable / reload / grant

def _installed_or_fail(wid: str) -> tuple[Path, str]:
    require_id(wid)
    pk = store.package_dirs()
    if wid not in pk:
        raise Fail(f"{wid} is not installed")
    return pk[wid]


def cmd_enable(a, on: bool = True) -> int:
    folder, where = _installed_or_fail(a.id)
    m, _p = store.load_manifest(folder)
    res = core.validate_manifest(m, folder.name)
    if on and not res["ok"]:
        raise Fail(f"{a.id} is invalid: {res['errors'][0]['message']}")
    hosts = ["desktop", "nc"] if a.host == "all" else [a.host]
    if on:
        for h in list(hosts):
            if not (res["normalized"]["hosts"].get(h)):
                if a.host != "all":
                    raise Fail(f"{a.id} does not declare the {h} host")
                hosts.remove(h)
        norm = res["normalized"]
        if where == "user" and norm["permissions"] and norm["apiVersion"] >= 2 and "NOT granted" in _consent_state(a.id, norm["permissions"], where):
            warn(f"{a.id} has no recorded consent for its permissions: its host APIs stay off until you run `pulsar-widget grant {a.id}`")
    try:
        for h in hosts:
            store.place(a.id, h, on)
    except (store.GSettingsError, ValueError, SyntaxError) as e:
        raise Fail(f"could not change the placement: {e}") from e
    info(f"{'enabled' if on else 'disabled'} {a.id} on: {', '.join(hosts) or '-'}")
    return 0


def cmd_reload(a) -> int:
    ids = [a.id] if a.id else [wid for wid, (_f, where) in store.package_dirs().items() if where == "user"]
    n = 0
    for wid in ids:
        folder, _w = _installed_or_fail(wid)
        os.utime(folder / "widget.json")
        n += 1
    info(f"touched {n} widget(s); the host rebuilds them within about a second")
    return 0


def cmd_grant(a) -> int:
    folder, where = _installed_or_fail(a.id)
    m, _p = store.load_manifest(folder)
    res = core.validate_manifest(m, folder.name)
    if not res["ok"]:
        raise Fail(f"{a.id} is invalid")
    norm = res["normalized"]
    if where == "system":
        info(_("System packages are trusted by installation: nothing to grant."))
        return 0
    info(f"{a.id} {norm['version'] or ''}")
    for line in package.format_permissions(norm["permissions"], "  "):
        info(line)
    if not confirm(_("Grant these permissions?"), a.yes):
        info(_("Cancelled."))
        return 1
    store.set_consent(a.id, [p["raw"] for p in norm["permissions"]], norm["version"] or "", "grant")
    info(_("Granted. `pulsar-widget reload {id}` applies it now.").format(id=a.id))
    return 0


def cmd_revoke(a) -> int:
    _installed_or_fail(a.id)
    store.revoke_consent(a.id)
    info(f"revoked consent for {a.id}")
    return 0


# ---------------------------------------------------------------- settings

def _parse_value(d: dict, text: str):
    t = d["type"]
    if t == "bool":
        low = text.lower()
        if low in ("1", "true", "yes", "on"):
            return True
        if low in ("0", "false", "no", "off"):
            return False
        raise Fail(f"{d['key']}: expected true or false")
    try:
        if t == "int":
            return int(text)
        if t == "number":
            return float(text)
    except ValueError as e:
        raise Fail(f"{d['key']}: {text!r} is not a number") from e
    return text


def cmd_settings(a) -> int:
    folder, _w = _installed_or_fail(a.id)
    m, _p = store.load_manifest(folder)
    res = core.validate_manifest(m, folder.name)
    if not res["ok"]:
        raise Fail(f"{a.id} is invalid")
    defs = res["normalized"]["settings"]
    if not defs:
        raise Fail(f"{a.id} declares no settings")
    stored = store.read_json(store.settings_file(a.id), {})
    stored = stored if isinstance(stored, dict) else {}
    by_key = {d["key"]: d for d in defs}
    if a.action == "list":
        values = core.resolve_settings(defs, stored)["values"]
        for d in defs:
            mark = "" if values[d["key"]] == d["default"] else "  (changed)"
            info(f"{d['key']} = {json.dumps(values[d['key']], ensure_ascii=False)}   [{d['type']}]  {core.localized(d['label'], _langs())}{mark}")
        return 0
    if a.action == "reset":
        if a.key:
            if a.key not in by_key:
                raise Fail(f"unknown setting {a.key!r}")
            stored.pop(a.key, None)
        else:
            stored = {}
        store.write_settings(a.id, stored)
        info("reset")
        return 0
    if not a.key or a.key not in by_key:
        raise Fail(f"unknown setting {a.key!r}; known: {', '.join(by_key)}")
    d = by_key[a.key]
    if a.action == "get":
        info(json.dumps(core.resolve_settings(defs, stored)["values"][a.key], ensure_ascii=False))
        return 0
    if a.value is None:
        raise Fail("set needs a value")
    res2 = core.coerce_setting(d, _parse_value(d, a.value))
    if not res2["ok"]:
        raise Fail(f"{a.key}: {res2['error']}")
    stored[a.key] = res2["value"]
    store.write_settings(a.id, stored)
    info(f"{a.key} = {json.dumps(res2['value'], ensure_ascii=False)}")
    return 0


# ---------------------------------------------------------------- catalogue tools

def cmd_index(a) -> int:
    d = Path(a.directory)
    if not d.is_dir():
        raise Fail(f"not a folder: {d}")
    entries = []
    for f in sorted(d.glob(f"*{archive.EXTENSION}")):
        try:
            top, _files = archive.inspect_archive(f)
            tree_top, tree = archive.extract_archive(f, paths.cache_dir() / "staging")
        except archive.ArchiveError as e:
            raise Fail(f"{f.name}: {e}") from e
        try:
            rep = package.validate_folder(tree, strict=True, expect_id=top)
        finally:
            shutil.rmtree(tree.parent, ignore_errors=True)
        if not rep.ok:
            _print_report(rep)
            raise Fail(f"{f.name}: invalid package")
        n = rep.normalized
        if n["apiVersion"] != 2:
            raise Fail(f"{f.name}: only apiVersion 2 packages go in a catalogue")
        name = f.name if not a.base_url else a.base_url.rstrip("/") + "/" + f.name
        release = {
            "version": n["version"], "apiVersion": 2, "url": name, "sha256": archive.sha256_file(f), "size": f.stat().st_size,
            "hosts": [h for h, v in n["hosts"].items() if v], "permissions": [p["raw"] for p in n["permissions"]],
            "released": time.strftime("%Y-%m-%d", time.gmtime(f.stat().st_mtime)),
        }
        m = rep.manifest
        if "minApi" in m:
            release["minApi"] = m["minApi"]
        for suffix in (".asc", ".minisig"):
            sig = f.with_name(f.name + suffix)
            if sig.is_file():
                release["signature"] = sig.name if not a.base_url else a.base_url.rstrip("/") + "/" + sig.name
        entries.append({
            "id": n["id"], "name": n["name"], "description": n.get("description"), "author": n.get("author"),
            "license": n.get("license"), "homepage": n.get("homepage"), "category": n["category"], "release": release,
        })
    idx = catalog.build_index(entries, a.name)
    errors = schema_validate(idx, catalog.index_schema())
    if errors:
        raise Fail(f"generated index is invalid: {errors[0]}")
    out = Path(a.output)
    out.write_text(json.dumps(idx, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    info(f"wrote {out}: {len(idx['widgets'])} widget(s). Nothing was uploaded; publish the folder yourself.")
    return 0


def cmd_catalog(a) -> int:
    cfg = store.config()
    urls = cfg.get("catalogs") if isinstance(cfg.get("catalogs"), list) else []
    if a.action == "list":
        for u in catalog.catalogs():
            info(u)
        return 0
    if not a.url:
        raise Fail("this needs a URL")
    if a.action == "add":
        try:
            net.check_url(a.url) if "://" in a.url and not a.url.startswith("file://") else None
        except net.FetchError as e:
            raise Fail(str(e)) from e
        if a.url not in urls:
            urls.append(a.url)
    else:
        urls = [u for u in urls if u != a.url]
    cfg["catalogs"] = urls
    store.write_json(paths.config_dir() / "config.json", cfg)
    info("ok")
    return 0


def cmd_verify(a) -> int:
    digest = archive.sha256_file(a.archive)
    info(f"sha256 {digest}")
    if a.sha256 and a.sha256.lower() != digest:
        raise Fail("SHA-256 does not match")
    try:
        top, files = archive.inspect_archive(a.archive)
    except archive.ArchiveError as e:
        raise Fail(f"rejected: {e}") from e
    info(f"structure OK: {top}, {len(files)} file(s)")
    if a.sig:
        try:
            info("signature OK: " + sigs.verify(a.archive, a.sig, _trusted()))
        except sigs.SignatureError as e:
            raise Fail(str(e)) from e
    return 0


# ---------------------------------------------------------------- parser

# Command-line help stays in English on purpose (it is developer documentation shared with the docs);
# what people read while using the tool (prompts, summaries, permission texts) is translated.
def build_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(prog="pulsar-widget", description=("Create, check, pack, install and manage Pulsar WidgetKit widgets."))
    p.add_argument("--version", action="version", version=f"pulsar-widget {__version__} (WidgetKit API {core.API_MAJOR}.{core.API_MINOR})")
    sub = p.add_subparsers(dest="cmd", metavar="COMMAND")

    def add(name, fn, help, **kw):
        sp = sub.add_parser(name, help=help, description=help, **kw)
        sp.set_defaults(fn=fn)
        return sp

    s = add("init", cmd_init, ("create a new widget from the template"))
    s.add_argument("id")
    s.add_argument("--name")
    s.add_argument("--author")
    s.add_argument("--dir", help=("where to create the folder (default: here)"))
    s = add("link", cmd_link, ("make a folder show up as an installed widget while you develop it"))
    s.add_argument("folder", nargs="?")
    s = add("unlink", cmd_unlink, ("remove a development link"))
    s.add_argument("id")
    s = add("validate", cmd_validate, ("check a folder, widget.json or .pulsarwidget"))
    s.add_argument("target", nargs="?", default=".")
    s.add_argument("--json", action="store_true")
    s.add_argument("-W", "--warnings-as-errors", action="store_true")
    s = add("pack", cmd_pack, ("build a reproducible .pulsarwidget and print its SHA-256"))
    s.add_argument("folder", nargs="?")
    s.add_argument("-o", "--output", help=("output folder (default: here)"))
    s.add_argument("-W", "--warnings-as-errors", action="store_true")
    s.add_argument("--sign", choices=("gpg", "minisign"))
    s.add_argument("--key", help=("gpg key id, or the minisign secret key file"))
    s = add("install", cmd_install, ("install from a folder, a .pulsarwidget, an https URL (with --sha256) or a catalogue id"))
    s.add_argument("source")
    s.add_argument("-y", "--yes", action="store_true", help=("do not ask for confirmation"))
    s.add_argument("--force", action="store_true", help=("reinstall the same version or downgrade"))
    s.add_argument("--sha256", help=("expected SHA-256 of the archive (required for URLs)"))
    s.add_argument("--sig", help=("detached signature (.asc/.sig for gpg, .minisig for minisign)"))
    s.add_argument("--version", dest="version", help=("catalogue ids: install this version"))
    s.add_argument("--require-signature", action="store_true")
    s = add("remove", cmd_remove, ("remove an installed widget"), aliases=["uninstall"])
    s.add_argument("id")
    s.add_argument("-y", "--yes", action="store_true")
    s.add_argument("--purge", action="store_true", help=("also delete its settings and storage"))
    s = add("list", cmd_list, ("list installed widgets"), aliases=["ls"])
    s.add_argument("--json", action="store_true")
    s = add("info", cmd_info, ("show everything about a widget (installed, folder, archive or catalogue id)"))
    s.add_argument("target")
    s = add("search", cmd_search, ("search the catalogue"))
    s.add_argument("term")
    s = add("update", cmd_update, ("look for newer versions in the catalogue and install them"))
    s.add_argument("ids", nargs="*")
    s.add_argument("--all", action="store_true")
    s.add_argument("--check", action="store_true", help=("only list (exit status 2 if there are updates)"))
    s.add_argument("-y", "--yes", action="store_true")
    s.add_argument("--require-signature", action="store_true")
    for name, on in (("enable", True), ("disable", False)):
        s = add(name, (lambda a, on=on: cmd_enable(a, on)), ("place the widget on the desktop / Notification Centre") if on else ("take the widget off the desktop / Notification Centre"))
        s.add_argument("id")
        s.add_argument("--host", choices=("desktop", "nc", "all"), default="all" if not on else "desktop")
    s = add("reload", cmd_reload, ("make the host rebuild a widget (all of yours if no id)"))
    s.add_argument("id", nargs="?")
    s = add("grant", cmd_grant, ("record your consent to a widget's permissions"))
    s.add_argument("id")
    s.add_argument("-y", "--yes", action="store_true")
    s = add("revoke", cmd_revoke, ("withdraw consent (the widget loses its host APIs)"))
    s.add_argument("id")
    s = add("settings", cmd_settings, ("read or change a widget's settings from the terminal"))
    s.add_argument("id")
    s.add_argument("action", choices=("list", "get", "set", "reset"), nargs="?", default="list")
    s.add_argument("key", nargs="?")
    s.add_argument("value", nargs="?")
    s = add("index", cmd_index, ("publisher tool: build index.json from a folder of .pulsarwidget files"))
    s.add_argument("directory")
    s.add_argument("-o", "--output", default="index.json")
    s.add_argument("--base-url", help=("prefix for the download URLs (default: relative to the index)"))
    s.add_argument("--name")
    s = add("catalog", cmd_catalog, ("list, add or remove catalogue URLs"))
    s.add_argument("action", choices=("list", "add", "remove"))
    s.add_argument("url", nargs="?")
    s = add("verify", cmd_verify, ("check a .pulsarwidget: structure, SHA-256, signature"))
    s.add_argument("archive")
    s.add_argument("--sha256")
    s.add_argument("--sig")
    return p


def main(argv: list[str] | None = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)
    if not getattr(args, "fn", None):
        parser.print_help()
        return 0
    try:
        return int(args.fn(args) or 0)
    except Fail as e:
        print(f"error: {e}", file=sys.stderr)
        return 1
    except (catalog.CatalogError, archive.ArchiveError, store.GSettingsError) as e:
        print(f"error: {e}", file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        print("", file=sys.stderr)
        return 130
    except BrokenPipeError:
        return 0
