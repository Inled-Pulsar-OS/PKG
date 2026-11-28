#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Pulsar VPN & Phone - GTK4 / Libadwaita Desktop Control Center
Simple, elegant interface matching Pulsar OS design philosophy:
- Large centered pill action button (Connect / Disconnect)
- Clear pairing instructions & inline QR code
- Bidirectional screen and sound streaming:
    * PC -> Android (Screen + PulseAudio over low-latency PipeWire / MJPEG)
    * Phone -> PC (Screen + Audio via Pulsar Phone native protocol)
- Full internationalization with English fallback and Spanish translation
- Asynchronous non-blocking status refresh (zero UI hangs)
- Zero public internet ports exposed (100% WireGuard mesh)
"""

import json
import locale
import logging
import os
import shutil
import socket
import subprocess
import sys
import threading
import urllib.parse
import urllib.request

import gi
gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")
from gi.repository import Adw, Gdk, Gio, GLib, Gtk

from tailscale_manager import TailscaleManager
from bridge_daemon import get_or_create_token, get_local_ip, DEFAULT_PORT

APP_ID = "es.pulsaros.Vpn"
QR_CACHE_PATH = "/tmp/pulsar_phone_pair_qr.png"
DAEMON_URL = f"http://127.0.0.1:{DEFAULT_PORT}"

logging.basicConfig(level=logging.INFO, format="%(asctime)s [%(name)s] %(levelname)s: %(message)s")
logger = logging.getLogger("PulsarVPN.GUI")

# System language detection (fallback is English)
CURRENT_LANG = (os.environ.get("LANG", "") or locale.getdefaultlocale()[0] or "").lower()
IS_SPANISH = CURRENT_LANG.startswith("es")

TRANSLATIONS_ES = {
    "Pulsar VPN": "Pulsar VPN",
    "Pulsar VPN & Phone": "Pulsar VPN y Teléfono",
    "Refresh status": "Actualizar estado",
    "Checking connection...": "Comprobando conexión...",
    "CONNECT VPN": "CONECTAR VPN",
    "DISCONNECT": "DESCONECTAR",
    "CONNECTING...": "CONECTANDO...",
    "DISCONNECTING...": "DESCONECTANDO...",
    "Protected & Connected": "Protegido y conectado",
    "Local Mode (No VPN)": "Modo local (sin VPN)",
    "Login Required": "Inicio de sesión requerido",
    "Log In": "Iniciar sesión",
    "Install Tailscale": "Instalar Tailscale",
    "Tailscale Not Installed": "Tailscale no instalado",
    "Simply sign in with the same account on another device\nor scan the QR code shown below.": "Inicia sesión con la misma cuenta en otro dispositivo\no escanea el código QR que se muestra a continuación.",
    "Pair with Mobile Phone": "Vincular con tu móvil",
    "Copy Pairing Link": "Copiar enlace de vinculación",
    "Shared Screen & Phone Control": "Pantalla compartida y control móvil",
    "View and control your Android phone or stream this PC screen in real-time without cables.": "Visualiza y controla tu teléfono Android o transmite la pantalla de este PC en tiempo real sin cables.",
    "Stream PC to Phone (Screen + Sound)": "Transmitir PC al teléfono (pantalla + sonido)",
    "Sends entire desktop and system sound to mobile via Wi-Fi / VPN": "Envía el escritorio completo y el sonido del sistema al móvil vía Wi-Fi / VPN",
    "Streaming live screen and audio...": "Transmitiendo pantalla y sonido en vivo...",
    "View & Control Phone on PC": "Ver y controlar teléfono en el PC",
    "Open Pulsar Phone on your device and tap 'Stream to PC'": "Abre Pulsar Phone en tu móvil y pulsa en 'Transmitir al PC'",
    "Viewing in PC window": "Visualizando en ventana del PC",
    "Ready to view & control": "Listo para ver y controlar",
    "Viewing phone screen and audio": "Visualizando pantalla y controlando teléfono",
    "Start": "Iniciar",
    "Stop": "Detener",
    "Open": "Abrir",
    "Close": "Cerrar",
    "Tailscale Private Network": "Red privada Tailscale",
    "Local Wi-Fi Network": "Red local Wi-Fi",
    "End-to-end encrypted": "Cifrado de extremo a extremo",
    "Pairing link copied to clipboard": "Enlace de vinculación copiado al portapapeles ✨",
    "VPN IP: %s • Local IP: %s • Port: %s": "IP VPN: %s • IP Local: %s • Puerto: %s",
    "Inactive": "Inactivo",
    "Phone Apps on PC": "Aplicaciones del teléfono en el PC",
    "Sync Phone Apps to Menu": "Sincronizar apps al menú",
    "Integrates all installed apps from phone into your desktop app grid": "Integra las aplicaciones de tu móvil en la cuadrícula de apps del PC",
    "Sync": "Sincronizar",
    "Syncing apps...": "Sincronizando apps...",
    "%d phone apps synced to desktop menu!": "¡%d aplicaciones del móvil sincronizadas al menú!",
    "No device connected": "No se detectó ningún teléfono conectado",
    "Remote Access & Power": "Acceso remoto y energía",
    "Keep PC awake when idle or lid closed for 24/7 remote access": "Mantiene el PC encendido para permitir acceso remoto cuando estés fuera",
    "Prevent PC Sleep": "Impedir suspensión del PC",
    "Prevents system sleep when idle or lid is closed so you can connect anytime": "Evita que el equipo se suspenda por inactividad o al cerrar la tapa",
    "Tailnet Computers (Remote Access)": "Equipos en la Tailnet (acceso remoto)",
    "Connect via SSH or control screen and audio of other PCs on your private network": "Conéctate por SSH o controla pantalla y audio de otros PCs en tu red privada",
    "SSH": "SSH",
    "SSH Terminal": "Terminal SSH",
    "Remote Desktop": "Escritorio remoto",
    "Requesting remote desktop access...": "Solicitando acceso al escritorio remoto...",
    "Connecting to %s...": "Conectando a %s...",
    "Remote desktop request was denied by %s": "La solicitud de escritorio remoto fue rechazada por %s",
    "Failed to connect to %s: %s": "No se pudo conectar a %s: %s",
    "No other computers found on Tailnet": "No se encontraron otros equipos en la Tailnet",
    "Online": "En línea",
    "Offline": "Desconectado",
    "SSH terminal opened to %s": "Terminal SSH abierta hacia %s",
    "No terminal emulator found": "No se encontró ningún emulador de terminal",
    "Android Phone": "Teléfono Android",
    "Access denied": "Acceso denegado",
    "Local: %s • VPN: %s": "Local: %s • VPN: %s",
    "PC: %s": "PC: %s",
}


def _(text: str) -> str:
    """Returns translated string for Spanish, otherwise returns text in English (fallback)."""
    if IS_SPANISH:
        return TRANSLATIONS_ES.get(text, text)
    return text


class PulsarVpnWindow(Adw.ApplicationWindow):
    def __init__(self, app):
        super().__init__(application=app, title=_("Pulsar VPN"))
        self.set_default_size(520, 720)
        self.set_size_request(420, 580)

        self._load_css()

        self.tailscale = TailscaleManager()
        self.token = get_or_create_token()
        self.hostname = socket.gethostname()
        self.is_busy = False
        self._is_refreshing = False
        self._last_pair_uri = None
        self._syncing_inhibit_switch = False
        self.current_auth_url = None

        self._build_ui()
        self._trigger_refresh()

        # Periodic refresh every 3 seconds (asynchronous, non-blocking)
        GLib.timeout_add_seconds(3, self._trigger_refresh)

    def _load_css(self):
        css_provider = Gtk.CssProvider()
        css = """
        .pulsar-pill-action {
            border-radius: 9999px;
            padding: 14px 38px;
            font-weight: 700;
            font-size: 15px;
        }
        .pulsar-qr-box {
            background-color: #ffffff;
            border-radius: 16px;
            padding: 14px;
        }
        """
        css_provider.load_from_data(css.encode("utf-8"))
        Gtk.StyleContext.add_provider_for_display(
            Gdk.Display.get_default(),
            css_provider,
            Gtk.STYLE_PROVIDER_PRIORITY_USER
        )

    def _build_ui(self):
        # HeaderBar
        header_bar = Adw.HeaderBar()
        self.set_title(_("Pulsar VPN"))

        refresh_btn = Gtk.Button(icon_name="view-refresh-symbolic")
        refresh_btn.set_tooltip_text(_("Refresh status"))
        refresh_btn.connect("clicked", lambda _: self._trigger_refresh())
        header_bar.pack_start(refresh_btn)

        # Main Layout
        root_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=0)
        root_box.append(header_bar)

        scrolled = Gtk.ScrolledWindow()
        scrolled.set_vexpand(True)
        root_box.append(scrolled)

        clamp = Adw.Clamp()
        clamp.set_maximum_size(540)
        clamp.set_tightening_threshold(420)
        scrolled.set_child(clamp)

        content_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=18)
        content_box.set_margin_top(24)
        content_box.set_margin_bottom(32)
        content_box.set_margin_start(20)
        content_box.set_margin_end(20)
        content_box.set_halign(Gtk.Align.FILL)
        clamp.set_child(content_box)

        # Top App Header
        self.header_icon = Gtk.Image.new_from_icon_name("network-vpn-symbolic")
        self.header_icon.set_pixel_size(64)
        self.header_icon.set_halign(Gtk.Align.CENTER)
        content_box.append(self.header_icon)

        self.title_label = Gtk.Label()
        self.title_label.set_markup(f"<b>{_('Pulsar VPN & Phone')}</b>")
        self.title_label.add_css_class("title-2")
        self.title_label.set_halign(Gtk.Align.CENTER)
        content_box.append(self.title_label)

        # Clean Native Status Label (No bulky/sloppy badges)
        self.status_label = Gtk.Label()
        self.status_label.set_markup(f"<span alpha='70%'>{_('Checking connection...')}</span>")
        self.status_label.add_css_class("dim-label")
        self.status_label.set_halign(Gtk.Align.CENTER)
        content_box.append(self.status_label)

        # ----------------- BIG CENTERED PILL BUTTON -----------------
        self.btn = Gtk.Button()
        self.btn.set_size_request(260, 64)
        self.btn.add_css_class("pill")
        self.btn.add_css_class("pulsar-pill-action")
        self.btn.set_halign(Gtk.Align.CENTER)
        self.btn.connect("clicked", self._on_btn_clicked)

        self.btn_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=10)
        self.btn_box.set_halign(Gtk.Align.CENTER)
        self.btn_box.set_valign(Gtk.Align.CENTER)

        self.btn_icon = Gtk.Image.new_from_icon_name("network-vpn-symbolic")
        self.btn_box.append(self.btn_icon)

        self.btn_text = Gtk.Label()
        self.btn_text.set_markup(f"<b>{_('CONNECT VPN')}</b>")
        self.btn_text.add_css_class("title-3")
        self.btn_box.append(self.btn_text)

        self.btn_spinner = Gtk.Spinner()
        self.btn_spinner.set_size_request(20, 20)
        self.btn_spinner.set_visible(False)
        self.btn_box.append(self.btn_spinner)

        self.btn.set_child(self.btn_box)
        content_box.append(self.btn)

        # ----------------- EXPLANATION -----------------
        self.info_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=4)
        self.info_box.set_halign(Gtk.Align.CENTER)
        self.info_box.set_margin_top(2)

        info_lbl = Gtk.Label()
        info_lbl.set_markup(f"<small>{_('Simply sign in with the same account on another device\nor scan the QR code shown below.')}</small>")
        info_lbl.set_wrap(True)
        info_lbl.set_justify(Gtk.Justification.CENTER)
        info_lbl.add_css_class("dim-label")
        self.info_box.append(info_lbl)
        content_box.append(self.info_box)

        # ----------------- QR PAIRING CARD -----------------
        qr_card = Adw.PreferencesGroup()
        qr_card.set_title(_("Pair with Mobile Phone"))
        content_box.append(qr_card)

        qr_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=10)
        qr_box.set_halign(Gtk.Align.CENTER)
        qr_box.set_margin_top(8)
        qr_box.set_margin_bottom(12)

        qr_frame = Gtk.Box()
        qr_frame.add_css_class("pulsar-qr-box")
        qr_frame.set_halign(Gtk.Align.CENTER)

        self.qr_image = Gtk.Picture()
        self.qr_image.set_size_request(180, 180)
        self.qr_image.set_can_shrink(True)
        qr_frame.append(self.qr_image)
        qr_box.append(qr_frame)

        self.qr_details_label = Gtk.Label()
        self.qr_details_label.set_justify(Gtk.Justification.CENTER)
        self.qr_details_label.set_wrap(True)
        self.qr_details_label.set_markup(f"<b>PC:</b> {self.hostname}")
        qr_box.append(self.qr_details_label)

        copy_pair_btn = Gtk.Button(label=_("Copy Pairing Link"))
        copy_pair_btn.set_icon_name("edit-copy-symbolic")
        copy_pair_btn.set_halign(Gtk.Align.CENTER)
        copy_pair_btn.add_css_class("flat")
        copy_pair_btn.connect("clicked", self._copy_pair_uri)
        qr_box.append(copy_pair_btn)

        qr_card.add(qr_box)

        # ----------------- BIDIRECTIONAL SCREEN & PHONE CONTROL -----------------
        stream_group = Adw.PreferencesGroup()
        stream_group.set_title(_("Shared Screen & Phone Control"))
        stream_group.set_description(_("View and control your Android phone or stream this PC screen in real-time without cables."))
        content_box.append(stream_group)

        # Row 1: Phone -> PC (Native Screen Mirroring & Touch Control)
        self.phone_to_pc_row = Adw.ActionRow()
        self.phone_to_pc_row.set_title(_("View & Control Phone on PC"))
        self.phone_to_pc_row.set_subtitle(_("Open Pulsar Phone on your device and tap 'Stream to PC'"))
        self.phone_to_pc_row.add_prefix(Gtk.Image.new_from_icon_name("phone-symbolic"))

        self.btn_stream_phone = Gtk.Button(label=_("Open"))
        self.btn_stream_phone.set_valign(Gtk.Align.CENTER)
        self.btn_stream_phone.connect("clicked", self._toggle_phone_to_pc_stream)
        self.phone_to_pc_row.add_suffix(self.btn_stream_phone)
        stream_group.add(self.phone_to_pc_row)

        # Row 2: Sync Phone Apps to Desktop
        self.phone_apps_sync_row = Adw.ActionRow()
        self.phone_apps_sync_row.set_title(_("Sync Phone Apps to Menu"))
        self.phone_apps_sync_row.set_subtitle(_("Integrates all installed apps from phone into your desktop app grid"))
        self.phone_apps_sync_row.add_prefix(Gtk.Image.new_from_icon_name("software-properties-symbolic"))

        self.btn_sync_apps = Gtk.Button(label=_("Sync"))
        self.btn_sync_apps.set_valign(Gtk.Align.CENTER)
        self.btn_sync_apps.add_css_class("suggested-action")
        self.btn_sync_apps.connect("clicked", self._on_sync_phone_apps)
        self.phone_apps_sync_row.add_suffix(self.btn_sync_apps)
        stream_group.add(self.phone_apps_sync_row)

        # Row 3: PC -> Android Phone (Screen + Sound)
        self.pc_to_phone_row = Adw.ActionRow()
        self.pc_to_phone_row.set_title(_("Stream PC to Phone (Screen + Sound)"))
        self.pc_to_phone_row.set_subtitle(_("Sends entire desktop and system sound to mobile via Wi-Fi / VPN"))
        self.pc_to_phone_row.add_prefix(Gtk.Image.new_from_icon_name("video-display-symbolic"))

        self.btn_stream_pc = Gtk.Button(label=_("Start"))
        self.btn_stream_pc.set_valign(Gtk.Align.CENTER)
        self.btn_stream_pc.add_css_class("suggested-action")
        self.btn_stream_pc.connect("clicked", self._toggle_pc_to_phone_stream)
        self.pc_to_phone_row.add_suffix(self.btn_stream_pc)
        stream_group.add(self.pc_to_phone_row)

        # Section 5: Remote Access & Power (Prevent Sleep)
        power_group = Adw.PreferencesGroup()
        power_group.set_title(_("Remote Access & Power"))
        power_group.set_description(_("Keep PC awake when idle or lid closed for 24/7 remote access"))
        content_box.append(power_group)

        self.inhibit_sleep_row = Adw.ActionRow()
        self.inhibit_sleep_row.set_title(_("Prevent PC Sleep"))
        self.inhibit_sleep_row.set_subtitle(_("Prevents system sleep when idle or lid is closed so you can connect anytime"))
        self.inhibit_sleep_row.add_prefix(Gtk.Image.new_from_icon_name("night-light-symbolic"))

        self.inhibit_sleep_switch = Gtk.Switch()
        self.inhibit_sleep_switch.set_valign(Gtk.Align.CENTER)
        self.inhibit_sleep_switch.connect("state-set", self._on_inhibit_sleep_switch_toggled)
        self.inhibit_sleep_row.add_suffix(self.inhibit_sleep_switch)
        self.inhibit_sleep_row.set_activatable_widget(self.inhibit_sleep_switch)
        power_group.add(self.inhibit_sleep_row)

        # Section 6: Tailnet Computers (Remote Access)
        self.tailnet_pcs_group = Adw.PreferencesGroup()
        self.tailnet_pcs_group.set_title(_("Tailnet Computers (Remote Access)"))
        self.tailnet_pcs_group.set_description(_("Connect via SSH or control screen and audio of other PCs on your private network"))
        content_box.append(self.tailnet_pcs_group)

        self.tailnet_empty_row = Adw.ActionRow()
        self.tailnet_empty_row.set_title(_("No other computers found on Tailnet"))
        self.tailnet_empty_row.add_prefix(Gtk.Image.new_from_icon_name("network-server-symbolic"))
        self.tailnet_pcs_group.add(self.tailnet_empty_row)
        self.peer_rows = {}

        # IP details footer
        self.footer_label = Gtk.Label()
        self.footer_label.set_halign(Gtk.Align.CENTER)
        self.footer_label.add_css_class("caption")
        self.footer_label.add_css_class("dim-label")
        content_box.append(self.footer_label)

        self.toast_overlay = Adw.ToastOverlay()
        self.toast_overlay.set_child(root_box)
        self.set_content(self.toast_overlay)

    def show_toast(self, message: str):
        toast = Adw.Toast.new(message)
        toast.set_timeout(4)
        self.toast_overlay.add_toast(toast)

    # -------------------------------------------------------------
    # Asynchronous, Non-Blocking Background Refresh
    # -------------------------------------------------------------
    def _trigger_refresh(self):
        if self._is_refreshing or self.is_busy:
            return True
        self._is_refreshing = True
        threading.Thread(target=self._refresh_worker, daemon=True).start()
        return True

    def _refresh_worker(self):
        try:
            status = self.tailscale.get_status()
            lan_ip = get_local_ip()
            vpn_ip = status.get("ip") or ""
            is_running = status.get("running", False)
            auth_url = status.get("auth_url")
            installed = status.get("installed", False)
            backend_state = status.get("backend_state")
            peers = status.get("peers", [])

            # Compute pairing URI
            vpn_param = f"&vpn_ip={vpn_ip}" if vpn_ip else ""
            pair_uri = f"pulsar://pair?ip={lan_ip}{vpn_param}&port={DEFAULT_PORT}&token={self.token}&alias={urllib.parse.quote(self.hostname)}"

            # Generate QR code only if URI changed or file doesn't exist
            qr_generated = False
            if pair_uri != self._last_pair_uri or not os.path.exists(QR_CACHE_PATH):
                if shutil.which("qrencode"):
                    try:
                        subprocess.run(
                            ["qrencode", "-s", "5", "-m", "2", "-o", QR_CACHE_PATH, pair_uri],
                            stdout=subprocess.DEVNULL,
                            stderr=subprocess.DEVNULL,
                            timeout=3
                        )
                        if os.path.exists(QR_CACHE_PATH):
                            qr_generated = True
                            self._last_pair_uri = pair_uri
                    except Exception as e:
                        logger.error(f"Error running qrencode: {e}")

            # Check daemon streaming and power states
            pc_stream_active = False
            try:
                req = urllib.request.Request(
                    f"{DAEMON_URL}/api/stream/pc-to-phone/status",
                    headers={"X-Pulsar-Token": self.token}
                )
                with urllib.request.urlopen(req, timeout=0.8) as resp:
                    data = json.loads(resp.read().decode("utf-8"))
                    pc_stream_active = data.get("active", False)
            except Exception:
                pass

            phone_stream_running = False
            phone_list = []
            try:
                req = urllib.request.Request(
                    f"{DAEMON_URL}/api/stream/phone-to-pc/status",
                    headers={"X-Pulsar-Token": self.token}
                )
                with urllib.request.urlopen(req, timeout=0.8) as resp:
                    data = json.loads(resp.read().decode("utf-8"))
                    phone_stream_running = data.get("running", False)
                    phone_list = data.get("phones", [])
            except Exception:
                pass

            inhibit_sleep_active = False
            try:
                req = urllib.request.Request(
                    f"{DAEMON_URL}/api/system/inhibit-sleep",
                    headers={"X-Pulsar-Token": self.token}
                )
                with urllib.request.urlopen(req, timeout=0.8) as resp:
                    data = json.loads(resp.read().decode("utf-8"))
                    inhibit_sleep_active = data.get("enabled", False)
            except Exception:
                pass

            data = {
                "status": status,
                "lan_ip": lan_ip,
                "vpn_ip": vpn_ip,
                "is_running": is_running,
                "auth_url": auth_url,
                "installed": installed,
                "backend_state": backend_state,
                "peers": peers,
                "pair_uri": pair_uri,
                "qr_generated": qr_generated,
                "pc_stream_active": pc_stream_active,
                "phone_stream_running": phone_stream_running,
                "phone_list": phone_list,
                "inhibit_sleep_active": inhibit_sleep_active
            }

            GLib.idle_add(self._apply_refresh_results, data)
        except Exception as e:
            logger.error(f"Error in refresh worker: {e}")
            GLib.idle_add(self._finish_refresh)

    def _finish_refresh(self):
        self._is_refreshing = False

    def _apply_refresh_results(self, data: dict):
        try:
            if self.is_busy:
                return

            installed = data["installed"]
            is_running = data["is_running"]
            vpn_ip = data["vpn_ip"]
            auth_url = data["auth_url"]
            backend_state = data["backend_state"]
            lan_ip = data["lan_ip"]
            pair_uri = data["pair_uri"]
            self.current_auth_url = auth_url
            self.current_pair_uri = pair_uri

            self.btn.remove_css_class("suggested-action")
            self.btn.remove_css_class("destructive-action")

            if not installed:
                self.status_label.set_markup(f"<span foreground='#e01b24'>●</span> {_('Tailscale Not Installed')}")
                self.btn_text.set_markup(f"<b>{_('INSTALL TAILSCALE')}</b>")
                self.btn.add_css_class("suggested-action")
                self.header_icon.set_from_icon_name("dialog-warning-symbolic")
                self.btn_icon.set_from_icon_name("dialog-warning-symbolic")
            elif is_running and vpn_ip:
                self.status_label.set_markup(f"<span foreground='#2ec27e'>●</span> <b>{_('Protected & Connected')}</b>")
                self.btn_text.set_markup(f"<b>{_('DISCONNECT')}</b>")
                self.btn.add_css_class("destructive-action")
                self.header_icon.set_from_icon_name("network-vpn-symbolic")
                self.btn_icon.set_from_icon_name("network-vpn-symbolic")
            elif backend_state == "NeedsLogin" or auth_url:
                self.status_label.set_markup(f"<span foreground='#e5a50a'>●</span> <b>{_('Login Required')}</b>")
                self.btn_text.set_markup(f"<b>{_('LOG IN')}</b>")
                self.btn.add_css_class("suggested-action")
                self.header_icon.set_from_icon_name("dialog-password-symbolic")
                self.btn_icon.set_from_icon_name("dialog-password-symbolic")
            else:
                self.status_label.set_markup(f"<span alpha='70%'>○</span> {_('Local Mode (No VPN)')}")
                self.btn_text.set_markup(f"<b>{_('CONNECT VPN')}</b>")
                self.btn.add_css_class("suggested-action")
                self.header_icon.set_from_icon_name("network-wireless-symbolic")
                self.btn_icon.set_from_icon_name("network-vpn-symbolic")

            # Update QR image if updated
            if data["qr_generated"] or not self.qr_image.get_file():
                if os.path.exists(QR_CACHE_PATH):
                    self.qr_image.set_filename(QR_CACHE_PATH)

            net_type = _("Tailscale Private Network") if vpn_ip else _("Local Wi-Fi Network")
            ip_display = f"{lan_ip}"
            if vpn_ip and lan_ip and vpn_ip != lan_ip:
                ip_display = f"{_('Local: %s • VPN: %s') % (lan_ip, vpn_ip)}"
            self.qr_details_label.set_markup(
                f"<b>{self.hostname}</b> ({ip_display})\n"
                f"<small>{net_type} • {_('End-to-end encrypted')}</small>"
            )

            # Footer
            self.footer_label.set_text(_("VPN IP: %s • Local IP: %s • Port: %s") % (vpn_ip or _("Inactive"), lan_ip, DEFAULT_PORT))

            # Streaming states
            self._update_pc_stream_ui(data["pc_stream_active"])
            self._update_phone_stream_ui(data["phone_stream_running"], data["phone_list"])

            # Inhibit sleep state
            if self.inhibit_sleep_switch.get_active() != data["inhibit_sleep_active"]:
                self._syncing_inhibit_switch = True
                self.inhibit_sleep_switch.set_active(data["inhibit_sleep_active"])
                self._syncing_inhibit_switch = False

            # Tailnet peers
            self._refresh_tailnet_peers(data["peers"])
        finally:
            self._finish_refresh()

    def _refresh_tailnet_peers(self, peers: list):
        pc_peers = []
        for p in peers:
            h = p.get("hostname", "")
            if h and h != self.hostname:
                pc_peers.append(p)

        if not pc_peers:
            self.tailnet_empty_row.set_visible(True)
            for row in self.peer_rows.values():
                self.tailnet_pcs_group.remove(row)
            self.peer_rows.clear()
            return

        self.tailnet_empty_row.set_visible(False)
        current_ids = set()

        for peer in pc_peers:
            pid = peer.get("id") or peer.get("hostname")
            current_ids.add(pid)
            hostname = peer.get("hostname", "Unknown PC")
            ip = peer.get("ip", "")
            os_type = peer.get("os", "Linux").capitalize()
            online = peer.get("online", False)
            state_str = _("Online") if online else _("Offline")

            if pid in self.peer_rows:
                row = self.peer_rows[pid]
                row.set_subtitle(f"{ip} • {os_type} • {state_str}")
            else:
                row = Adw.ActionRow()
                row.set_title(hostname)
                row.set_subtitle(f"{ip} • {os_type} • {state_str}")

                icon_name = "computer-symbolic" if os_type.lower() != "darwin" else "laptop-symbolic"
                row.add_prefix(Gtk.Image.new_from_icon_name(icon_name))

                btn_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=6)
                btn_box.set_valign(Gtk.Align.CENTER)

                # SSH Terminal Button
                btn_ssh = Gtk.Button(label=_("SSH"))
                btn_ssh.set_tooltip_text(_("SSH Terminal"))
                btn_ssh.add_css_class("flat")
                btn_ssh.connect("clicked", lambda _, target_ip=ip: self._launch_ssh(target_ip))
                btn_box.append(btn_ssh)

                # Remote Desktop Button
                btn_remote = Gtk.Button(label=_("Remote Desktop"))
                btn_remote.set_tooltip_text(_("Remote Desktop"))
                btn_remote.add_css_class("suggested-action")
                btn_remote.connect("clicked", lambda _, h=hostname, target_ip=ip: self._request_remote_desktop(h, target_ip))
                btn_box.append(btn_remote)

                row.add_suffix(btn_box)
                self.tailnet_pcs_group.add(row)
                self.peer_rows[pid] = row

        # Remove stale rows
        stale_ids = [k for k in self.peer_rows.keys() if k not in current_ids]
        for sid in stale_ids:
            self.tailnet_pcs_group.remove(self.peer_rows[sid])
            del self.peer_rows[sid]

    def _launch_ssh(self, peer_ip: str):
        if not peer_ip:
            return
        terminals = ["gnome-terminal", "ptyxis", "kgx", "alacritty", "kitty", "x-terminal-emulator", "xterm"]
        found_term = None
        for t in terminals:
            if shutil.which(t):
                found_term = t
                break

        if not found_term:
            self.show_toast(_("No terminal emulator found"))
            return

        user = os.environ.get("USER", "jaime")
        cmd = [found_term, "--", "ssh", "-o", "StrictHostKeyChecking=accept-new", f"{user}@{peer_ip}"]
        try:
            subprocess.Popen(cmd)
            self.show_toast(_("SSH terminal opened to %s") % peer_ip)
        except Exception as e:
            logger.error(f"Failed to launch terminal: {e}")
            self.show_toast(str(e))

    def _request_remote_desktop(self, peer_hostname: str, peer_ip: str):
        if not peer_ip:
            return
        self.show_toast(_("Requesting remote desktop access..."))

        def worker():
            try:
                active_ip = self.tailscale.get_status().get("ip") or get_local_ip()
                payload = json.dumps({
                    "requester_hostname": self.hostname,
                    "requester_ip": active_ip
                }).encode("utf-8")
                url = f"http://{peer_ip}:{DEFAULT_PORT}/api/remote-desktop/request"
                req = urllib.request.Request(
                    url,
                    data=payload,
                    headers={"Content-Type": "application/json"}
                )
                with urllib.request.urlopen(req, timeout=35.0) as resp:
                    data = json.loads(resp.read().decode("utf-8"))
                    if data.get("allowed"):
                        view_url = data.get("viewUrl")
                        GLib.idle_add(lambda: Gio.AppInfo.launch_default_for_uri(view_url, None))
                        GLib.idle_add(lambda: self.show_toast(_("Connecting to %s...") % peer_hostname))
                    else:
                        reason = data.get("reason", _("Access denied"))
                        GLib.idle_add(lambda: self.show_toast(reason))
            except urllib.error.HTTPError as e:
                if e.code == 403:
                    GLib.idle_add(lambda: self.show_toast(_("Remote desktop request was denied by %s") % peer_hostname))
                else:
                    GLib.idle_add(lambda: self.show_toast(_("Failed to connect to %s: %s") % (peer_hostname, e)))
            except Exception as e:
                logger.error(f"Error requesting remote desktop from {peer_ip}: {e}")
                GLib.idle_add(lambda: self.show_toast(_("Failed to connect to %s: %s") % (peer_hostname, e)))

        threading.Thread(target=worker, daemon=True).start()

    def _on_btn_clicked(self, _):
        if getattr(self, "current_auth_url", None):
            Gio.AppInfo.launch_default_for_uri(self.current_auth_url, None)
            return

        self._set_busy(True)

        def worker():
            try:
                status = self.tailscale.get_status()
                if status.get("running", False):
                    self.tailscale.stop_connection()
                else:
                    new_auth_url = self.tailscale.start_connection()
                    if new_auth_url:
                        GLib.idle_add(lambda: Gio.AppInfo.launch_default_for_uri(new_auth_url, None))
            except Exception as e:
                logger.error(f"Error toggling VPN connection: {e}")
            finally:
                GLib.idle_add(lambda: (self._set_busy(False), self._trigger_refresh()))

        threading.Thread(target=worker, daemon=True).start()

    def _set_busy(self, busy: bool):
        self.is_busy = busy
        self.btn.set_sensitive(not busy)
        self.btn_spinner.set_visible(busy)
        if busy:
            self.btn_spinner.start()
        else:
            self.btn_spinner.stop()

    def _copy_pair_uri(self, _):
        if hasattr(self, "current_pair_uri"):
            clipboard = self.get_display().get_clipboard()
            clipboard.set(self.current_pair_uri)
            self.show_toast(_("Pairing link copied to clipboard"))

    def _update_pc_stream_ui(self, active: bool):
        if active:
            self.btn_stream_pc.set_label(_("Stop"))
            self.btn_stream_pc.remove_css_class("suggested-action")
            self.btn_stream_pc.add_css_class("destructive-action")
            self.pc_to_phone_row.set_subtitle(_("Streaming live screen and audio..."))
        else:
            self.btn_stream_pc.set_label(_("Start"))
            self.btn_stream_pc.remove_css_class("destructive-action")
            self.btn_stream_pc.add_css_class("suggested-action")
            self.pc_to_phone_row.set_subtitle(_("Sends entire desktop and system sound to mobile via Wi-Fi / VPN"))

    def _update_phone_stream_ui(self, running: bool, phones: list = None):
        phones = phones or []
        if phones:
            p = phones[0]
            name = p.get("name") or _("Android Phone")
            ip = p.get("ip") or ""
            w = p.get("width", 720)
            h = p.get("height", 1600)
            state_desc = _("Viewing in PC window") if running else _("Ready to view & control")
            self.phone_to_pc_row.set_subtitle(f"● {name} ({ip}) • {w}×{h} • {state_desc}")
            if not running:
                self.btn_stream_phone.add_css_class("suggested-action")
        else:
            if running:
                self.phone_to_pc_row.set_subtitle(_("Viewing phone screen and audio"))
            else:
                self.phone_to_pc_row.set_subtitle(_("Open Pulsar Phone on your device and tap 'Stream to PC'"))
            self.btn_stream_phone.remove_css_class("suggested-action")

        if running:
            self.btn_stream_phone.set_label(_("Close"))
            self.btn_stream_phone.add_css_class("destructive-action")
        else:
            self.btn_stream_phone.set_label(_("Open"))
            self.btn_stream_phone.remove_css_class("destructive-action")

    def _toggle_pc_to_phone_stream(self, btn):
        label = btn.get_label()
        action = "stop" if label in (_("Stop"), "Stop", "Detener") else "start"

        def worker():
            try:
                req = urllib.request.Request(
                    f"{DAEMON_URL}/api/stream/pc-to-phone/{action}",
                    data=b"{}",
                    headers={"X-Pulsar-Token": self.token, "Content-Type": "application/json"}
                )
                with urllib.request.urlopen(req, timeout=2.0) as resp:
                    pass
            except Exception as e:
                logger.error(f"Error toggling PC stream: {e}")
            GLib.idle_add(self._trigger_refresh)

        threading.Thread(target=worker, daemon=True).start()

    def _toggle_phone_to_pc_stream(self, btn):
        label = btn.get_label()
        action = "stop" if label in (_("Close"), "Close", "Cerrar") else "start"

        def worker():
            try:
                req = urllib.request.Request(
                    f"{DAEMON_URL}/api/stream/phone-to-pc/{action}",
                    data=b"{}",
                    headers={"X-Pulsar-Token": self.token, "Content-Type": "application/json"}
                )
                with urllib.request.urlopen(req, timeout=2.0) as resp:
                    pass
            except Exception as e:
                logger.error(f"Error toggling Phone stream: {e}")
            GLib.idle_add(self._trigger_refresh)

        threading.Thread(target=worker, daemon=True).start()

    def _on_inhibit_sleep_switch_toggled(self, switch, state):
        if getattr(self, "_syncing_inhibit_switch", False):
            return False

        def worker():
            try:
                req = urllib.request.Request(
                    f"{DAEMON_URL}/api/system/inhibit-sleep",
                    data=json.dumps({"enabled": state}).encode("utf-8"),
                    headers={"X-Pulsar-Token": self.token, "Content-Type": "application/json"}
                )
                with urllib.request.urlopen(req, timeout=2.0) as resp:
                    pass
            except Exception as e:
                logger.error(f"Error toggling inhibit sleep: {e}")
            GLib.idle_add(self._trigger_refresh)

        threading.Thread(target=worker, daemon=True).start()
        return False

    def _on_sync_phone_apps(self, btn):
        btn.set_sensitive(False)
        btn.set_label(_("Syncing apps..."))

        def worker():
            synced_msg = None
            err_msg = None
            try:
                import app_sync
                ok, count, msg = app_sync.sync_phone_apps()
                if ok:
                    synced_msg = _("%d phone apps synced to desktop menu!") % count
                else:
                    err_msg = _(msg)
            except Exception as e:
                logger.error(f"Error syncing phone apps: {e}")
                err_msg = str(e)

            def finish():
                btn.set_sensitive(True)
                btn.set_label(_("Sync"))
                if synced_msg:
                    self.show_toast(synced_msg)
                    subprocess.Popen(["notify-send", "-i", "phone", "Pulsar Phone", synced_msg])
                elif err_msg:
                    self.show_toast(err_msg)

            GLib.idle_add(finish)

        threading.Thread(target=worker, daemon=True).start()


class PulsarVpnApp(Adw.Application):
    def __init__(self):
        super().__init__(
            application_id=APP_ID,
            flags=Gio.ApplicationFlags.FLAGS_NONE
        )

    def do_activate(self):
        threading.Thread(target=self._ensure_bridge_running, daemon=True).start()
        win = self.props.active_window
        if not win:
            win = PulsarVpnWindow(self)
        win.present()

    def _ensure_bridge_running(self):
        try:
            with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
                s.settimeout(0.5)
                res = s.connect_ex(("127.0.0.1", DEFAULT_PORT))
                if res == 0:
                    return
        except Exception:
            pass

        daemon_script = os.path.join(os.path.dirname(__file__), "bridge_daemon.py")
        if os.path.isfile(daemon_script):
            subprocess.Popen([sys.executable, daemon_script], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def main():
    app = PulsarVpnApp()
    return app.run(sys.argv)


if __name__ == "__main__":
    sys.exit(main())
