#!/usr/bin/env python3
import gettext
import os
import re
import sys
import time
import shutil
import logging
import subprocess
from pathlib import Path
from typing import Tuple, List, Dict, Optional

logging.basicConfig(level=logging.INFO, format="%(asctime)s [%(name)s] %(levelname)s: %(message)s")
logger = logging.getLogger("PulsarPhone.AppSync")

_t = gettext.translation("pulsaros-vpn", fallback=True)
_ = _t.gettext
ngettext = _t.ngettext

ICONS_DIR = Path.home() / ".local/share/icons/pulsar_phone_apps"
DESKTOP_DIR = Path.home() / ".local/share/applications"
HELPER_APK = Path("/usr/lib/pulsaros-vpn/pulsar-bridge-helper.apk")
REMOTE_BRIDGE_DIR = "/sdcard/Android/data/com.droidtux.bridge/files"

def resolve_adb_serial() -> Optional[str]:
    try:
        res = subprocess.run(["adb", "devices"], capture_output=True, text=True, timeout=2)
        lines = [l.strip().split() for l in res.stdout.strip().splitlines()[1:] if l.strip()]
        for dev in lines:
            if len(dev) >= 2 and dev[1] == "device":
                return dev[0]
    except Exception as e:
        logger.error(f"Error checking adb devices: {e}")
    return None

def sync_phone_apps_http(phone_ip: str) -> Tuple[bool, int, str]:
    if not phone_ip:
        return False, 0, _("No phone IP provided")

    logger.info(f"Syncing apps over HTTP from phone at {phone_ip}:53319")
    ICONS_DIR.mkdir(parents=True, exist_ok=True)
    DESKTOP_DIR.mkdir(parents=True, exist_ok=True)

    try:
        import urllib.request
        import json

        url = f"http://{phone_ip}:53319/apps"
        req = urllib.request.Request(url, headers={"User-Agent": "PulsarBridge/1.0"})
        with urllib.request.urlopen(req, timeout=5) as resp:
            data = json.loads(resp.read().decode('utf-8'))

        apps = data.get("apps", [])
        if not apps:
            return False, 0, _("No apps returned by phone")

        synced_count = 0
        for app in apps:
            pkg = app.get("package")
            name = app.get("name") or pkg.split(".")[-1].capitalize()
            if not pkg:
                continue

            icon_dest = ICONS_DIR / f"{pkg}.png"
            if not icon_dest.exists() or icon_dest.stat().st_size == 0:
                try:
                    icon_url = f"http://{phone_ip}:53319/icon?pkg={pkg}"
                    icon_req = urllib.request.Request(icon_url, headers={"User-Agent": "PulsarBridge/1.0"})
                    with urllib.request.urlopen(icon_req, timeout=3) as icon_resp:
                        if icon_resp.status == 200:
                            icon_dest.write_bytes(icon_resp.read())
                except Exception:
                    pass

            icon_str = str(icon_dest.absolute()) if icon_dest.exists() and icon_dest.stat().st_size > 0 else "phone"

            desktop_content = (
                f"[Desktop Entry]\n"
                f"Type=Application\n"
                f"Name={name}\n"
                f"Comment=Pulsar Phone ({name})\n"
                f"Exec=/usr/bin/pulsar-phone-runner {pkg} \"{name}\"\n"
                f"Icon={icon_str}\n"
                f"Terminal=false\n"
                f"Categories=X-PulsarPhone;Utility;\n"
                f"StartupWMClass={pkg}\n"
            )

            desktop_path = DESKTOP_DIR / f"pulsar-phone-{pkg}.desktop"
            try:
                desktop_path.write_text(desktop_content, encoding="utf-8")
                synced_count += 1
            except Exception as e:
                logger.error(f"Failed to write desktop file for {pkg}: {e}")

        try:
            subprocess.run(["update-desktop-database", str(DESKTOP_DIR)], capture_output=True, timeout=5)
        except Exception:
            pass

        logger.info(f"Successfully synced {synced_count} apps over HTTP from {phone_ip}")
        return True, synced_count, ngettext("{count} app synced successfully", "{count} apps synced successfully", synced_count).format(count=synced_count)
    except Exception as e:
        logger.error(f"Error syncing apps over HTTP: {e}")
        return False, 0, str(e)


def sync_phone_apps(serial: Optional[str] = None, phone_ip: Optional[str] = None) -> Tuple[bool, int, str]:
    # 1. Try HTTP sync first without ADB
    if not phone_ip:
        # Check active status files
        for status_path in ["/tmp/pulsar_phone_status.json", os.path.expanduser("~/.config/pulsaros/phone_status.json")]:
            if os.path.exists(status_path):
                try:
                    import json
                    with open(status_path) as fp:
                        st = json.load(fp)
                    phones = st.get("phones", [])
                    if phones:
                        phone_ip = phones[0].get("ip")
                        break
                except Exception:
                    pass

    if phone_ip:
        ok, count, msg = sync_phone_apps_http(phone_ip)
        if ok and count > 0:
            return ok, count, msg

    if not serial:
        serial = resolve_adb_serial()
    if not serial:
        return False, 0, _("No device connected")

    logger.info(f"Syncing apps with device: {serial}")

    # Ensure local dirs exist
    ICONS_DIR.mkdir(parents=True, exist_ok=True)
    DESKTOP_DIR.mkdir(parents=True, exist_ok=True)

    # 1. Ensure helper APK is installed on phone if available
    try:
        check_pkg = subprocess.run(["adb", "-s", serial, "shell", "pm path com.droidtux.bridge"], capture_output=True, text=True, timeout=3)
        if "package:" not in check_pkg.stdout:
            # Install helper APK
            apk_path = HELPER_APK if HELPER_APK.exists() else Path("/usr/local/share/droidtux/droidtux-bridge-final.apk")
            if apk_path.exists():
                logger.info("Installing helper APK on device...")
                subprocess.run(["adb", "-s", serial, "install", "-r", "-g", str(apk_path)], capture_output=True, timeout=15)
    except Exception as e:
        logger.warning(f"Error checking/installing helper APK: {e}")

    # 2. Query launcher activities
    try:
        cmd = ["adb", "-s", serial, "shell", "cmd package query-activities --components --brief -a android.intent.action.MAIN -c android.intent.category.LAUNCHER"]
        res = subprocess.run(cmd, capture_output=True, text=True, timeout=5)
        lines = [l.strip() for l in res.stdout.splitlines() if "/" in l.strip() and not l.strip().startswith("Activity")]
    except Exception as e:
        return False, 0, _("Error querying packages: {error}").format(error=e)

    packages = {}
    for l in lines:
        parts = l.split("/")
        pkg = parts[0].strip()
        act = parts[1].strip()
        if pkg not in packages:
            packages[pkg] = act

    if not packages:
        return False, 0, _("No launcher apps found on phone")

    logger.info(f"Found {len(packages)} launcher apps on device")

    # 3. Trigger IconService to generate icons/labels
    try:
        subprocess.run(["adb", "-s", serial, "shell", "am start-foreground-service -n com.droidtux.bridge/.IconService"], capture_output=True, timeout=3)
        time.sleep(1.5)
    except Exception:
        pass

    # 4. Pull all generated icons and labels in batch
    temp_pull_dir = Path("/tmp/pulsar_phone_sync")
    shutil.rmtree(temp_pull_dir, ignore_errors=True)
    temp_pull_dir.mkdir(parents=True, exist_ok=True)

    try:
        subprocess.run(["adb", "-s", serial, "pull", f"{REMOTE_BRIDGE_DIR}/.", str(temp_pull_dir)], capture_output=True, timeout=15)
    except Exception as e:
        logger.warning(f"Batch pull failed: {e}")

    # 5. Generate .desktop entries for each launcher package
    synced_count = 0
    for pkg, act in packages.items():
        # Check label
        label_file = temp_pull_dir / f"{pkg}.label"
        if label_file.exists():
            try:
                name = label_file.read_text(encoding="utf-8", errors="ignore").strip()
            except Exception:
                name = ""
        else:
            name = ""

        if not name:
            # Fallback to pretty package name
            name = pkg.split(".")[-1].capitalize()

        # Check icon
        icon_src = temp_pull_dir / f"{pkg}.png"
        icon_dest = ICONS_DIR / f"{pkg}.png"
        if icon_src.exists() and icon_src.stat().st_size > 0:
            try:
                shutil.copy2(icon_src, icon_dest)
            except Exception:
                pass

        icon_str = str(icon_dest.absolute()) if icon_dest.exists() else "phone"

        desktop_content = (
            f"[Desktop Entry]\n"
            f"Type=Application\n"
            f"Name={name}\n"
            f"Comment=Pulsar Phone ({name})\n"
            f"Exec=/usr/bin/pulsar-phone-runner {pkg} \"{name}\"\n"
            f"Icon={icon_str}\n"
            f"Terminal=false\n"
            f"Categories=X-PulsarPhone;Utility;\n"
            f"StartupWMClass={pkg}\n"
        )

        desktop_path = DESKTOP_DIR / f"pulsar-phone-{pkg}.desktop"
        try:
            desktop_path.write_text(desktop_content, encoding="utf-8")
            synced_count += 1
        except Exception as e:
            logger.error(f"Failed to write desktop file for {pkg}: {e}")

    try:
        subprocess.run(["update-desktop-database", str(DESKTOP_DIR)], capture_output=True, timeout=5)
    except Exception:
        pass

    shutil.rmtree(temp_pull_dir, ignore_errors=True)
    logger.info(f"Successfully synced {synced_count} phone apps")
    return True, synced_count, ngettext("{count} app synced successfully", "{count} apps synced successfully", synced_count).format(count=synced_count)

if __name__ == "__main__":
    ok, count, msg = sync_phone_apps()
    print(f"Result: ok={ok}, count={count}, msg={msg}")
