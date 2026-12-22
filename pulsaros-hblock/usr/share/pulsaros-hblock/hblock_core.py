"""
Pulsar HBlock - core
--------------------
Everything the UI shows comes from real files:

  /etc/hosts                       header written by hblock (date, domain count)
  /etc/pulsaros-hblock/config.json lists chosen by the user
  /var/lib/pulsaros-hblock/state.json  per-list counts + history, written by the
                                   root helper on every update
  /var/cache/pulsaros-hblock/lists cleaned copy of each downloaded list

Privileged work (enable/disable/update/apply) is delegated to
/usr/lib/pulsaros-hblock/hblock-helper through pkexec. Nothing here needs root.

There is deliberately no "queries blocked" counter: hblock blocks through
/etc/hosts, which the C library consults before it ever asks a DNS server, so
no resolver sees (or could log) those lookups.
"""

import json
import os
import re
import subprocess
import time

import hblock_lists as L

HELPER = "/usr/lib/pulsaros-hblock/hblock-helper"
TESTING = bool(L.root())

_RE_GENERATED = re.compile(r"^#\s*Generated with hBlock\s*([0-9][0-9A-Za-z.+-]*)?", re.M)
_RE_BLOCKED = re.compile(r"^#\s*Blocked domains:\s*([0-9]+)\s*$", re.M)


def _read_json(path):
    try:
        with open(path, encoding="utf-8") as f:
            v = json.load(f)
        return v if isinstance(v, dict) else {}
    except (OSError, ValueError):
        return {}


def get_status():
    """Protection state from /etc/hosts (readable by everyone)."""
    st = {"installed": bool(L.hblock_binary()), "enabled": False, "blocked": 0,
          "version": None, "hosts_mtime": 0}
    try:
        with open(L.hosts_path(), encoding="utf-8", errors="replace") as f:
            head = f.read(4096)
        st["hosts_mtime"] = int(os.stat(L.hosts_path()).st_mtime)
    except OSError:
        return st
    m = _RE_GENERATED.search(head)
    if not m:
        return st
    st["enabled"] = True
    st["version"] = m.group(1)
    b = _RE_BLOCKED.search(head)
    if b:
        st["blocked"] = int(b.group(1))
    return st


def next_scheduled_run():
    """Next hblock.timer run (epoch seconds) or None. Read-only systemctl query."""
    if TESTING:
        return None
    try:
        p = subprocess.run(
            ["systemctl", "show", "hblock.timer", "--property=NextElapseUSecRealtime,ActiveState"],
            capture_output=True, text=True, timeout=5)
    except Exception:  # noqa: BLE001
        return None
    props = dict(l.split("=", 1) for l in p.stdout.splitlines() if "=" in l)
    if props.get("ActiveState") != "active":
        return None
    v = props.get("NextElapseUSecRealtime", "")
    m = re.search(r"\b(\d{4})-(\d\d)-(\d\d) (\d\d):(\d\d):(\d\d)", v)
    if not m:
        return None
    try:
        return int(time.mktime(tuple(int(x) for x in m.groups()) + (0, 0, -1)))
    except (ValueError, OverflowError):
        return None


def get_state():
    return _read_json(L.state_path())


def get_overview():
    status = get_status()
    state = get_state()
    cfg = L.load_config()
    lists = cfg["lists"]
    per = state.get("lists", {}) if isinstance(state.get("lists"), dict) else {}
    active = [l for l in lists if l["enabled"]]
    rows = []
    for l in active:
        s = per.get(l["url"])
        if isinstance(s, dict) and s.get("count"):
            rows.append({"name": l["name"], "count": int(s["count"])})
    rows.sort(key=lambda r: -r["count"])
    hist = [h for h in state.get("history", []) if isinstance(h, dict) and "t" in h and "total" in h]
    updated = int(state.get("updated") or 0)
    return {
        "installed": status["installed"],
        "enabled": status["enabled"],
        "blocked": status["blocked"],
        "hosts_mtime": status["hosts_mtime"],
        "lists_total": len(lists),
        "lists_active": len(active),
        "lists_custom": sum(1 for l in lists if not l["builtin"]),
        "lists_failed": sum(1 for l in active if isinstance(per.get(l["url"]), dict) and not per[l["url"]].get("ok", True)),
        "has_state": bool(state),
        "state_updated": updated,
        # the scheduled timer updated /etc/hosts after our last per-list snapshot
        "state_stale": bool(updated and status["hosts_mtime"] and status["hosts_mtime"] - updated > 300),
        "raw_total": int(state.get("raw_total") or 0),
        "top_lists": rows[:8],
        "history": hist[-30:],
        "next_run": next_scheduled_run(),
        "allow_count": len(cfg["allow"]),
        "deny_count": len(cfg["deny"]),
    }


def get_config():
    cfg = L.load_config()
    state = get_state()
    per = state.get("lists", {}) if isinstance(state.get("lists"), dict) else {}
    out = []
    for l in cfg["lists"]:
        s = per.get(l["url"]) if isinstance(per.get(l["url"]), dict) else None
        item = dict(l)
        if s:
            item["status"] = {"ok": bool(s.get("ok")), "count": int(s.get("count") or 0),
                              "error": s.get("error"), "stale": bool(s.get("stale")),
                              "fetched": int(s.get("fetched") or 0)}
        out.append(item)
    return {"lists": out, "allow": cfg["allow"], "deny": cfg["deny"]}


# -- privileged actions ------------------------------------------------------

def run_action(action, payload=None):
    """Run a helper action. Returns {"ok", "code", "data"}."""
    helper = os.environ.get("PULSAR_HBLOCK_HELPER") if TESTING else None
    helper = helper or HELPER
    if not os.path.exists(helper):
        return {"ok": False, "code": "no_helper", "data": {}}
    cmd = [helper, action] if TESTING else ["pkexec", helper, action]
    try:
        proc = subprocess.run(cmd, input=json.dumps(payload) if payload is not None else None,
                              capture_output=True, text=True, timeout=1200)
    except subprocess.TimeoutExpired:
        return {"ok": False, "code": "timeout", "data": {}}
    except Exception as exc:  # noqa: BLE001
        return {"ok": False, "code": "internal", "data": {"detail": str(exc)}}
    for line in reversed((proc.stdout or "").strip().splitlines()):
        line = line.strip()
        if line.startswith("{") and line.endswith("}"):
            try:
                r = json.loads(line)
                if isinstance(r, dict) and "ok" in r:
                    r.setdefault("code", "ok")
                    r.setdefault("data", {})
                    return r
            except ValueError:
                break
    if proc.returncode in (126, 127):
        return {"ok": False, "code": "auth_cancelled", "data": {}}
    return {"ok": False, "code": "internal", "data": {"detail": (proc.stderr or "")[-300:]}}


# -- user-level helpers --------------------------------------------------------

def preview_list(url):
    """Download a list as the user and report what hblock would get out of it."""
    u, err = L.validate_url(url)
    if err:
        return {"ok": False, "error": err}
    r = L.fetch_list(u, timeout=20)
    if not r["ok"]:
        return {"ok": False, "error": r["error"]}
    return {"ok": True, "url": u, "count": r["count"], "sample": r["domains"][:3]}


def check_domain(domain):
    """Is this domain blocked right now, and by which of the downloaded lists?"""
    d, err = L.validate_domain(domain)
    if err:
        return {"ok": False, "error": err}
    cfg = L.load_config()
    res = {"ok": True, "domain": d, "enabled": get_status()["enabled"], "blocked": False,
           "lists": [], "allowed": d in cfg["allow"], "denied": d in cfg["deny"],
           "cache_available": False}
    try:
        with open(L.hosts_path(), encoding="utf-8", errors="replace") as f:
            hosts = f.read()
        res["blocked"] = bool(re.search(r"^(?:0\.0\.0\.0|127\.0\.0\.1)[ \t]+" + re.escape(d) + r"[ \t]*$", hosts, re.M))
    except OSError:
        pass
    pat = re.compile(rb"^" + re.escape(d.encode()) + rb"$", re.M)
    for l in cfg["lists"]:
        try:
            with open(L.cache_file(l["url"]), "rb") as f:
                data = f.read()
        except OSError:
            continue
        res["cache_available"] = True
        if pat.search(data):
            res["lists"].append({"name": l["name"], "enabled": l["enabled"]})
    return res


if __name__ == "__main__":
    import sys
    cmds = {"overview": get_overview, "config": get_config, "status": get_status}
    print(json.dumps(cmds.get(sys.argv[1] if len(sys.argv) > 1 else "overview", get_overview)(), indent=2))
