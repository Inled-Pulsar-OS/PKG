"""
Pulsar HBlock - lists, rules and parsing (shared by the app and the root helper)
-------------------------------------------------------------------------------
Pure functions and path helpers. Nothing here needs root and nothing here
talks to the network.

Test hook: when PULSAR_HBLOCK_ROOT is set, every system path (/etc, /var) is
re-rooted under that directory. The root helper ignores it when it runs
under pkexec (pkexec scrubs the environment anyway).
"""

import hashlib
import ipaddress
import json
import os
import re
import urllib.error
import urllib.request
from urllib.parse import urlsplit

MAX_LISTS = 300
MAX_RULES = 5000
MAX_URL_LEN = 2048
MAX_NAME_LEN = 80
MAX_BYTES = 80 * 1024 * 1024
UA = "Mozilla/5.0 (X11; Linux x86_64; rv:115.0) Gecko/20100101 Firefox/115.0 PulsarHBlock"
CHECK_DOMAIN = "hblock-check.molinero.dev"


# --------------------------------------------------------------------------
# Paths
# --------------------------------------------------------------------------

def root():
    return os.environ.get("PULSAR_HBLOCK_ROOT", "")


def rp(path):
    """Re-root an absolute system path (identity unless testing)."""
    r = root()
    return (r.rstrip("/") + path) if r else path


def hosts_path():
    return rp("/etc/hosts")


def backup_path():
    return rp("/etc/hosts.pulsar-hblock-backup")


def hblock_dir():
    return rp("/etc/hblock")


def sources_path():
    return hblock_dir() + "/sources.list"


def allow_path():
    return hblock_dir() + "/allow.list"


def deny_path():
    return hblock_dir() + "/deny.list"


def env_path():
    return hblock_dir() + "/environment"


def config_dir():
    return rp("/etc/pulsaros-hblock")


def config_path():
    return config_dir() + "/config.json"


def state_dir():
    return rp("/var/lib/pulsaros-hblock")


def state_path():
    return state_dir() + "/state.json"


def cache_dir():
    return rp("/var/cache/pulsaros-hblock/lists")


def cache_file(url):
    return os.path.join(cache_dir(), hashlib.sha256(url.encode("utf-8")).hexdigest()[:24] + ".txt")


def hblock_binary():
    env = os.environ.get("PULSAR_HBLOCK_BIN")
    if env and os.path.exists(env):
        return env
    for p in ("/usr/bin/hblock", "/usr/local/bin/hblock", "/usr/sbin/hblock"):
        if os.path.exists(p):
            return p
    return None


# --------------------------------------------------------------------------
# Parsing (mirrors hblock's sanitizeBlocklist for the default, non-lenient mode)
# --------------------------------------------------------------------------

_DOMAIN = r"(?:[0-9a-z_-]{1,63}\.)+[a-z][0-9a-z-]{0,61}[0-9a-z]\.?"
_RE_LINE = re.compile(r"^" + _DOMAIN + r"(?:[ \t]+" + _DOMAIN + r")*$")
_RE_IPV4 = re.compile(r"^(?:0|127)?(?:\.[0-9]{1,3}){3}[ \t]+")
_RE_IPV6 = re.compile(r"^(?:0{0,4}:){2,7}0{0,3}[01]?[ \t]+")
_RE_COMMENT = re.compile(r"[ \t]*(?:#.*)?$")
_RE_DOMAIN_ONLY = re.compile(r"^" + _DOMAIN + r"$")
_RESERVED_TLDS = ("corp", "domain", "example", "home", "host", "invalid",
                  "lan", "local", "localdomain", "localhost", "test")


def iter_domains(text):
    """Yield every blockable domain found in a hosts- or domains-format text."""
    for raw in text.replace("\r", "").split("\n"):
        line = raw.strip().lower()
        if not line or line[0] == "#":
            continue
        line = _RE_IPV4.sub("", line, count=1)
        line = _RE_IPV6.sub("", line, count=1)
        line = _RE_COMMENT.sub("", line, count=1)
        if not line or not _RE_LINE.match(line):
            continue
        for d in line.split():
            d = d.rstrip(".")
            if d.rsplit(".", 1)[-1] in _RESERVED_TLDS:
                continue
            yield d


def looks_like_adblock_syntax(text, sample=4000):
    """True when the text is mostly Adblock/uBlock rules (||domain^), which
    hblock cannot read."""
    n = 0
    for raw in text.split("\n", sample)[:sample]:
        s = raw.strip()
        if s.startswith("||") or s.startswith("@@") or s.startswith("##") or s.startswith("[Adblock"):
            n += 1
    return n >= 5


# --------------------------------------------------------------------------
# Validation
# --------------------------------------------------------------------------

def validate_url(url):
    """Return (normalized_url, None) or (None, error_code)."""
    if not isinstance(url, str):
        return None, "url_empty"
    url = url.strip()
    if not url:
        return None, "url_empty"
    if len(url) > MAX_URL_LEN:
        return None, "url_long"
    if re.search(r"\s", url) or any(ord(c) < 32 or ord(c) == 127 for c in url):
        return None, "url_space"
    try:
        parts = urlsplit(url)
        host = parts.hostname
        parts.port  # noqa: B018 - raises ValueError when invalid
    except ValueError:
        return None, "url_invalid"
    if parts.scheme.lower() not in ("http", "https"):
        return None, "url_scheme"
    if not host:
        return None, "url_invalid"
    if parts.username or parts.password:
        return None, "url_credentials"
    if not _valid_host(host):
        return None, "url_invalid"
    return url, None


def _valid_host(host):
    try:
        ipaddress.ip_address(host)
        return True
    except ValueError:
        pass
    if len(host) > 253:
        return False
    labels = host.rstrip(".").split(".")
    return all(re.fullmatch(r"[A-Za-z0-9_](?:[A-Za-z0-9_-]{0,61}[A-Za-z0-9_])?", l) for l in labels)


def validate_domain(value):
    """Return (domain, None) or (None, error_code). Plain domains only."""
    if not isinstance(value, str):
        return None, "domain_empty"
    d = value.strip().lower().rstrip(".")
    if not d:
        return None, "domain_empty"
    if re.search(r"\s", d) or "/" in d or ":" in d or "*" in d:
        return None, "domain_invalid"
    if not _RE_DOMAIN_ONLY.match(d):
        return None, "domain_invalid"
    return d, None


def clean_name(name, url):
    name = (name or "").strip() if isinstance(name, str) else ""
    name = re.sub(r"[\x00-\x1f\x7f]", "", name)[:MAX_NAME_LEN]
    return name or default_name(url)


def default_name(url):
    m = re.search(r"/hmirror/master/data/([^/]+)/list\.txt$", url)
    if m:
        return m.group(1)
    try:
        p = urlsplit(url)
        tail = p.path.rstrip("/").rsplit("/", 1)[-1]
        return ("%s/%s" % (p.hostname, tail)) if tail else p.hostname
    except Exception:  # noqa: BLE001
        return url[:MAX_NAME_LEN]


# --------------------------------------------------------------------------
# hblock built-in sources and the list model
# --------------------------------------------------------------------------

def builtin_sources():
    """URLs hblock uses when no sources.list exists, read from its script."""
    path = hblock_binary()
    if not path:
        return []
    try:
        with open(path, encoding="utf-8", errors="replace") as f:
            text = f.read()
    except OSError:
        return []
    m = re.search(r"HBLOCK_SOURCES_BUILTIN=\"\$\(cat <<-'EOF'\n(.*?)\nEOF", text, re.S)
    if not m:
        return []
    urls = []
    for line in m.group(1).splitlines():
        line = line.strip()
        if line and not line.startswith("#"):
            u, err = validate_url(line)
            if u and u not in urls:
                urls.append(u)
    return urls


def _read_lines(path):
    try:
        with open(path, encoding="utf-8", errors="replace") as f:
            return [l.strip() for l in f if l.strip() and not l.lstrip().startswith("#")]
    except OSError:
        return None


def load_config():
    """The user's configuration as a dict:
        {"lists": [{"url","name","enabled","builtin"}], "allow": [...], "deny": [...]}
    Falls back to an existing /etc/hblock/sources.list (so a hand-made setup is
    respected) and finally to hblock's built-in sources, all enabled."""
    builtin = builtin_sources()
    bset = set(builtin)
    cfg = None
    try:
        with open(config_path(), encoding="utf-8") as f:
            cfg = json.load(f)
    except (OSError, ValueError):
        cfg = None

    lists = []
    seen = set()
    if isinstance(cfg, dict) and isinstance(cfg.get("lists"), list):
        for it in cfg["lists"]:
            if not isinstance(it, dict):
                continue
            u, err = validate_url(it.get("url"))
            if not u or u in seen:
                continue
            seen.add(u)
            lists.append({"url": u, "name": clean_name(it.get("name"), u),
                          "enabled": bool(it.get("enabled", True)), "builtin": u in bset})
        # builtin lists hblock gained since the config was written: on by default
        for u in builtin:
            if u not in seen:
                seen.add(u)
                lists.append({"url": u, "name": default_name(u), "enabled": True, "builtin": True})
    else:
        existing = _read_lines(sources_path())
        enabled = set(existing) if existing is not None else None
        for u in builtin:
            seen.add(u)
            lists.append({"url": u, "name": default_name(u),
                          "enabled": True if enabled is None else (u in enabled), "builtin": True})
        for u in (existing or []):
            uu, err = validate_url(u)
            if uu and uu not in seen:
                seen.add(uu)
                lists.append({"url": uu, "name": default_name(uu), "enabled": True, "builtin": False})

    allow = _read_lines(allow_path()) or []
    deny = _read_lines(deny_path()) or []
    # hblock's own "is it enabled" probe domain is not a user rule.
    deny = [d for d in deny if d != CHECK_DOMAIN]
    return {"lists": lists, "allow": allow, "deny": deny}


def sanitize_config(cfg):
    """Validate a config coming from the UI. Returns (clean_cfg, errors) where
    errors is a list of {"where","value","code"}; clean_cfg is None on errors."""
    errors = []
    out = {"lists": [], "allow": [], "deny": []}
    if not isinstance(cfg, dict):
        return None, [{"where": "config", "value": "", "code": "config_invalid"}]
    lists = cfg.get("lists")
    if not isinstance(lists, list) or len(lists) > MAX_LISTS:
        return None, [{"where": "lists", "value": "", "code": "lists_too_many"}]
    seen = set()
    for it in lists:
        if not isinstance(it, dict):
            errors.append({"where": "lists", "value": "", "code": "config_invalid"})
            continue
        u, err = validate_url(it.get("url"))
        if err:
            errors.append({"where": "lists", "value": str(it.get("url"))[:200], "code": err})
            continue
        if u in seen:
            continue
        seen.add(u)
        out["lists"].append({"url": u, "name": clean_name(it.get("name"), u),
                             "enabled": bool(it.get("enabled", True))})
    for key in ("allow", "deny"):
        vals = cfg.get(key, [])
        if not isinstance(vals, list) or len(vals) > MAX_RULES:
            errors.append({"where": key, "value": "", "code": "rules_too_many"})
            continue
        seen_d = set()
        for v in vals:
            d, err = validate_domain(v)
            if err:
                errors.append({"where": key, "value": str(v)[:200], "code": err})
                continue
            if d not in seen_d:
                seen_d.add(d)
                out[key].append(d)
    if errors:
        return None, errors
    return out, []


# --------------------------------------------------------------------------
# Download (used by the helper to update and by the app to check a new list)
# --------------------------------------------------------------------------

# -- download --------------------------------------------------------------

class _SafeRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        if not newurl.lower().startswith(("http://", "https://")):
            raise urllib.error.URLError("redirect to unsupported scheme")
        return super().redirect_request(req, fp, code, msg, headers, newurl)


_opener = urllib.request.build_opener(_SafeRedirect)


def fetch_list(url, timeout=30, tries=1):
    """Download and clean one list, retrying transient network errors."""
    r = _fetch_once(url, timeout)
    for _ in range(tries - 1):
        if r["ok"] or r["error"] not in ("network", "timeout"):
            break
        r = _fetch_once(url, timeout)
    return r


def _fetch_once(url, timeout):
    """Download and clean one list. Returns dict(ok, count, error, domains)."""
    try:
        req = urllib.request.Request(url, headers={"User-Agent": UA, "Accept": "text/plain,*/*"})
        with _opener.open(req, timeout=timeout) as r:
            chunks, size = [], 0
            while True:
                b = r.read(1 << 20)
                if not b:
                    break
                size += len(b)
                if size > MAX_BYTES:
                    return {"ok": False, "error": "too_big"}
                chunks.append(b)
        text = b"".join(chunks).decode("utf-8", errors="replace")
    except urllib.error.HTTPError as e:
        return {"ok": False, "error": "http_%d" % e.code}
    except urllib.error.URLError as e:
        reason = getattr(e, "reason", "")
        if isinstance(reason, TimeoutError) or "timed out" in str(reason):
            return {"ok": False, "error": "timeout"}
        return {"ok": False, "error": "network"}
    except TimeoutError:
        return {"ok": False, "error": "timeout"}
    except Exception:  # noqa: BLE001
        return {"ok": False, "error": "network"}
    domains = sorted(set(iter_domains(text)))
    if not domains:
        return {"ok": False, "error": "format_adblock" if looks_like_adblock_syntax(text) else "empty"}
    return {"ok": True, "count": len(domains), "domains": domains}
