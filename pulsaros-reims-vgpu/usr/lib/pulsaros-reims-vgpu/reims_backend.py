#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Backend for the OS VM app: finds reims-ctl / reims-util and drives them.

reims-vgpu (https://github.com/steelbrain/reims-vgpu) gives macOS guests in QEMU
accelerated graphics through the host's Vulkan driver. Its reims-ctl tool creates,
boots and configures those VMs; this module is the thin layer that talks to it so
the GTK interface never has to build shell strings itself.
"""

import gettext
import json
import os
import re
import shutil
import subprocess

_t = gettext.translation("pulsaros-reims-vgpu", fallback=True)
_ = _t.gettext

try:  # Python 3.11+
    import tomllib
except ImportError:  # pragma: no cover - older interpreters
    tomllib = None

# reims-ctl and reims-util ship inside this package; the app runs those copies and
# never downloads or builds anything from third parties at run time.
PACKAGE_DIR = os.path.dirname(os.path.abspath(__file__))
BUNDLE_DIR = os.path.join(PACKAGE_DIR, "bin")
ENGINE_UPDATER = os.path.join(PACKAGE_DIR, "engine-update")
QEMU_WRAPPER = os.path.join(PACKAGE_DIR, "qemu-wrapper")
VGPU_UPSTREAM = "https://github.com/steelbrain/reims-vgpu"

CARGO_BIN = os.path.expanduser("~/.cargo/bin")
EXTRA_BIN_DIRS = (CARGO_BIN, os.path.expanduser("~/.local/bin"), "/usr/local/bin")

# Fallback list, used when reims-util cannot be queried. reims-ctl knows these
# names itself; the app asks reims-util first so newer releases show up too.
FALLBACK_VERSIONS = [
    {"slug": "tahoe", "name": "macOS 26"},
    {"slug": "sequoia", "name": "macOS 15"},
    {"slug": "sonoma", "name": "macOS 14"},
    {"slug": "ventura", "name": "macOS 13"},
]


def plain_version_name(name):
    """Show a macOS version as `macOS 26`: the interface uses version numbers, not release names."""
    name = (name or "").strip()
    match = re.match(r"^(?:macOS\s+)?[A-Za-z][A-Za-z ]*?\s+(\d[\d.]*)\s*$", name)
    return "macOS " + match.group(1) if match else name

# A few sensible window sizes; the guest follows the window, so this is only
# the size it opens at.
RESOLUTIONS = [
    "1920x1080",
    "2560x1440",
    "2560x1600",
    "2880x1800",
    "3840x2160",
    "1680x1050",
    "1440x900",
    "1366x768",
    "1280x800",
]


def find_binary(name):
    """Locate an executable on PATH or in the usual per-user bin directories."""
    path = shutil.which(name)
    if path:
        return path
    for directory in EXTRA_BIN_DIRS:
        candidate = os.path.join(directory, name)
        if os.path.isfile(candidate) and os.access(candidate, os.X_OK):
            return candidate
    return None


def user_engine_dir():
    """Where an engine updated from the app lives (it wins over the packaged one)."""
    # The folder keeps its old name on purpose: the engine and the virtual machines already live there.
    return os.path.join(_data_home(), "pulsar-macvm", "engine")


def engine_bin_dir():
    """The directory reims-ctl/reims-util are run from: the user's updated engine, else the package's."""
    user_bin = os.path.join(user_engine_dir(), "bin")
    for name in ("reims-ctl", "reims-util"):
        path = os.path.join(user_bin, name)
        if not (os.path.isfile(path) and os.access(path, os.X_OK)):
            return BUNDLE_DIR
    return user_bin


def bundled(name):
    """The executable of `name` shipped with this package, if it is there."""
    candidate = os.path.join(engine_bin_dir(), name)
    if os.path.isfile(candidate) and os.access(candidate, os.X_OK):
        return candidate
    return None


def ctl_path():
    return bundled("reims-ctl") or find_binary("reims-ctl")


def util_path():
    return bundled("reims-util") or find_binary("reims-util")


def is_bundled():
    """True when reims-ctl comes from this package instead of a user install."""
    return bundled("reims-ctl") is not None


def _data_home():
    value = os.environ.get("XDG_DATA_HOME", "")
    if value.startswith("/"):
        return value
    return os.path.expanduser("~/.local/share")


# The QEMU reims-ctl builds for itself (it carries reims-vgpu's GPU device).
ACCEL_QEMU = os.path.join(
    _data_home(), "reims-ctl", "qemu", "current", "bin", "qemu-system-x86_64"
)


def accelerated_qemu():
    """True when a QEMU built on reims-vgpu is installed for this user."""
    return os.path.isfile(ACCEL_QEMU) and os.access(ACCEL_QEMU, os.X_OK)


def system_qemu():
    """The distro's qemu-system-x86_64, which the package depends on."""
    return shutil.which("qemu-system-x86_64")


def qemu_path():
    """The QEMU reims-ctl will run."""
    if accelerated_qemu():
        return ACCEL_QEMU
    return system_qemu()


def graphics_default():
    """The graphics reims-ctl can actually run here."""
    return "reims-vgpu" if accelerated_qemu() else "vmware-svga"


def child_env():
    """Environment for reims-ctl: its bundled reims-util and the host's QEMU."""
    env = os.environ.copy()
    util = util_path()
    if util:
        env["REIMS_CTL_UTIL"] = util
    env["PATH"] = engine_bin_dir() + os.pathsep + env.get("PATH", "")
    qemu = qemu_path()
    if qemu and not accelerated_qemu():
        # Through the adapter, which spells reims-ctl's QEMU arguments the way the installed QEMU wants them.
        env["PULSAR_REAL_QEMU"] = qemu
        shim = qemu_shim()
        if shim:
            env["REIMS_CTL_QEMU"] = shim
        else:
            env["REIMS_CTL_QEMU"] = QEMU_WRAPPER if os.access(QEMU_WRAPPER, os.X_OK) else qemu
    return env


def qemu_shim():
    """A directory shaped like reims-ctl's own QEMU install, built from the distro's QEMU.

    reims-ctl looks for qemu-img (and the other QEMU tools) next to the QEMU binary it is given, and
    fails with "<dir>/qemu-img is missing" otherwise. The adapter lives in this package's directory,
    which has none of those, so creating a VM died right after the installer was downloaded. This
    directory holds the adapter under the QEMU binary's name plus links to the distro's tools.
    Returns the path of the x86-64 binary (the adapter), or None when it cannot be set up.
    """
    if not os.access(QEMU_WRAPPER, os.X_OK):
        return None
    directory = os.path.join(_data_home(), "pulsar-macvm", "qemu-shim")
    try:
        os.makedirs(directory, exist_ok=True)
        links = {"qemu-system-x86_64": QEMU_WRAPPER}
        for tool in ("qemu-img", "qemu-io", "qemu-nbd", "qemu-storage-daemon", "qemu-system-aarch64"):
            found = shutil.which(tool)
            if found:
                links[tool] = found
        for name, target in links.items():
            link = os.path.join(directory, name)
            if os.path.islink(link) and os.readlink(link) == target:
                continue
            if os.path.lexists(link):
                os.remove(link)
            os.symlink(target, link)
        return os.path.join(directory, "qemu-system-x86_64")
    except OSError:
        return None


def host_defaults():
    """The defaults reims-ctl itself picks: a modest share of the host's CPUs and RAM."""
    try:
        cpus = len(os.sched_getaffinity(0))
    except AttributeError:  # pragma: no cover
        cpus = os.cpu_count() or 4
    cpus = max(2, min(4, cpus // 2))

    memory_mib = 16 * 1024
    try:
        with open("/proc/meminfo", "r", encoding="utf-8") as handle:
            for line in handle:
                if line.startswith("MemTotal:"):
                    memory_mib = int(line.split()[1]) // 1024
                    break
    except OSError:
        pass
    # The VM's memory is reserved up front (reims-ctl preallocates it), so a big default starves the
    # host: 8 GB is plenty for macOS and leaves the computer usable while it runs.
    memory_gb = max(4, min(8, (memory_mib // 4) // 1024))
    return {
        "cpus": cpus,
        "memory_gb": memory_gb,
        "host_cpus": os.cpu_count() or cpus,
        "host_memory_gb": memory_mib // 1024,
    }


def run(args, timeout=180, extra_env=None):
    """Run a command, stdin closed (so nothing can prompt), stdout+stderr merged."""
    env = child_env()
    if extra_env:
        env.update(extra_env)
    return subprocess.run(
        args,
        stdin=subprocess.DEVNULL,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        errors="replace",
        timeout=timeout,
        env=env,
    )


def run_stream(args, on_line):
    """Run a command streaming each output line to `on_line`."""
    process = subprocess.Popen(
        args,
        stdin=subprocess.DEVNULL,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        errors="replace",
        bufsize=1,
        env=child_env(),
    )
    lines = []
    assert process.stdout is not None
    for raw in process.stdout:
        line = raw.rstrip("\n")
        lines.append(line)
        on_line(line)
    process.stdout.close()
    return process.wait(), "\n".join(lines)


def doctor():
    """Run `reims-ctl doctor`. Returns (exit status, output)."""
    ctl = ctl_path()
    if not ctl:
        return 127, "reims-ctl not found"
    result = run([ctl, "doctor"], timeout=240)
    return result.returncode, result.stdout


def list_vms():
    """The VMs reims-ctl knows: [{'name', 'dir', 'state', 'pid'}]."""
    ctl = ctl_path()
    if not ctl:
        return []
    result = run([ctl, "list", "--json"], timeout=60)
    if result.returncode != 0:
        raise RuntimeError(result.stdout.strip() or _("reims-ctl list failed"))
    try:
        data = json.loads(result.stdout or "[]")
    except ValueError as error:
        raise RuntimeError(_("unexpected output from reims-ctl list: %s") % error)
    out = []
    for entry in data:
        if not isinstance(entry, dict) or not entry.get("name"):
            continue
        out.append(
            {
                "name": entry.get("name", ""),
                "dir": entry.get("dir", ""),
                "state": entry.get("state", "stopped"),
                "pid": entry.get("pid"),
            }
        )
    return out


def parse_version_list(text):
    """The macOS versions in `reims-util online-installer list`: text rows `slug  name`, or JSON."""
    parsed = []
    text = text or ""
    try:
        data = json.loads(text)
    except ValueError:
        data = None
    if isinstance(data, dict):
        data = data.get("result")
    if isinstance(data, list):
        for item in data:
            if isinstance(item, dict) and item.get("slug"):
                parsed.append({"slug": item["slug"], "name": plain_version_name(item.get("name")) or item["slug"]})
        return parsed
    for line in text.splitlines():
        match = re.match(r"^([a-z0-9][a-z0-9.-]*)\s{2,}(\S.*)$", line.strip())
        if match:
            parsed.append({"slug": match.group(1), "name": plain_version_name(match.group(2))})
    return parsed


def versions():
    """macOS versions reims-util offers. Returns (list, note)."""
    note = None
    util = util_path()
    if util:
        try:
            result = run([util, "online-installer", "list"], timeout=120)
            if result.returncode == 0:
                parsed = parse_version_list(result.stdout)
                if parsed:
                    return parsed, None
            else:
                note = result.stdout.strip()
        except Exception as error:  # noqa: BLE001 - any failure falls back
            note = str(error)
    else:
        note = "reims-util not found"
    return list(FALLBACK_VERSIONS), note


def read_vm_config(directory):
    """Read a VM's settings from its vm.toml (best effort)."""
    config = {}
    if not directory or tomllib is None:
        return config
    try:
        with open(os.path.join(directory, "vm.toml"), "rb") as handle:
            config = tomllib.load(handle)
    except (OSError, ValueError):
        return {}
    display = config.get("display") or {}
    audio = config.get("audio") or {}
    network = config.get("network") or {}
    memory_mib = config.get("memory_mib")
    return {
        "cpus": config.get("cpus"),
        "memory_mib": memory_mib,
        "memory_gb": int(round(memory_mib / 1024)) if memory_mib else None,
        "resolution": display.get("resolution"),
        "borderless": bool(display.get("borderless")),
        "audio": audio.get("enabled"),
        "network": network.get("enabled"),
        "graphics": config.get("graphics"),
    }


def stdout_of(name, *args, timeout=120, extra_env=None):
    """Run `reims-ctl ARGS...` and return its output; raises on failure."""
    ctl = ctl_path()
    if not ctl:
        raise RuntimeError(_("reims-ctl not found"))
    result = run([ctl, name, *args], timeout=timeout, extra_env=extra_env)
    if result.returncode != 0:
        raise RuntimeError(result.stdout.strip() or _("reims-ctl %s failed") % name)
    return result.stdout


def start_vm(name):
    # A VM set to "borderless" fills the screen; the QEMU adapter adds that to the display when the
    # reims-ctl in use does not (newer upstream revisions leave it out).
    config = read_vm_config(os.path.join(_data_home(), "reims-ctl", "vms", name))
    extra = {"PULSAR_QEMU_FULLSCREEN": "1"} if config.get("borderless") else None
    return stdout_of("start", name, timeout=300, extra_env=extra)


def stop_vm(name, force=False):
    args = ["stop", name]
    if force:
        args.append("--force")
    return stdout_of(*args, timeout=3600)


def delete_vm(name):
    return stdout_of("delete", name, "--yes", timeout=300)


def logs(name, lines=300, serial=False):
    args = ["logs", name, "-n", str(lines)]
    if serial:
        args.append("--serial")
    return stdout_of(*args, timeout=120)


def create_command(
    name,
    version,
    cpus,
    memory_gb,
    disk_gb,
    resolution,
    borderless,
    audio,
    network,
    offline=False,
    start=False,
    graphics=None,
    installer=None,
):
    ctl = ctl_path()
    if not ctl:
        raise RuntimeError(_("reims-ctl not found"))
    # An installer already on disk is used where it is (nothing is downloaded or copied);
    # otherwise reims-ctl downloads it, reusing a file it finds in its installers folder.
    source = ["--installer", installer] if installer else ["--macos", version]
    args = [
        ctl,
        "create",
        name,
        *source,
        "--cpus",
        str(cpus),
        "--memory",
        "%dG" % memory_gb,
        "--disk-size",
        "%dG" % disk_gb,
        "--resolution",
        resolution,
        "--borderless=%s" % ("true" if borderless else "false"),
        "--audio=%s" % ("true" if audio else "false"),
        "--network=%s" % ("true" if network else "false"),
    ]
    if graphics:
        args.extend(["--graphics", graphics])
    if offline and not installer:
        args.append("--offline")
    if start:
        args.append("--start")
    return args


def set_command(
    name,
    cpus,
    memory_gb,
    resolution,
    borderless,
    audio,
    network,
):
    ctl = ctl_path()
    if not ctl:
        raise RuntimeError(_("reims-ctl not found"))
    return [
        ctl,
        "set",
        name,
        "--cpus",
        str(cpus),
        "--memory",
        "%dG" % memory_gb,
        "--resolution",
        resolution,
        "--borderless=%s" % ("true" if borderless else "false"),
        "--audio=%s" % ("true" if audio else "false"),
        "--network=%s" % ("true" if network else "false"),
    ]


# --------------------------------------------------------------------------- engine updates
def engine_revision():
    """The reims-vgpu revision of the engine in use (None when unknown)."""
    path = os.path.join(os.path.dirname(engine_bin_dir()), "engine.json")
    try:
        with open(path, "r", encoding="utf-8") as handle:
            return json.load(handle).get("reims_vgpu_rev")
    except (OSError, ValueError):
        return None


def latest_upstream_revision(timeout=15):
    """HEAD of the official reims-vgpu repository, or None when it cannot be reached."""
    git = shutil.which("git")
    if not git:
        return None
    try:
        result = subprocess.run(
            [git, "ls-remote", VGPU_UPSTREAM, "HEAD"],
            stdin=subprocess.DEVNULL,
            stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL,
            text=True,
            timeout=timeout,
            env=dict(os.environ, GIT_TERMINAL_PROMPT="0"),
        )
    except (OSError, subprocess.SubprocessError):
        return None
    line = result.stdout.strip().split("\n")[0] if result.returncode == 0 else ""
    revision = line.split("\t")[0].strip()
    return revision if len(revision) == 40 else None


def engine_check():
    """(in use, newest upstream, outdated). `outdated` is False when either is unknown."""
    current = engine_revision()
    latest = latest_upstream_revision()
    return current, latest, bool(current and latest and current != latest)


def engine_update_tools_missing():
    """Names of the tools the in-app update needs (git, cargo, patch) that are not installed."""
    path = os.pathsep.join([CARGO_BIN, os.environ.get("PATH", "")])
    return [tool for tool in ("git", "cargo", "patch") if not shutil.which(tool, path=path)]


def update_engine(on_line):
    """Build the newest upstream engine into the user's data directory. Returns (status, output).

    It is built beside the current one and swapped in only when everything succeeded, so a failed update
    (a patch that no longer applies, no network) leaves the working engine untouched.
    """
    final = user_engine_dir()
    staging = final + ".new"
    shutil.rmtree(staging, ignore_errors=True)
    os.makedirs(os.path.join(staging, "bin"), exist_ok=True)
    env_path = os.pathsep.join([CARGO_BIN, os.environ.get("PATH", "")])
    process = subprocess.Popen(
        [ENGINE_UPDATER, "--output", os.path.join(staging, "bin")],
        stdin=subprocess.DEVNULL,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        errors="replace",
        bufsize=1,
        env=dict(os.environ, PATH=env_path),
    )
    lines = []
    for raw in process.stdout:
        line = raw.rstrip("\n")
        lines.append(line)
        on_line(line)
    process.stdout.close()
    status = process.wait()
    if status == 0:
        shutil.rmtree(final + ".old", ignore_errors=True)
        if os.path.isdir(final):
            os.rename(final, final + ".old")
        os.rename(staging, final)
        shutil.rmtree(final + ".old", ignore_errors=True)
    else:
        shutil.rmtree(staging, ignore_errors=True)
    return status, "\n".join(lines)


# --------------------------------------------------------------------------- installers on disk
INSTALLER_EXTENSIONS = (".img", ".dmg")


def installers_dir():
    """Where reims-ctl keeps the macOS installers it downloads."""
    return os.path.join(_data_home(), "reims-ctl", "installers")


def describe_installer(filename):
    """(label, offline) for an installer file name, as reims-util names them."""
    stem = os.path.splitext(filename)[0]
    offline = "offline" in stem.lower()
    match = re.match(r"^macOS-(.+?)-(\d+(?:\.\d+)*)-([0-9A-Za-z]+)-offline-installer$", stem)
    if match:
        return "macOS %s %s (%s)" % (match.group(1).replace("-", " "), match.group(2), match.group(3)), True
    match = re.match(r"^macOS-(.+?)-(online|offline)-installer$", stem)
    if match:
        return "macOS %s" % match.group(1).replace("-", " "), match.group(2) == "offline"
    return stem, offline


def default_vm_name(path):
    """A VM name from an installer's file name, such as tahoe or tahoe-26.7.4."""
    stem = os.path.splitext(os.path.basename(path))[0]
    match = re.match(r"^macOS-(.+?)-(\d+(?:\.\d+)*)-[0-9A-Za-z]+-offline-installer$", stem)
    if match:
        raw = "%s-%s" % (match.group(1), match.group(2))
    else:
        match = re.match(r"^macOS-(.+?)-(?:online|offline)-installer$", stem)
        raw = match.group(1) if match else stem
    return re.sub(r"[^A-Za-z0-9_.-]+", "-", raw).strip("-").lower() or "macos"


def installer_entry(path):
    try:
        size = os.path.getsize(path)
    except OSError:
        return None
    label, offline = describe_installer(os.path.basename(path))
    return {"path": path, "label": label, "offline": offline, "size": size}


def local_installers():
    """macOS installers already on this computer: reims-ctl's downloads and likewise-named files in Downloads.

    Read only: nothing is moved, copied or deleted. Files still being downloaded (not named .img/.dmg)
    are not listed. Offline installers come first, then by name (newest release last in the name sort,
    so they are reversed to put it first).
    """
    found = []
    seen = set()
    candidates = []
    directory = installers_dir()
    try:
        for name in os.listdir(directory):
            candidates.append(os.path.join(directory, name))
    except OSError:
        pass
    downloads = os.path.expanduser("~/Downloads")
    try:
        for name in os.listdir(downloads):
            lowered = name.lower()
            if any(word in lowered for word in ("installer", "basesystem", "installassistant", "macos")):
                candidates.append(os.path.join(downloads, name))
    except OSError:
        pass
    for path in candidates:
        if not path.lower().endswith(INSTALLER_EXTENSIONS) or not os.path.isfile(path):
            continue
        real = os.path.realpath(path)
        if real in seen:
            continue
        seen.add(real)
        entry = installer_entry(path)
        if entry and entry["size"] > 100 * 1024 * 1024:
            found.append(entry)
    found.sort(key=lambda e: e["label"], reverse=True)
    found.sort(key=lambda e: not e["offline"])
    return found


def format_bytes(size):
    value = float(size)
    for unit in ("B", "KB", "MB", "GB"):
        if value < 1000 or unit == "GB":
            return ("%.1f %s" % (value, unit)) if unit in ("GB",) or value >= 10 else ("%d %s" % (value, unit))
        value /= 1000
    return "%d B" % size


def error_summary(output, limit=300):
    """The line of a failed command's output that says what went wrong."""
    lines = [line.strip() for line in (output or "").splitlines() if line.strip()]
    if not lines:
        return ""
    for line in reversed(lines):
        low = line.lower()
        if "error" in low or "failed" in low or "missing" in low or "cannot" in low or "refus" in low:
            return line[:limit]
    return lines[-1][:limit]


# --------------------------------------------------------------------------- diagnosis
# Doctor checks about things this app never uses: it creates x86-64 (q35) VMs only, with the
# distro's QEMU, and gives no USB devices to a guest.
def adapt_doctor(lines):
    """Rewrite `reims-ctl doctor` lines so failures that do not apply to this app are not shown as failures."""
    out = []
    qemu_ok = system_qemu() is not None
    for line in lines:
        if line.startswith("FAIL arm64 bundle") or line.startswith("FAIL qemu for vmapple-arm64"):
            out.append(
                "--   "
                + _("%s: not needed, this app creates x86-64 macOS VMs only")
                % line.split(":", 1)[0][5:].strip()
            )
        elif line.startswith("FAIL qemu:") and qemu_ok and not accelerated_qemu():
            out.append(
                "ok   qemu: "
                + _("using the system's QEMU (%s) through the adapter; reims-ctl's own build is not needed")
                % system_qemu()
            )
        else:
            out.append(line)
    return out
