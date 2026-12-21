#!/usr/bin/env python3
import gettext
import os
import re
import sys
import json
import tempfile
import threading
import urllib.request
import time
import shutil
import logging
import subprocess
from pathlib import Path
from typing import Tuple, List, Dict, Optional, Callable, Any

logging.basicConfig(level=logging.INFO, format="%(asctime)s [%(name)s] %(levelname)s: %(message)s")
logger = logging.getLogger("PulsarPhone.AppSync")

_t = gettext.translation("pulsaros-vpn", fallback=True)
_ = _t.gettext
ngettext = _t.ngettext

HELPER_APK = Path("/usr/lib/pulsaros-vpn/pulsar-bridge-helper.apk")
REMOTE_BRIDGE_DIR = "/sdcard/Android/data/com.droidtux.bridge/files"
PHONE_HTTP_PORT = 53319

# Ownership marker written in every .desktop entry created by this module. Only files
# carrying it (or legacy ones with the pulsar-phone- prefix whose Exec is
# pulsar-phone-runner) are ever deleted. The value identifies the phone they belong to.
OWNER_KEY = "X-Pulsar-Phone-Serial"
ENTRY_PREFIX = "pulsar-phone-"
RUNNER_NAME = "pulsar-phone-runner"
_PKG_RE = re.compile(r"^[A-Za-z0-9_][A-Za-z0-9_.\-]*$")

# Serialises every filesystem change (sync, cleanup) done by this process.
_FS_LOCK = threading.RLock()


def desktop_dir() -> Path:
    return Path.home() / ".local/share/applications"


def icons_dir() -> Path:
    return Path.home() / ".local/share/icons/pulsar_phone_apps"


def _update_desktop_database() -> None:
    try:
        subprocess.run(["update-desktop-database", str(desktop_dir())], capture_output=True, timeout=5)
    except Exception:
        pass


# ---------------------------------------------------------------- ownership helpers

def _clean_text(value: str) -> str:
    return "".join(ch for ch in str(value) if ch.isprintable()).strip()


def _exec_is_runner(line: str) -> bool:
    try:
        import shlex
        tokens = shlex.split(line.split("=", 1)[1])
    except Exception:
        return False
    return bool(tokens) and os.path.basename(tokens[0]) == RUNNER_NAME


def read_entry_owner(path: Path) -> Tuple[bool, Optional[str]]:
    """Return (created_by_us, owner). Legacy entries (no marker) have owner None."""
    if not path.name.startswith(ENTRY_PREFIX) or path.suffix != ".desktop":
        return False, None
    try:
        text = path.read_text(encoding="utf-8", errors="ignore")
    except Exception:
        return False, None
    owner = None
    runner = False
    for line in text.splitlines():
        if line.startswith(OWNER_KEY + "="):
            owner = line.split("=", 1)[1].strip()
        elif line.startswith("Exec=") and _exec_is_runner(line):
            runner = True
    if owner is not None:
        return True, owner
    return runner, None


def list_owned_entries() -> Dict[Path, Optional[str]]:
    d = desktop_dir()
    result: Dict[Path, Optional[str]] = {}
    if not d.is_dir():
        return result
    for p in d.glob(ENTRY_PREFIX + "*.desktop"):
        ours, owner = read_entry_owner(p)
        if ours:
            result[p] = owner
    return result


def _prune_icons(entries: Optional[Dict[Path, Optional[str]]] = None) -> int:
    """Delete icons of the sync dir that no remaining entry references."""
    idir = icons_dir()
    if not idir.is_dir():
        return 0
    used = set()
    for p in (entries if entries is not None else list_owned_entries()):
        try:
            for line in p.read_text(encoding="utf-8", errors="ignore").splitlines():
                if line.startswith("Icon="):
                    used.add(line.split("=", 1)[1].strip())
        except Exception:
            pass
    removed = 0
    for icon in idir.iterdir():
        if icon.is_file() and str(icon.absolute()) not in used:
            try:
                icon.unlink()
                removed += 1
            except Exception:
                pass
    return removed


def remove_owned_entries(keep_owner: Optional[str] = None, keep_pkgs: Optional[set] = None) -> int:
    """Remove entries created by this package.

    keep_owner None: remove all of them. Otherwise entries of other owners (and legacy
    ones without marker) are removed; entries of keep_owner are removed only if their
    package is not in keep_pkgs (when given). Icons left unreferenced are removed too.
    """
    with _FS_LOCK:
        removed = 0
        d = desktop_dir()
        if d.is_dir():
            for tmp in d.glob("." + ENTRY_PREFIX + "*.tmp"):
                try:
                    tmp.unlink()
                except Exception:
                    pass
        entries = list_owned_entries()
        for path, owner in list(entries.items()):
            pkg = path.name[len(ENTRY_PREFIX):-len(".desktop")]
            keep = keep_owner is not None and owner == keep_owner and (keep_pkgs is None or pkg in keep_pkgs)
            if keep:
                continue
            try:
                path.unlink()
                removed += 1
                del entries[path]
            except FileNotFoundError:
                del entries[path]
            except Exception as e:
                logger.error(f"Could not remove {path}: {e}")
        pruned = _prune_icons(entries)
        if removed or pruned:
            logger.info(f"Removed {removed} phone app entries ({pruned} icons)")
            _update_desktop_database()
        return removed


def _write_entry(pkg: str, name: str, icon: str, owner: str) -> bool:
    name = _clean_text(name) or pkg.split(".")[-1].capitalize()
    exec_name = name.replace('"', " ").replace("\\", " ").replace("`", " ").replace("$", " ")
    content = (
        "[Desktop Entry]\n"
        "Type=Application\n"
        f"Name={name}\n"
        f"Comment=Pulsar Phone ({name})\n"
        f"Exec=/usr/bin/{RUNNER_NAME} {pkg} \"{exec_name}\"\n"
        f"Icon={icon}\n"
        "Terminal=false\n"
        "Categories=X-PulsarPhone;Utility;\n"
        f"StartupWMClass={pkg}\n"
        f"{OWNER_KEY}={owner}\n"
    )
    d = desktop_dir()
    final = d / f"{ENTRY_PREFIX}{pkg}.desktop"
    tmp = d / f".{ENTRY_PREFIX}{pkg}.tmp"
    try:
        tmp.write_text(content, encoding="utf-8")
        os.replace(tmp, final)
        return True
    except Exception as e:
        logger.error(f"Failed to write desktop file for {pkg}: {e}")
        try:
            tmp.unlink()
        except Exception:
            pass
        return False


def _publish(owner: str, apps: List[Tuple[str, str, Optional[Path]]],
             is_current: Optional[Callable[[], bool]]) -> Tuple[bool, int, str]:
    """Write entries for `apps` [(pkg, name, icon_path)] owned by `owner`, then drop every
    entry of other phones or of apps this phone no longer has. If the phone goes away
    while writing, everything written for it is removed."""
    with _FS_LOCK:
        desktop_dir().mkdir(parents=True, exist_ok=True)
        written = set()
        for pkg, name, icon in apps:
            if is_current is not None and not is_current():
                remove_owned_entries(keep_owner=None)
                return False, 0, _("Phone disconnected during sync")
            icon_str = str(icon.absolute()) if icon is not None and icon.exists() and icon.stat().st_size > 0 else "phone"
            if _write_entry(pkg, name, icon_str, owner):
                written.add(pkg)
        if is_current is not None and not is_current():
            remove_owned_entries(keep_owner=None)
            return False, 0, _("Phone disconnected during sync")
        remove_owned_entries(keep_owner=owner, keep_pkgs=written)
        _update_desktop_database()
        count = len(written)
        logger.info(f"Synced {count} apps of phone {owner}")
        return True, count, ngettext("{count} app synced successfully", "{count} apps synced successfully", count).format(count=count)


# ---------------------------------------------------------------- device discovery

def list_adb_serials() -> List[str]:
    try:
        res = subprocess.run(["adb", "devices"], capture_output=True, text=True, timeout=2)
        lines = [l.strip().split() for l in res.stdout.strip().splitlines()[1:] if l.strip()]
        return [dev[0] for dev in lines if len(dev) >= 2 and dev[1] == "device"]
    except Exception as e:
        logger.error(f"Error checking adb devices: {e}")
    return []


def resolve_adb_serial() -> Optional[str]:
    serials = list_adb_serials()
    return serials[0] if serials else None


# ---------------------------------------------------------------- sync

def sync_phone_apps_http(phone_ip: str, owner: Optional[str] = None,
                         is_current: Optional[Callable[[], bool]] = None) -> Tuple[bool, int, str]:
    if not phone_ip:
        return False, 0, _("No phone IP provided")
    owner = owner or f"phone-{phone_ip.replace('.', '-')}"

    logger.info(f"Syncing apps over HTTP from phone at {phone_ip}:{PHONE_HTTP_PORT}")
    try:
        base = f"http://{phone_ip}:{PHONE_HTTP_PORT}"
        req = urllib.request.Request(f"{base}/apps", headers={"User-Agent": "PulsarBridge/1.0"})
        with urllib.request.urlopen(req, timeout=5) as resp:
            data = json.loads(resp.read().decode("utf-8"))

        raw_apps = data.get("apps", [])
        if not raw_apps:
            return False, 0, _("No apps returned by phone")

        with _FS_LOCK:
            icons_dir().mkdir(parents=True, exist_ok=True)
        apps = []
        for app in raw_apps:
            pkg = app.get("package")
            if not pkg or not isinstance(pkg, str) or not _PKG_RE.match(pkg):
                continue
            if is_current is not None and not is_current():
                return False, 0, _("Phone disconnected during sync")
            name = app.get("name") or pkg.split(".")[-1].capitalize()
            icon_dest = icons_dir() / f"{pkg}.png"
            if not icon_dest.exists() or icon_dest.stat().st_size == 0:
                try:
                    icon_req = urllib.request.Request(f"{base}/icon?pkg={pkg}", headers={"User-Agent": "PulsarBridge/1.0"})
                    with urllib.request.urlopen(icon_req, timeout=3) as icon_resp:
                        if icon_resp.status == 200:
                            icon_dest.write_bytes(icon_resp.read())
                except Exception:
                    pass
            apps.append((pkg, name, icon_dest))
        if not apps:
            return False, 0, _("No apps returned by phone")
        return _publish(owner, apps, is_current)
    except Exception as e:
        logger.error(f"Error syncing apps over HTTP: {e}")
        return False, 0, str(e)


def _status_file_phone() -> Tuple[Optional[str], Optional[str]]:
    for status_path in ["/tmp/pulsar_phone_status.json", os.path.expanduser("~/.config/pulsaros/phone_status.json")]:
        if os.path.exists(status_path):
            try:
                with open(status_path) as fp:
                    st = json.load(fp)
                phones = st.get("phones", [])
                if phones and phones[0].get("ip"):
                    return phones[0]["ip"], phones[0].get("deviceId")
            except Exception:
                pass
    return None, None


def sync_phone_apps(serial: Optional[str] = None, phone_ip: Optional[str] = None,
                    owner: Optional[str] = None,
                    is_current: Optional[Callable[[], bool]] = None,
                    allow_adb_fallback: bool = True) -> Tuple[bool, int, str]:
    # 1. Try HTTP sync first without ADB. Without explicit target use the phone in the status file.
    status_dev_id = None
    if not phone_ip and not serial:
        phone_ip, status_dev_id = _status_file_phone()

    if phone_ip:
        http_owner = owner or status_dev_id or f"phone-{phone_ip.replace('.', '-')}"
        ok, count, msg = sync_phone_apps_http(phone_ip, owner=http_owner, is_current=is_current)
        if ok and count > 0:
            return ok, count, msg
        if not allow_adb_fallback:
            return ok, count, msg

    if not serial:
        serial = resolve_adb_serial()
    if not serial:
        return False, 0, _("No device connected")
    owner = owner or serial

    logger.info(f"Syncing apps with device: {serial}")
    with _FS_LOCK:
        icons_dir().mkdir(parents=True, exist_ok=True)
        desktop_dir().mkdir(parents=True, exist_ok=True)

    # Ensure helper APK is installed on phone if available
    try:
        check_pkg = subprocess.run(["adb", "-s", serial, "shell", "pm path com.droidtux.bridge"], capture_output=True, text=True, timeout=3)
        if "package:" not in check_pkg.stdout:
            apk_path = HELPER_APK if HELPER_APK.exists() else Path("/usr/local/share/droidtux/droidtux-bridge-final.apk")
            if apk_path.exists():
                logger.info("Installing helper APK on device...")
                subprocess.run(["adb", "-s", serial, "install", "-r", "-g", str(apk_path)], capture_output=True, timeout=15)
    except Exception as e:
        logger.warning(f"Error checking/installing helper APK: {e}")

    # Query launcher activities
    try:
        cmd = ["adb", "-s", serial, "shell", "cmd package query-activities --components --brief -a android.intent.action.MAIN -c android.intent.category.LAUNCHER"]
        res = subprocess.run(cmd, capture_output=True, text=True, timeout=5)
        lines = [l.strip() for l in res.stdout.splitlines() if "/" in l.strip() and not l.strip().startswith("Activity")]
    except Exception as e:
        return False, 0, _("Error querying packages: {error}").format(error=e)

    packages: Dict[str, str] = {}
    for l in lines:
        parts = l.split("/")
        pkg = parts[0].strip()
        if _PKG_RE.match(pkg) and pkg not in packages:
            packages[pkg] = parts[1].strip()

    if not packages:
        return False, 0, _("No launcher apps found on phone")
    logger.info(f"Found {len(packages)} launcher apps on device")

    # Trigger IconService to generate icons/labels
    try:
        subprocess.run(["adb", "-s", serial, "shell", "am start-foreground-service -n com.droidtux.bridge/.IconService"], capture_output=True, timeout=3)
        time.sleep(1.5)
    except Exception:
        pass

    # Pull all generated icons and labels in batch
    temp_pull_dir = Path(tempfile.mkdtemp(prefix="pulsar_phone_sync_"))
    try:
        try:
            subprocess.run(["adb", "-s", serial, "pull", f"{REMOTE_BRIDGE_DIR}/.", str(temp_pull_dir)], capture_output=True, timeout=15)
        except Exception as e:
            logger.warning(f"Batch pull failed: {e}")

        apps = []
        for pkg in packages:
            name = ""
            label_file = temp_pull_dir / f"{pkg}.label"
            if label_file.exists():
                try:
                    name = label_file.read_text(encoding="utf-8", errors="ignore").strip()
                except Exception:
                    name = ""
            if not name:
                name = pkg.split(".")[-1].capitalize()
            icon_src = temp_pull_dir / f"{pkg}.png"
            icon_dest = icons_dir() / f"{pkg}.png"
            if icon_src.exists() and icon_src.stat().st_size > 0:
                try:
                    shutil.copy2(icon_src, icon_dest)
                except Exception:
                    pass
            apps.append((pkg, name, icon_dest))
        return _publish(owner, apps, is_current)
    finally:
        shutil.rmtree(temp_pull_dir, ignore_errors=True)


# ---------------------------------------------------------------- lifecycle

class PhoneAppLifecycle:
    """Keeps the desktop entries in sync with the phone that is connected right now.

    list_phones() returns the connected phones, preferred first, as dicts
    {"owner": str, "ip": str|None, "serial": str|None}. It is injected so the logic can be
    tested without a phone. State is not stored: ownership lives in the .desktop files
    themselves (OWNER_KEY), so a restarted or crashed daemon reconciles from them.
    """

    def __init__(self, list_phones: Callable[[], List[Dict[str, Any]]],
                 sync_fn: Callable[..., Tuple[bool, int, str]] = sync_phone_apps,
                 remove_fn: Callable[..., int] = remove_owned_entries,
                 clock: Callable[[], float] = time.time,
                 empty_grace: float = 20.0, resync_interval: float = 900.0,
                 retry_interval: float = 60.0, recheck_interval: float = 2.0):
        self.list_phones = list_phones
        self.sync_fn = sync_fn
        self.remove_fn = remove_fn
        self.clock = clock
        self.empty_grace = empty_grace
        self.resync_interval = resync_interval
        self.retry_interval = retry_interval
        self.recheck_interval = recheck_interval
        self.current: Optional[str] = None
        self._next_attempt = 0.0
        self._empty_since: Optional[float] = None
        self._cleaned = False
        self._last_check = 0.0
        self._last_owners: set = set()
        self._wake = threading.Event()
        self._force_cleanup = False

    # called from the daemon when a phone registers/unregisters
    def wake(self, disconnected: bool = False) -> None:
        if disconnected:
            self._force_cleanup = True
        self._wake.set()

    def _still_connected(self, owner: str) -> bool:
        now = self.clock()
        if now - self._last_check >= self.recheck_interval:
            self._last_check = now
            try:
                self._last_owners = {p["owner"] for p in self.list_phones()}
            except Exception:
                return True  # cannot tell: do not destroy anything
        return owner in self._last_owners

    def tick(self) -> str:
        try:
            phones = self.list_phones()
        except Exception as e:
            logger.warning(f"Could not list phones: {e}")
            return "error"
        now = self.clock()
        self._last_check = now
        self._last_owners = {p["owner"] for p in phones}

        if not phones:
            if self._empty_since is None:
                self._empty_since = now
            if self._force_cleanup or now - self._empty_since >= self.empty_grace:
                self._force_cleanup = False
                if not self._cleaned or self.current is not None:
                    self.remove_fn(keep_owner=None)
                    self.current = None
                    self._cleaned = True
                    return "cleaned"
            return "waiting"

        self._empty_since = None
        self._cleaned = False
        self._force_cleanup = False
        pick = next((p for p in phones if p["owner"] == self.current), phones[0])
        owner = pick["owner"]
        if owner != self.current:
            logger.info(f"Phone changed: {self.current} -> {owner}")
            self.remove_fn(keep_owner=owner)  # drop previous phone / stale entries right away
            self.current = owner
            self._next_attempt = 0.0
        if now < self._next_attempt:
            return "idle"
        ok, _count, msg = self.sync_fn(serial=pick.get("serial"), phone_ip=pick.get("ip"), owner=owner,
                                       is_current=lambda: self._still_connected(owner),
                                       allow_adb_fallback=bool(pick.get("serial")))
        if ok:
            self._next_attempt = self.clock() + self.resync_interval
            return "synced"
        logger.warning(f"App sync for {owner} failed: {msg}")
        self._next_attempt = self.clock() + self.retry_interval
        return "failed"

    def run_forever(self, interval: float = 6.0) -> None:
        while True:
            try:
                self.tick()
            except Exception as e:
                logger.error(f"App lifecycle error: {e}")
            self._wake.wait(interval)
            self._wake.clear()


if __name__ == "__main__":
    ok, count, msg = sync_phone_apps()
    print(f"Result: ok={ok}, count={count}, msg={msg}")
