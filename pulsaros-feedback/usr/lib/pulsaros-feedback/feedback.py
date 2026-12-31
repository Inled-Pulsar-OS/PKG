#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Pulsar OS - Feedback & System Logs Reporter
Collects the system info and logs into one .txt file, shows it, and opens the
Files app on a separate window with that file selected so the user can upload
it to Discord when support asks for it.

Other modes:
  --crash FILE                 report of a GNOME Shell crash (adds FILE to the log)
  --app-crash FILE --app NAME  dialog for an app that crashed or failed to start:
                               shows the error log with a "Copy logs" button

Translated with gettext; English is the fallback.
"""

import datetime
import gettext
import os
import platform
import subprocess
import sys
import threading
import urllib.parse

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")
from gi.repository import Adw, Gdk, Gio, GLib, Gtk

APP_ID = "es.inled.PulsarFeedback"
GITHUB_REPO_URL = "https://github.com/Inled-Pulsar-OS/PKG"
GITHUB_NEW_ISSUE_URL = f"{GITHUB_REPO_URL}/issues/new"

# Translations (English text is the msgid): /usr/share/locale/<lang>/LC_MESSAGES/pulsaros-feedback.mo
_t = gettext.translation("pulsaros-feedback", fallback=True)
_ = _t.gettext
ngettext = _t.ngettext
pgettext = _t.pgettext


def setup_icon_theme():
    """Ensures local icons are discovered if running uninstalled from source."""
    try:
        base_dir = os.path.dirname(os.path.abspath(__file__))
        local_icons = os.path.abspath(os.path.join(base_dir, "../../share/icons"))
        display = Gdk.Display.get_default()
        if display:
            theme = Gtk.IconTheme.get_for_display(display)
            if os.path.isdir(local_icons):
                theme.add_search_path(local_icons)
    except Exception:
        pass


def get_default_log_dir():
    """Returns a user-friendly directory for saving the log file."""
    home = os.path.expanduser("~")
    for folder in ["Descargas", "Downloads", "Documentos", "Documents"]:
        p = os.path.join(home, folder)
        if os.path.isdir(p):
            return p
    return "/tmp"


def get_system_info():
    """Gathers technical system specifications."""
    info = []

    # OS Version
    os_name = "Pulsar OS"
    if os.path.exists("/etc/os-release"):
        try:
            with open("/etc/os-release", "r", encoding="utf-8") as f:
                for line in f:
                    if line.startswith("PRETTY_NAME="):
                        os_name = line.split("=", 1)[1].strip().strip('"')
                        break
        except Exception:
            pass
    info.append(f"{_("System")}: {os_name}")

    # Kernel & Arch
    kernel = f"{platform.system()} {platform.release()} ({platform.machine()})"
    info.append(f"{_("Kernel")}: {kernel}")

    # Desktop Environment & Session
    desktop = os.environ.get("XDG_CURRENT_DESKTOP", "GNOME / Unknown")
    session_type = os.environ.get("XDG_SESSION_TYPE", "Unknown")
    info.append(f"{_("Desktop Environment")}: {desktop} ({session_type})")

    # Uptime
    try:
        res = subprocess.run(["uptime", "-p"], capture_output=True, text=True, check=False)
        uptime = res.stdout.strip() if res.returncode == 0 else "N/A"
    except Exception:
        uptime = "N/A"
    info.append(f"{_("Uptime")}: {uptime}")

    # RAM
    try:
        with open("/proc/meminfo", "r", encoding="utf-8") as f:
            for line in f:
                if line.startswith("MemTotal:"):
                    mem_kb = int(line.split()[1])
                    mem_gb = round(mem_kb / (1024 * 1024), 2)
                    info.append(f"{_("RAM Memory")}: {mem_gb} GB")
                    break
    except Exception:
        pass

    # CPU
    try:
        with open("/proc/cpuinfo", "r", encoding="utf-8") as f:
            for line in f:
                if "model name" in line:
                    cpu_name = line.split(":", 1)[1].strip()
                    info.append(f"{_("Processor")}: {cpu_name}")
                    break
    except Exception:
        pass

    # GPU
    try:
        lspci = subprocess.run(["lspci"], capture_output=True, text=True, check=False)
        gpus = []
        for line in lspci.stdout.splitlines():
            if any(term in line.lower() for term in ["vga compatible controller", "3d controller", "display controller"]):
                parts = line.split(":", 2)
                if len(parts) >= 3:
                    gpus.append(parts[2].strip())
        if gpus:
            info.append(f"{_("Graphics")}: {', '.join(gpus)}")
    except Exception:
        pass

    return "\n".join(f"- {line}" for line in info)


def get_boot_logs():
    """Gathers all logs since current system boot (journalctl -b)."""
    try:
        proc = subprocess.run(
            ["journalctl", "-b", "--no-pager"],
            capture_output=True,
            text=True,
            errors="replace",
            check=False,
        )
        if proc.returncode == 0 and proc.stdout:
            return proc.stdout
        elif proc.stderr:
            return _("Error reading logs: {error}").format(error=proc.stderr)
    except Exception as e:
        return _("Error executing journalctl: {error}").format(error=e)
    return _("Could not retrieve journalctl logs.")


def get_boot_errors():
    """Gathers high-priority error logs from current boot."""
    try:
        proc = subprocess.run(
            ["journalctl", "-b", "-p", "3", "-n", "35", "--no-pager"],
            capture_output=True,
            text=True,
            errors="replace",
            check=False,
        )
        if proc.returncode == 0 and proc.stdout.strip():
            return proc.stdout.strip()
    except Exception:
        pass
    return _("No critical errors detected in journalctl.")


def write_report(extra=""):
    """Writes the report txt and returns (path, text)."""
    sys_info = get_system_info()
    boot_errors = get_boot_errors()
    boot_logs = get_boot_logs()
    text = (f"=== PULSAR OS SYSTEM INFO ===\n{sys_info}\n\n"
            + (f"=== CRASH REPORT ===\n{extra}\n\n" if extra else "")
            + f"=== BOOT ERRORS ===\n{boot_errors}\n\n"
            f"=== BOOT LOGS (journalctl -b) ===\n{boot_logs}\n")
    stamp = datetime.datetime.now().strftime("%Y%m%d_%H%M%S")
    for d in (get_default_log_dir(), "/tmp"):
        path = os.path.join(d, f"pulsar_logs_{stamp}.txt")
        try:
            with open(path, "w", encoding="utf-8") as f:
                f.write(text)
            return path, text
        except Exception:
            continue
    return "", text


def copy_to_clipboard(text):
    display = Gdk.Display.get_default()
    if display:
        display.get_clipboard().set(text)


def show_in_files(path):
    """Opens the file manager in its own window with the file selected."""
    for cmd in (["nautilus", "--new-window", "--select", path],
                ["nautilus", "--select", path],
                ["xdg-open", os.path.dirname(path)]):
        try:
            subprocess.Popen(cmd, start_new_session=True)
            return
        except Exception:
            continue


def _text_view(text):
    buf = Gtk.TextBuffer()
    buf.set_text(text)
    tv = Gtk.TextView(buffer=buf, editable=False, cursor_visible=False, monospace=True)
    tv.set_wrap_mode(Gtk.WrapMode.WORD_CHAR)
    tv.set_top_margin(8)
    tv.set_bottom_margin(8)
    tv.set_left_margin(10)
    tv.set_right_margin(10)
    sw = Gtk.ScrolledWindow()
    sw.set_child(tv)
    sw.set_vexpand(True)
    sw.add_css_class("card")
    return sw


class FeedbackWindow(Adw.ApplicationWindow):
    """Shows the generated log file, nothing else."""

    def __init__(self, app, crash_file=None):
        super().__init__(application=app, title=_("Pulsar Feedback"))
        self.set_default_size(680, 560)
        self.crash_file = crash_file
        self.path = ""
        self.text = ""

        self.toast = Adw.ToastOverlay()
        tv = Adw.ToolbarView()
        tv.add_top_bar(Adw.HeaderBar())
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=12)
        for m in ("top", "bottom", "start", "end"):
            getattr(box, f"set_margin_{m}")(18)

        self.title_lbl = Gtk.Label(label=_("Preparing the log file…"), xalign=0)
        self.title_lbl.add_css_class("title-2")
        box.append(self.title_lbl)
        self.info_lbl = Gtk.Label(
            label=_("If we ask you for it on Discord, upload this file there."),
            xalign=0, wrap=True)
        self.info_lbl.add_css_class("dim-label")
        box.append(self.info_lbl)

        self.preview = Gtk.Box()
        self.preview.set_vexpand(True)
        spin = Gtk.Spinner(spinning=True, halign=Gtk.Align.CENTER, valign=Gtk.Align.CENTER)
        spin.set_size_request(32, 32)
        self.preview.append(spin)
        self.preview.set_hexpand(True)
        box.append(self.preview)

        row = Gtk.Box(spacing=8, halign=Gtk.Align.END)
        self.btn_copy = Gtk.Button(label=_("Copy"), sensitive=False)
        self.btn_copy.connect("clicked", self._copy)
        self.btn_files = Gtk.Button(label=_("Show in Files"), sensitive=False)
        self.btn_files.add_css_class("suggested-action")
        self.btn_files.connect("clicked", lambda *_a: show_in_files(self.path) if self.path else None)
        row.append(self.btn_copy)
        row.append(self.btn_files)
        box.append(row)

        tv.set_content(box)
        self.toast.set_child(tv)
        self.set_content(self.toast)
        threading.Thread(target=self._work, daemon=True).start()

    def _work(self):
        extra = ""
        if self.crash_file:
            try:
                with open(self.crash_file, encoding="utf-8", errors="replace") as f:
                    extra = f.read()[-30000:]
            except Exception:
                pass
        path, text = write_report(extra)
        GLib.idle_add(self._done, path, text)

    def _done(self, path, text):
        self.path, self.text = path, text
        self.title_lbl.set_text(os.path.basename(path) if path else _("Could not save the file"))
        if path:
            self.info_lbl.set_text(_("Saved in {folder}. If we ask you for it on Discord, upload this file there.").format(folder=os.path.dirname(path)))
        child = self.preview.get_first_child()
        while child:
            nxt = child.get_next_sibling()
            self.preview.remove(child)
            child = nxt
        sw = _text_view(text[:200000])
        sw.set_hexpand(True)
        self.preview.append(sw)
        self.btn_copy.set_sensitive(True)
        self.btn_files.set_sensitive(bool(path))

    def _copy(self, _b):
        copy_to_clipboard(self.text)
        self.toast.add_toast(Adw.Toast(title=_("Copied")))


class AppCrashWindow(Adw.ApplicationWindow):
    """\"X closed unexpectedly\" dialog with the error log and a Copy button."""

    def __init__(self, app, log_file, app_name):
        super().__init__(application=app, title=app_name)
        self.set_default_size(620, 460)
        try:
            with open(log_file, encoding="utf-8", errors="replace") as f:
                self.text = f.read()
        except Exception:
            self.text = ""
        self.toast = Adw.ToastOverlay()
        tv = Adw.ToolbarView()
        tv.add_top_bar(Adw.HeaderBar())
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=12)
        for m in ("top", "bottom", "start", "end"):
            getattr(box, f"set_margin_{m}")(18)
        t = Gtk.Label(label=_("{app} could not run").format(app=app_name), xalign=0, wrap=True)
        t.add_css_class("title-2")
        box.append(t)
        d = Gtk.Label(label=_("The application closed unexpectedly or could not start. You can copy the error log and send it to us."),
                      xalign=0, wrap=True)
        d.add_css_class("dim-label")
        box.append(d)
        box.append(_text_view(self.text or _("(no log available)")))
        row = Gtk.Box(spacing=8, halign=Gtk.Align.END)
        close = Gtk.Button(label=_("Close"))
        close.connect("clicked", lambda *_a: self.close())
        cp = Gtk.Button(label=_("Copy logs"))
        cp.add_css_class("suggested-action")
        cp.connect("clicked", self._copy)
        row.append(close)
        row.append(cp)
        box.append(row)
        tv.set_content(box)
        self.toast.set_child(tv)
        self.set_content(self.toast)

    def _copy(self, _b):
        copy_to_clipboard(self.text)
        self.toast.add_toast(Adw.Toast(title=_("Logs copied")))


class PulsarFeedbackApp(Adw.Application):
    def __init__(self, crash_file=None, app_crash=None, app_name=""):
        super().__init__(application_id=APP_ID, flags=Gio.ApplicationFlags.NON_UNIQUE)
        self.crash_file, self.app_crash, self.app_name = crash_file, app_crash, app_name

    def do_activate(self):
        setup_icon_theme()
        if self.app_crash:
            win = AppCrashWindow(self, self.app_crash, self.app_name or _("Application"))
        else:
            win = FeedbackWindow(self, self.crash_file)
        win.present()


def _pop_arg(name):
    if name in sys.argv:
        i = sys.argv.index(name)
        val = sys.argv[i + 1] if i + 1 < len(sys.argv) else None
        del sys.argv[i:i + 2]
        return val
    return None


def main():
    crash = _pop_arg("--crash")
    app_crash = _pop_arg("--app-crash")
    app_name = _pop_arg("--app") or ""
    return PulsarFeedbackApp(crash, app_crash, app_name).run(sys.argv)


if __name__ == "__main__":
    sys.exit(main())
