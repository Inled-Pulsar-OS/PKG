"""
FlyDrop Main Daemon Service
Integrates UDP Discovery, HTTP/HTTPS LocalSend v2 Server, D-Bus Interface,
AyatanaAppIndicator3 System Tray Icon, and Visual Dialog Launchers.
"""

import os
import sys
import time
import json
import logging
import threading
import subprocess

# Ensure base paths are in sys.path
BASE_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
if BASE_DIR not in sys.path:
    sys.path.insert(0, BASE_DIR)

import gi
gi.require_version("GLib", "2.0")
gi.require_version("Gio", "2.0")

try:
    gi.require_version("Gtk", "3.0")
    from gi.repository import Gtk
except (ValueError, ImportError):
    Gtk = None

try:
    gi.require_version("AyatanaAppIndicator3", "0.1")
    from gi.repository import AyatanaAppIndicator3 as AppIndicator
except (ValueError, ImportError):
    try:
        gi.require_version("AppIndicator3", "0.1")
        from gi.repository import AppIndicator3 as AppIndicator
    except (ValueError, ImportError):
        AppIndicator = None

from gi.repository import GLib, Gio

import dbus
import dbus.service
import dbus.mainloop.glib

from daemon.config import Config
from daemon.discovery import DeviceDiscovery
from daemon.localsend_protocol import LocalSendServer, LocalSendClient
from ui.i18n import _, ngettext

logging.basicConfig(level=logging.INFO, format="%(asctime)s [%(name)s] [%(levelname)s]: %(message)s")
logger = logging.getLogger("FlyDrop.Daemon")

DBUS_SERVICE_NAME = "es.pulsaros.FlyDrop"
DBUS_OBJECT_PATH = "/es/pulsaros/FlyDrop"
DBUS_INTERFACE_NAME = "es.pulsaros.FlyDrop"

# The Control Center widget (GNOME Shell extension macos-control-centre-lg) owns
# this name while it is running. It is how the daemon knows that the UI (send,
# settings, incoming prompt, received text) can be shown inside the shell; when
# nobody owns it the old GTK dialogs are launched instead.
SHELL_UI_BUS_NAME = "es.pulsaros.FlyDrop.Shell"
SHELL_UI_OBJECT_PATH = "/es/pulsaros/FlyDrop/Shell"
SHELL_UI_INTERFACE = "es.pulsaros.FlyDrop.Shell"

# Deteccion de corte: si una sesion en curso no ve bytes durante
# STALL_WARN_S s, la UI muestra 'sin datos' (el corte duro a los
# STALL_ABORT_S s del protocolo lo hace el servidor).
STALL_WARN_S = 5.0
STALL_SPEED_TEXT = "⚠ " + _("no data")
STALL_MESSAGE = _("No data from the device. Is the phone screen on?")


def get_gui_env():
    env = dict(os.environ)
    if "DISPLAY" not in env:
        env["DISPLAY"] = ":0"
    if "WAYLAND_DISPLAY" not in env:
        xdg_runtime = env.get("XDG_RUNTIME_DIR", "/run/user/1000")
        if os.path.exists(os.path.join(xdg_runtime, "wayland-0")):
            env["WAYLAND_DISPLAY"] = "wayland-0"
    return env


def ensure_gui_env():
    """Complete os.environ with the graphical session variables, in-process.

    flydrop.service can be started by systemd before gnome-session has run
    ``systemctl import-environment``: GTK then initialises without a screen
    and creating the AppIndicator tray segfaults inside libgtk. Probing the
    runtime sockets makes Gtk.init_check() succeed and the tray come up no
    matter whether systemd or the autostart .desktop started the daemon.
    """
    if not os.environ.get("WAYLAND_DISPLAY"):
        xdg_runtime = os.environ.get("XDG_RUNTIME_DIR") or f"/run/user/{os.getuid()}"
        try:
            sockets = sorted(
                name for name in os.listdir(xdg_runtime)
                if name.startswith("wayland-") and not name.endswith("-lock")
            )
        except OSError:
            sockets = []
        if sockets:
            os.environ["WAYLAND_DISPLAY"] = sockets[0]

    if not os.environ.get("DISPLAY"):
        try:
            xs = sorted(
                name for name in os.listdir("/tmp/.X11-unix")
                if name.startswith("X")
            )
        except OSError:
            xs = []
        if xs:
            os.environ["DISPLAY"] = f":{xs[0][1:]}"


class FlyDropDBusService(dbus.service.Object):
    def __init__(self, bus, daemon_instance):
        self.daemon = daemon_instance
        bus_name = dbus.service.BusName(DBUS_SERVICE_NAME, bus)
        super().__init__(bus_name, DBUS_OBJECT_PATH)

    @dbus.service.method(DBUS_INTERFACE_NAME, out_signature="s")
    def GetDiscoveredDevices(self):
        devices = self.daemon.discovery.get_devices()
        return json.dumps(devices, ensure_ascii=False)

    @dbus.service.method(DBUS_INTERFACE_NAME, in_signature="ss", out_signature="s")
    def SendFiles(self, target_ip, file_paths_json):
        try:
            file_paths = json.loads(file_paths_json)
            session_id = self.daemon.send_files(target_ip, file_paths)
            return session_id
        except Exception as e:
            logger.error(f"Error in SendFiles D-Bus call: {e}")
            return f"error: {e}"

    @dbus.service.method(DBUS_INTERFACE_NAME, in_signature="ss", out_signature="s")
    def SendText(self, target_ip, text):
        try:
            session_id = self.daemon.send_text(target_ip, text)
            return session_id
        except Exception as e:
            logger.error(f"Error in SendText D-Bus call: {e}")
            return f"error: {e}"

    @dbus.service.method(DBUS_INTERFACE_NAME, out_signature="s")
    def GetConfig(self):
        return json.dumps(self.daemon.config.data, ensure_ascii=False)

    @dbus.service.method(DBUS_INTERFACE_NAME, in_signature="ss", out_signature="b")
    def SetConfig(self, key, value_json):
        try:
            val = json.loads(value_json)
            self.daemon.config.set_value(key, val)
            if key == "auto_accept" and self.daemon.indicator_auto_accept_item:
                self.daemon.indicator_auto_accept_item.set_active(bool(val))
            return True
        except Exception as e:
            logger.error(f"Error in SetConfig D-Bus call: {e}")
            return False

    @dbus.service.method(DBUS_INTERFACE_NAME, in_signature="sb", out_signature="b")
    def RespondTransfer(self, session_id, accept):
        return self.daemon.respond_transfer(session_id, accept)

    @dbus.service.method(DBUS_INTERFACE_NAME, in_signature="s", out_signature="s")
    def GetTransferStatus(self, session_id):
        status_info = dict(self.daemon.transfer_states.get(session_id, {
            "session_id": session_id,
            "status": "unknown",
            "progress": 0.0,
            "speed_str": "",
            "current_file": "",
            "total_bytes_str": "",
            "success": False,
            "message": ""
        }))
        stalled = False
        if status_info.get("status") == "in_progress":
            age = time.time() - self.daemon.transfer_updated_at.get(session_id, time.time())
            stalled = age >= STALL_WARN_S
        status_info["stalled"] = stalled
        if stalled:
            status_info["speed_str"] = STALL_SPEED_TEXT
            status_info["message"] = STALL_MESSAGE
        return json.dumps(status_info, ensure_ascii=False)

    @dbus.service.method(DBUS_INTERFACE_NAME, out_signature="b")
    def TriggerScan(self):
        self.daemon.discovery.send_announcement(is_announcement=False)
        return True

    @dbus.service.method(DBUS_INTERFACE_NAME, out_signature="b")
    def OpenDownloadsFolder(self):
        dest = self.daemon.config.download_dir
        try:
            subprocess.Popen(["xdg-open", dest], env=get_gui_env())
            return True
        except Exception as e:
            logger.error(f"Error opening downloads folder: {e}")
            return False

    @dbus.service.method(DBUS_INTERFACE_NAME, in_signature="s", out_signature="b")
    def OpenSendDialog(self, file_paths_json):
        try:
            paths = json.loads(file_paths_json) if file_paths_json and file_paths_json.strip() else []
        except Exception:
            paths = []
        return self.daemon.open_ui("send", paths=paths)

    @dbus.service.method(DBUS_INTERFACE_NAME, out_signature="b")
    def OpenSend(self):
        return self.daemon.open_ui("send")

    @dbus.service.method(DBUS_INTERFACE_NAME, in_signature="as", out_signature="b")
    def SendFilesUI(self, paths):
        """Open the FlyDrop page with these files ready to be sent (the user
        then picks the recipient). Falls back to the GTK dialog."""
        return self.daemon.open_ui("send", paths=[str(p) for p in paths])

    @dbus.service.method(DBUS_INTERFACE_NAME, in_signature="s", out_signature="b")
    def SendTextUI(self, text):
        """Same for a piece of text."""
        return self.daemon.open_ui("send", text=str(text))

    @dbus.service.method(DBUS_INTERFACE_NAME, out_signature="b")
    def OpenSettingsDialog(self):
        return self.daemon.open_ui("settings")

    # Signals
    @dbus.service.signal(DBUS_INTERFACE_NAME, signature="s")
    def DeviceFound(self, device_json):
        pass

    @dbus.service.signal(DBUS_INTERFACE_NAME, signature="s")
    def DeviceLost(self, fingerprint):
        pass

    @dbus.service.signal(DBUS_INTERFACE_NAME, signature="ssss")
    def IncomingTransferRequest(self, session_id, sender_alias, files_summary, total_size_str):
        pass

    @dbus.service.signal(DBUS_INTERFACE_NAME, signature="ssss")
    def TextReceived(self, session_id, sender_alias, text, sender_ip):
        pass

    @dbus.service.signal(DBUS_INTERFACE_NAME, signature="sdsss")
    def TransferProgress(self, session_id, progress, speed_str, current_file, total_bytes_str):
        pass

    @dbus.service.signal(DBUS_INTERFACE_NAME, signature="sbs")
    def TransferCompleted(self, session_id, success, message):
        pass


class FlyDropDaemon:
    def __init__(self):
        self.config = Config.get()
        self.pending_decisions = {}
        self.active_transfers = {}
        self.transfer_states = {}
        self.transfer_updated_at = {}   # sid -> ultimo byte visto (deteccion de corte)
        self.dbus_service = None
        self.main_loop = None
        self.indicator = None
        self.indicator_auto_accept_item = None
        self._tray_retry_id = None
        self._tray_retry_count = 0

        self.discovery = DeviceDiscovery(
            on_device_found=self._on_device_found,
            on_device_lost=self._on_device_lost
        )

        self.server = LocalSendServer(
            discovery_service=self.discovery,
            on_transfer_request=self._on_incoming_transfer_request,
            on_progress=self._on_transfer_progress,
            on_completed=self._on_transfer_completed
        )

        self.client = LocalSendClient()

    def _setup_indicator(self):
        # On GNOME (Pulsar OS) FlyDrop lives in the Control Center, optionally
        # pinned to the top bar as its own button: no second tray icon.
        desktop = os.environ.get("XDG_CURRENT_DESKTOP", "").lower()
        if "gnome" in desktop:
            logger.info("GNOME session: FlyDrop UI is in the Control Center, no tray icon")
            return
        if not AppIndicator or not Gtk:
            logger.warning("AyatanaAppIndicator3 / AppIndicator3 / Gtk not available, skipping panel tray indicator")
            return

        # GTK widget creation segfaults without a screen, and Gtk.init_check()
        # is the only safe way to find out whether there is one: initialise
        # GTK explicitly (filling in missing display variables first) and, when
        # no usable session exists *yet*, retry in a few seconds instead of
        # giving up — at boot the daemon is often started before the desktop.
        ensure_gui_env()
        try:
            # Not `gtk_ready, _ = ...`: that would shadow the i18n `_`
            # helper used below inside this method.
            gtk_ready = Gtk.init_check()[0]
        except Exception as e:
            logger.warning("Gtk.init_check failed (%s), deferring panel tray indicator", e)
            self._schedule_tray_retry()
            return
        if not gtk_ready:
            if self._tray_retry_count:
                logger.debug("Still no usable graphical session (attempt %d), daemon keeps running",
                             self._tray_retry_count + 1)
            else:
                logger.info("No usable graphical session yet, deferring panel tray indicator (daemon keeps running)")
            self._schedule_tray_retry()
            return

        try:
            self.indicator = AppIndicator.Indicator.new(
                "flydrop-indicator",
                "flydrop-symbolic",
                AppIndicator.IndicatorCategory.APPLICATION_STATUS
            )
            self.indicator.set_status(AppIndicator.IndicatorStatus.ACTIVE)

            menu = Gtk.Menu()

            # 0. Send
            send_item = Gtk.MenuItem(label=_("Send..."))
            send_item.connect("activate", lambda w: self._open_send())
            menu.append(send_item)

            menu.append(Gtk.SeparatorMenuItem())

            # 1. Receive without asking (checkbox)
            self.indicator_auto_accept_item = Gtk.CheckMenuItem(label=_("Receive without asking"))
            self.indicator_auto_accept_item.set_active(self.config.auto_accept)
            self.indicator_auto_accept_item.connect("toggled", self._on_indicator_auto_accept_toggled)
            menu.append(self.indicator_auto_accept_item)

            # Separator
            menu.append(Gtk.SeparatorMenuItem())

            # 2. Open Downloads
            open_downloads_item = Gtk.MenuItem(label=_("Open Downloads"))
            open_downloads_item.connect("activate", lambda w: self._open_downloads())
            menu.append(open_downloads_item)

            # 3. Settings
            settings_item = Gtk.MenuItem(label=_("Settings..."))
            settings_item.connect("activate", lambda w: self._open_settings())
            menu.append(settings_item)

            # Separator
            menu.append(Gtk.SeparatorMenuItem())

            # 4. Quit
            quit_item = Gtk.MenuItem(label=_("Quit"))
            quit_item.connect("activate", lambda w: self.shutdown())
            menu.append(quit_item)

            menu.show_all()
            self.indicator.set_menu(menu)
            logger.info("AyatanaAppIndicator tray icon initialized successfully")
        except Exception as e:
            logger.error(f"Failed to setup AppIndicator: {e}")

    def _schedule_tray_retry(self):
        """Reintenta crear el indicador en 10 s hasta que haya sesion grafica."""
        if self._tray_retry_id is not None:
            return
        self._tray_retry_count += 1
        self._tray_retry_id = GLib.timeout_add_seconds(10, self._retry_indicator)

    def _retry_indicator(self):
        self._tray_retry_id = None
        if self.indicator is None:
            self._setup_indicator()
        return GLib.SOURCE_REMOVE

    def _on_indicator_auto_accept_toggled(self, widget):
        new_val = widget.get_active()
        self.config.set_value("auto_accept", new_val)
        logger.info(f"Auto-accept changed via indicator: {new_val}")

    def shell_ui_available(self):
        """True while the Control Center extension owns SHELL_UI_BUS_NAME."""
        try:
            return bool(dbus.SessionBus().name_has_owner(SHELL_UI_BUS_NAME))
        except Exception:
            return False

    def open_ui(self, page, paths=None, text=None):
        """Show the FlyDrop UI ('send' or 'settings').

        Preferred: the Control Center widget (a call to the shell extension).
        If the extension is not running, or the call fails, the GTK dialog is
        launched so nothing is lost. Returns False only when neither worked.
        """
        paths = [p for p in (paths or []) if p]
        if self.shell_ui_available():
            try:
                proxy = dbus.SessionBus().get_object(SHELL_UI_BUS_NAME, SHELL_UI_OBJECT_PATH)
                iface = dbus.Interface(proxy, SHELL_UI_INTERFACE)
                iface.Open(
                    page, dbus.Array(paths, signature="s"), text or "",
                    reply_handler=lambda: None,
                    error_handler=lambda e: self._shell_open_failed(page, paths, text, e),
                    timeout=10,
                )
                return True
            except Exception as e:
                logger.warning("Shell UI call failed (%s), using the GTK dialog", e)
        return self._gtk_fallback(page, paths, text)

    def _shell_open_failed(self, page, paths, text, error):
        """The Control Center did not answer Open(). While its name is still
        owned the widget is there (just slow or busy): a GTK dialog on top of it
        would be the very duplicate this avoids, so only a vanished extension
        gets the fallback."""
        if self.shell_ui_available():
            logger.warning("Shell UI Open(%s) failed (%s) but the extension is running: no GTK dialog", page, error)
            return
        self._gtk_fallback(page, paths, text, error)

    def _gtk_fallback(self, page, paths, text, error=None):
        if error is not None:
            logger.warning("Shell UI did not answer (%s), using the GTK dialog", error)
        script = "settings_dialog.py" if page == "settings" else "send_dialog.py"
        ui_script = os.path.join(BASE_DIR, "ui", script)
        if not os.path.exists(ui_script):
            ui_script = "/usr/share/flydrop/ui/" + script
        cmd = [sys.executable, ui_script]
        if page != "settings":
            if paths:
                cmd.extend(["--files", json.dumps(paths)])
            elif text:
                cmd.extend(["--text", text])
        try:
            subprocess.Popen(cmd, env=get_gui_env())
            return True
        except Exception as e:
            logger.error(f"Error opening the {page} dialog: {e}")
            return False

    def _open_downloads(self):
        dest = self.config.download_dir
        try:
            subprocess.Popen(["xdg-open", dest], env=get_gui_env())
        except Exception as e:
            logger.error(f"Error opening downloads folder: {e}")

    def _open_settings(self):
        self.open_ui("settings")

    def _open_send(self):
        self.open_ui("send")

    def _on_device_found(self, device):
        logger.info(f"Device found: {device.get('alias')} ({device.get('ip')}) [{device.get('deviceModel')}]")
        if self.dbus_service:
            GLib.idle_add(self.dbus_service.DeviceFound, json.dumps(device, ensure_ascii=False))

    def _on_device_lost(self, device):
        logger.info(f"Device lost: {device.get('alias')} ({device.get('fingerprint')})")
        if self.dbus_service:
            GLib.idle_add(self.dbus_service.DeviceLost, device.get("fingerprint"))

    def _touch_transfer(self, session_id):
        """Marca la ultima actividad de la sesion para detectar cortes."""
        self.transfer_updated_at[session_id] = time.time()

    def _on_incoming_transfer_request(self, session, decision_callback=None, accepted=False):
        sender_alias = session.sender_info.get("alias", _("LocalSend device"))
        files_count = len(session.files_dict)
        first_file = next(iter(session.files_dict.values()), {}).get("fileName", _("File"))
        summary = first_file if files_count == 1 else f"{first_file} (+{files_count - 1})"
        size_mb = session.total_size / (1024 * 1024)
        size_str = f"{size_mb:.1f} MB" if size_mb >= 1.0 else f"{session.total_size / 1024:.1f} KB"

        logger.info(f"Incoming transfer request from '{sender_alias}': {summary} ({size_str})")

        self.transfer_states[session.session_id] = {
            "session_id": session.session_id,
            "status": "in_progress" if accepted else "prompt",
            "progress": 0.0,
            "speed_str": "0 KB/s",
            "current_file": summary,
            "total_bytes_str": size_str,
            "success": False,
            "message": ""
        }

        self._touch_transfer(session.session_id)

        if accepted:
            self._launch_transfer_ui(session.session_id, sender_alias, summary, is_incoming=True)
            return

        if decision_callback:
            self.pending_decisions[session.session_id] = decision_callback

        if self.dbus_service:
            GLib.idle_add(
                self.dbus_service.IncomingTransferRequest,
                session.session_id,
                sender_alias,
                summary,
                size_str
            )

        # The Control Center widget shows the request itself (inline in the
        # FlyDrop page plus a notification with Accept / Decline) after the
        # IncomingTransferRequest signal above; the GTK prompt is only the
        # fallback when that extension is not running.
        if self.shell_ui_available():
            return
        prompt_script = os.path.join(BASE_DIR, "ui", "prompt_dialog.py")
        if not os.path.exists(prompt_script):
            prompt_script = "/usr/share/flydrop/ui/prompt_dialog.py"
        try:
            subprocess.Popen([
                sys.executable, prompt_script,
                "--session", session.session_id,
                "--sender", sender_alias,
                "--summary", summary,
                "--size", size_str
            ], env=get_gui_env())
        except Exception as e:
            logger.error(f"Error launching prompt dialog: {e}")

    def respond_transfer(self, session_id, accept):
        cb = self.pending_decisions.pop(session_id, None)
        if cb:
            cb(accept)
            if accept:
                session = self.server.active_sessions.get(session_id)
                sender_alias = session.sender_info.get("alias", _("Device")) if session else _("Remote device")
                summary = _("Receiving files...")
                if session_id in self.transfer_states:
                    self.transfer_states[session_id]["status"] = "in_progress"
                self._touch_transfer(session_id)
                self._launch_transfer_ui(session_id, sender_alias, summary, is_incoming=True)
            else:
                if session_id in self.transfer_states:
                    self.transfer_states[session_id]["status"] = "rejected"
            return True
        return False

    def _on_transfer_progress(self, session):
        self._touch_transfer(session.session_id)
        # Nunca por encima de 1: los reintentos de un archivo descartan el
        # progreso anterior, pero por si acaso se salta el techo.
        fraction = session.transferred_bytes / session.total_size if session.total_size > 0 else 0.0
        fraction = min(1.0, fraction)
        speed_mb = session.speed / (1024 * 1024)
        speed_str = f"{speed_mb:.1f} MB/s" if speed_mb >= 1.0 else f"{session.speed / 1024:.0f} KB/s"
        total_mb = session.total_size / (1024 * 1024)
        total_str = f"{total_mb:.1f} MB"

        self.transfer_states[session.session_id] = {
            "session_id": session.session_id,
            "status": "in_progress",
            "progress": float(fraction),
            "speed_str": speed_str,
            "current_file": session.current_file_name,
            "total_bytes_str": total_str,
            "success": False,
            "message": ""
        }

        if self.dbus_service:
            GLib.idle_add(
                self.dbus_service.TransferProgress,
                session.session_id,
                float(fraction),
                speed_str,
                session.current_file_name,
                total_str
            )

    def _on_transfer_completed(self, session, success, message):
        logger.info(f"Transfer {session.session_id} completed: success={success}, msg={message}")

        self.transfer_states[session.session_id] = {
            "session_id": session.session_id,
            "status": "completed" if success else "failed",
            "progress": 1.0 if success else 0.0,
            "speed_str": "",
            "current_file": session.current_file_name,
            "total_bytes_str": "",
            "success": bool(success),
            "message": str(message)
        }

        if self.dbus_service:
            GLib.idle_add(
                self.dbus_service.TransferCompleted,
                session.session_id,
                success,
                message
            )

        # If incoming transfer was successful, auto-open the received file
        # or show the text dialog if the transfer was text
        if success and session.is_incoming and session.saved_files:
            last_file = session.saved_files[-1]
            first_meta = next(iter(session.files_dict.values()), {})
            mime_type = first_meta.get("fileType", "")
            fname = first_meta.get("fileName", "")
            is_text = len(session.files_dict) == 1 and (
                mime_type in ("text", "text/plain") or
                fname in ("texto.txt", "text.txt") or
                first_meta.get("preview") is not None
            )

            if is_text and self.shell_ui_available():
                try:
                    with open(last_file, "r", encoding="utf-8", errors="replace") as fh:
                        content = fh.read(1024 * 1024)
                    if self.dbus_service:
                        GLib.idle_add(
                            self.dbus_service.TextReceived,
                            session.session_id,
                            session.sender_info.get("alias", _("LocalSend device")),
                            content,
                            getattr(session, "sender_ip", "") or "",
                        )
                except Exception as e:
                    logger.error(f"Error reading received text: {e}")
            elif is_text:
                text_script = os.path.join(BASE_DIR, "ui", "text_dialog.py")
                if not os.path.exists(text_script):
                    text_script = "/usr/share/flydrop/ui/text_dialog.py"
                try:
                    sender = session.sender_info.get("alias", "Dispositivo")
                    sender_ip = getattr(session, "sender_ip", "") or ""
                    sender_port = str(session.sender_info.get("port", 53317))
                    sender_proto = str(session.sender_info.get("protocol", "https"))
                    subprocess.Popen([
                        sys.executable, text_script,
                        "--file", last_file,
                        "--sender", sender,
                        "--ip", sender_ip,
                        "--port", sender_port,
                        "--protocol", sender_proto,
                    ], env=get_gui_env())
                except Exception as e:
                    logger.error(f"Error launching text dialog: {e}")
            elif self.config.auto_open:
                try:
                    subprocess.Popen(["xdg-open", last_file], env=get_gui_env())
                except Exception as e:
                    logger.error(f"Error auto-opening received file: {e}")
            else:
                logger.info("Auto-open disabled, skipping %s", last_file)

    def _launch_transfer_ui(self, session_id, peer_name, summary, is_incoming=True):
        ui_script = os.path.join(BASE_DIR, "ui", "transfer_window.py")
        if not os.path.exists(ui_script):
            ui_script = "/usr/share/flydrop/ui/transfer_window.py"

        mode = "incoming" if is_incoming else "outgoing"
        env = get_gui_env()

        try:
            subprocess.Popen([
                sys.executable, ui_script,
                "--session", session_id,
                "--peer", peer_name,
                "--summary", summary,
                "--mode", mode
            ], env=env)
        except Exception as e:
            logger.error(f"Error launching transfer UI: {e}")

    def send_files(self, target_ip_or_id, file_paths):
        target = None
        devices = self.discovery.get_devices()
        for d in devices:
            if d.get("ip") == target_ip_or_id or d.get("fingerprint") == target_ip_or_id:
                target = d
                break

        if not target:
            target = {"ip": target_ip_or_id, "port": 53317, "alias": target_ip_or_id, "protocol": "https"}

        session_id = f"out-{int(time.time()*1000)}"
        peer_name = target.get("alias", _("Device"))
        summary = ngettext("{count} file", "{count} files", len(file_paths)).format(count=len(file_paths)) if len(file_paths) > 1 else os.path.basename(file_paths[0])
        target_proto = target.get("protocol", "https")

        self.transfer_states[session_id] = {
            "session_id": session_id,
            "status": "in_progress",
            "progress": 0.0,
            "speed_str": "0 KB/s",
            "current_file": summary,
            "total_bytes_str": "",
            "success": False,
            "message": ""
        }
        self._touch_transfer(session_id)

        self._launch_transfer_ui(session_id, peer_name, summary, is_incoming=False)

        def on_prog(fraction, speed_bps, current_file, transferred, total):
            fraction = min(1.0, float(fraction))
            self._touch_transfer(session_id)
            speed_mb = speed_bps / (1024 * 1024)
            speed_str = f"{speed_mb:.1f} MB/s" if speed_mb >= 1.0 else f"{speed_bps / 1024:.0f} KB/s"
            total_mb = total / (1024 * 1024)
            total_str = f"{total_mb:.1f} MB"

            self.transfer_states[session_id] = {
                "session_id": session_id,
                "status": "in_progress",
                "progress": float(fraction),
                "speed_str": speed_str,
                "current_file": current_file,
                "total_bytes_str": total_str,
                "success": False,
                "message": ""
            }

            if self.dbus_service:
                GLib.idle_add(
                    self.dbus_service.TransferProgress,
                    session_id,
                    float(fraction),
                    speed_str,
                    current_file,
                    total_str
                )

        def on_comp(success, msg):
            self.transfer_states[session_id] = {
                "session_id": session_id,
                "status": "completed" if success else "failed",
                "progress": 1.0 if success else 0.0,
                "speed_str": "",
                "current_file": "",
                "total_bytes_str": "",
                "success": bool(success),
                "message": str(msg)
            }

            if self.dbus_service:
                GLib.idle_add(
                    self.dbus_service.TransferCompleted,
                    session_id,
                    bool(success),
                    str(msg)
                )

        self.client.send_files_async(
            target.get("ip"),
            target.get("port", 53317),
            file_paths,
            target_protocol=target_proto,
            on_progress=on_prog,
            on_completed=on_comp
        )
        return session_id

    def send_text(self, target_ip_or_id, text):
        target = None
        devices = self.discovery.get_devices()
        for d in devices:
            if d.get("ip") == target_ip_or_id or d.get("fingerprint") == target_ip_or_id:
                target = d
                break

        if not target:
            target = {"ip": target_ip_or_id, "port": 53317, "alias": target_ip_or_id, "protocol": "https"}

        session_id = f"out-txt-{int(time.time()*1000)}"
        peer_name = target.get("alias", _("Device"))
        summary = ngettext("Text ({count} character)", "Text ({count} characters)", len(text)).format(count=len(text))
        target_proto = target.get("protocol", "https")

        self.transfer_states[session_id] = {
            "session_id": session_id,
            "status": "in_progress",
            "progress": 0.0,
            "speed_str": "0 KB/s",
            "current_file": summary,
            "total_bytes_str": "",
            "success": False,
            "message": ""
        }
        self._touch_transfer(session_id)

        self._launch_transfer_ui(session_id, peer_name, summary, is_incoming=False)

        def on_prog(fraction, speed_bps, current_file, transferred, total):
            fraction = min(1.0, float(fraction))
            self._touch_transfer(session_id)
            self.transfer_states[session_id] = {
                "session_id": session_id,
                "status": "in_progress",
                "progress": float(fraction),
                "speed_str": "0 KB/s",
                "current_file": current_file,
                "total_bytes_str": f"{total} B",
                "success": False,
                "message": ""
            }
            if self.dbus_service:
                GLib.idle_add(
                    self.dbus_service.TransferProgress,
                    session_id,
                    float(fraction),
                    "0 KB/s",
                    current_file,
                    f"{total} B"
                )

        def on_comp(success, msg):
            self.transfer_states[session_id] = {
                "session_id": session_id,
                "status": "completed" if success else "failed",
                "progress": 1.0 if success else 0.0,
                "speed_str": "",
                "current_file": "",
                "total_bytes_str": "",
                "success": bool(success),
                "message": str(msg)
            }
            if self.dbus_service:
                GLib.idle_add(
                    self.dbus_service.TransferCompleted,
                    session_id,
                    bool(success),
                    str(msg)
                )

        self.client.send_text_async(
            target.get("ip"),
            target.get("port", 53317),
            text,
            target_protocol=target_proto,
            on_progress=on_prog,
            on_completed=on_comp
        )
        return session_id

    def run(self):
        dbus.mainloop.glib.DBusGMainLoop(set_as_default=True)
        session_bus = dbus.SessionBus()

        # Single-instance guard. The daemon is started by both systemd and an
        # autostart .desktop, so without this the second start finds the discovery
        # socket and port 53317 already taken, falls through to the next free port
        # and registers a duplicate tray icon.
        #
        # This has to run after DBusGMainLoop is set as the default main loop:
        # SessionBus() caches one shared connection, and building it before the
        # mainloop is set leaves that connection without a main loop, so the
        # later add_match / async call in discovery.start() raises.
        try:
            if session_bus.name_has_owner(DBUS_SERVICE_NAME):
                logger.info(
                    "Another FlyDrop daemon already owns %s, exiting.",
                    DBUS_SERVICE_NAME,
                )
                return
        except Exception as e:
            logger.warning("Could not check for an existing FlyDrop instance: %s", e)

        self.dbus_service = FlyDropDBusService(session_bus, self)

        self.discovery.start()
        self.server.start()
        self._setup_indicator()

        logger.info(f"FlyDrop Daemon started successfully as '{self.config.alias}' on port {self.config.port}")

        self.main_loop = GLib.MainLoop()
        try:
            self.main_loop.run()
        except KeyboardInterrupt:
            self.shutdown()

    def shutdown(self):
        logger.info("Shutting down FlyDrop Daemon...")
        self.discovery.stop()
        self.server.stop()
        if self.main_loop:
            self.main_loop.quit()


def main():
    daemon = FlyDropDaemon()
    daemon.run()


if __name__ == "__main__":
    main()
