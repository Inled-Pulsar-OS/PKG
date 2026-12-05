#!/usr/bin/env python3
"""
FlyDrop Received Text Chat Dialog (GTK4 / Libadwaita)
Displays received text from FlyDrop / LocalSend transfers in a chat-style UI,
allowing 1-click copying on any message, delivery checkmarks, resend, and replies.
"""

import sys
import os
import argparse
import subprocess
import threading

# Add project root to sys.path
BASE_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
if BASE_DIR not in sys.path:
    sys.path.insert(0, BASE_DIR)

import gi
gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")
from gi.repository import Gtk, Adw, GLib, Gdk

from ui.i18n import _
from daemon.config import Config
from daemon.tls_cert import get_or_generate_cert
from daemon.localsend_protocol import LocalSendClient


CHAT_CSS = """
.chat-bubble-in {
    background-color: alpha(@window_fg_color, 0.08);
    border-radius: 16px;
    padding: 10px 14px;
}
.chat-bubble-out {
    background-color: alpha(@accent_bg_color, 0.9);
    color: @accent_fg_color;
    border-radius: 16px;
    padding: 10px 14px;
}
.chat-author {
    font-size: 11px;
    opacity: 0.72;
}
.chat-status {
    font-size: 11px;
    font-weight: 600;
    opacity: 0.9;
}
.chat-status-err {
    color: @error_color;
    font-size: 11px;
    font-weight: 700;
}
"""


class TextDialogWindow(Adw.Window):
    def __init__(
        self,
        app,
        text="",
        sender="Dispositivo",
        file_path=None,
        sender_ip="",
        sender_port=53317,
        sender_protocol="https",
    ):
        super().__init__(application=app)
        self.text = text
        self.sender = sender
        self.file_path = file_path
        self.sender_ip = sender_ip or ""
        self.sender_port = int(sender_port or 53317)
        self.sender_protocol = (sender_protocol or "https").lower()
        self.saved_permanently = False

        self._apply_css()

        self.set_title(f"{_('text_received')} — {self.sender}")
        self.set_default_size(480, 520)
        self.set_resizable(True)

        main_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=12)
        main_box.set_margin_top(16)
        main_box.set_margin_bottom(16)
        main_box.set_margin_start(16)
        main_box.set_margin_end(16)

        # Header
        header_row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=10)
        header_text_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=2)
        header_text_box.set_hexpand(True)

        title_lbl = Gtk.Label(label=self.sender, xalign=0)
        title_lbl.add_css_class("title-3")
        header_text_box.append(title_lbl)

        self._base_sub_text = f"{_('text_received')}"
        if self.sender_ip:
            self._base_sub_text = f"{self._base_sub_text} • {self.sender_ip}:{self.sender_port}"
        self.status_lbl = Gtk.Label(label=self._base_sub_text, xalign=0)
        self.status_lbl.add_css_class("dim-label")
        self.status_lbl.add_css_class("caption")
        header_text_box.append(self.status_lbl)
        header_row.append(header_text_box)

        self.copy_btn = Gtk.Button(label=_("copy_clipboard"))
        self.copy_btn.add_css_class("pill")
        self.copy_btn.connect("clicked", self.on_copy_clicked)
        header_row.append(self.copy_btn)

        if self.file_path and os.path.exists(self.file_path):
            self.save_btn = Gtk.Button(label=_("save_file"))
            self.save_btn.add_css_class("pill")
            self.save_btn.connect("clicked", self.on_save_clicked)
            header_row.append(self.save_btn)

        self.close_btn = Gtk.Button(icon_name="window-close-symbolic")
        self.close_btn.add_css_class("circular")
        self.close_btn.add_css_class("flat")
        self.close_btn.connect("clicked", lambda b: self.close())
        header_row.append(self.close_btn)

        main_box.append(header_row)
        main_box.append(Gtk.Separator(orientation=Gtk.Orientation.HORIZONTAL))

        # Chat Scrollable Area
        self.scrolled = Gtk.ScrolledWindow()
        self.scrolled.set_vexpand(True)
        self.scrolled.set_hexpand(True)
        self.scrolled.set_min_content_height(240)

        self.chat_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=10)
        self.chat_box.set_margin_top(6)
        self.chat_box.set_margin_bottom(6)
        self.chat_box.set_margin_start(4)
        self.chat_box.set_margin_end(4)
        self.scrolled.set_child(self.chat_box)
        main_box.append(self.scrolled)

        # Initial incoming message bubble
        if self.text:
            self.append_bubble(self.sender, self.text, is_outgoing=False)

        # Bottom Reply Input Bar
        reply_row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)
        self.reply_entry = Gtk.Entry()
        self.reply_entry.set_hexpand(True)
        self.reply_entry.set_placeholder_text("Responder..." if self._is_spanish() else "Reply...")
        self.reply_entry.connect("activate", self.on_send_clicked)
        reply_row.append(self.reply_entry)

        self.send_btn = Gtk.Button(icon_name="mail-send-symbolic")
        self.send_btn.add_css_class("pill")
        self.send_btn.add_css_class("suggested-action")
        self.send_btn.set_tooltip_text("Enviar" if self._is_spanish() else "Send")
        self.send_btn.connect("clicked", self.on_send_clicked)
        if not self.sender_ip:
            self.send_btn.set_sensitive(False)
            self.reply_entry.set_sensitive(False)
        reply_row.append(self.send_btn)

        main_box.append(reply_row)
        self.set_content(main_box)

        self.connect("close-request", self.on_close_request)

    def _is_spanish(self):
        lang = os.environ.get("LANG", "").lower()
        return lang.startswith("es")

    def _apply_css(self):
        provider = Gtk.CssProvider()
        provider.load_from_data(CHAT_CSS.encode("utf-8"))
        Gtk.StyleContext.add_provider_for_display(
            Gdk.Display.get_default(),
            provider,
            Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION,
        )

    def _copy_text(self, text):
        if not text:
            return
        clipboard = Gdk.Display.get_default().get_clipboard()
        clipboard.set(text)
        try:
            p = subprocess.Popen(["wl-copy"], stdin=subprocess.PIPE)
            p.communicate(input=text.encode("utf-8"), timeout=1)
        except Exception:
            pass
        self.status_lbl.set_text(_("copied"))
        GLib.timeout_add(1600, lambda: (self.status_lbl.set_text(self._base_sub_text), False)[1])

    def append_bubble(self, author, message, is_outgoing=False):
        row = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=2)
        row.set_halign(Gtk.Align.END if is_outgoing else Gtk.Align.START)

        bubble = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=4)
        bubble.add_css_class("chat-bubble-out" if is_outgoing else "chat-bubble-in")
        if is_outgoing:
            bubble.set_margin_start(48)
        else:
            bubble.set_margin_end(48)

        click = Gtk.GestureClick()
        click.connect("released", lambda g, n, x, y, txt=message: self._copy_text(txt))
        bubble.add_controller(click)
        bubble.set_cursor_from_name("pointer")
        bubble.set_tooltip_text("Clic para copiar" if self._is_spanish() else "Click to copy")

        author_lbl = Gtk.Label(label=author, xalign=0)
        author_lbl.add_css_class("chat-author")
        bubble.append(author_lbl)

        msg_lbl = Gtk.Label(label=message, xalign=0)
        msg_lbl.set_wrap(True)
        msg_lbl.set_wrap_mode(2)  # Pango.WrapMode.WORD_CHAR
        msg_lbl.set_max_width_chars(44)
        bubble.append(msg_lbl)

        status_check_lbl = None
        if is_outgoing:
            footer = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=6)
            footer.set_halign(Gtk.Align.END)

            resend_btn = Gtk.Button(icon_name="view-refresh-symbolic")
            resend_btn.add_css_class("flat")
            resend_btn.add_css_class("circular")
            resend_btn.set_tooltip_text("Volver a enviar" if self._is_spanish() else "Resend")
            footer.append(resend_btn)

            status_check_lbl = Gtk.Label(label="✓")
            status_check_lbl.add_css_class("chat-status")
            footer.append(status_check_lbl)

            resend_btn.connect(
                "clicked",
                lambda b, txt=message, lbl=status_check_lbl: self._send_message(txt, lbl),
            )
            bubble.append(footer)

        row.append(bubble)
        self.chat_box.append(row)

        def scroll_bottom():
            adj = self.scrolled.get_vadjustment()
            adj.set_value(adj.get_upper() - adj.get_page_size())
            return False

        GLib.idle_add(scroll_bottom)
        return status_check_lbl

    def on_send_clicked(self, widget):
        reply_text = self.reply_entry.get_text().strip()
        if not reply_text or not self.sender_ip:
            return

        self.reply_entry.set_text("")
        you_label = "Tú" if self._is_spanish() else "You"
        status_check_lbl = self.append_bubble(you_label, reply_text, is_outgoing=True)
        self._send_message(reply_text, status_check_lbl)

    def _send_message(self, reply_text, status_check_lbl):
        if not self.sender_ip:
            return
        if status_check_lbl:
            status_check_lbl.remove_css_class("chat-status-err")
            status_check_lbl.add_css_class("chat-status")
            status_check_lbl.set_text("✓")
        self.send_btn.set_sensitive(False)

        def worker():
            try:
                cfg = Config.get()
                cert_file, key_file = get_or_generate_cert()
                client = LocalSendClient(cfg, cert_file, key_file)

                done = threading.Event()
                result_holder = {"ok": False, "msg": ""}

                def on_comp(ok, msg):
                    result_holder["ok"] = bool(ok)
                    result_holder["msg"] = str(msg or "")
                    done.set()

                client.send_text_async(
                    self.sender_ip,
                    self.sender_port,
                    reply_text,
                    target_protocol=self.sender_protocol,
                    on_completed=on_comp,
                )
                done.wait(timeout=20)

                def finish_ui():
                    self.send_btn.set_sensitive(True)
                    if result_holder["ok"]:
                        if status_check_lbl:
                            status_check_lbl.remove_css_class("chat-status-err")
                            status_check_lbl.add_css_class("chat-status")
                            status_check_lbl.set_text("✓✓")
                        self.status_lbl.set_text(self._base_sub_text)
                    else:
                        if status_check_lbl:
                            status_check_lbl.remove_css_class("chat-status")
                            status_check_lbl.add_css_class("chat-status-err")
                            status_check_lbl.set_text("✕")
                        err = result_holder["msg"] or "Error"
                        self.status_lbl.set_text(f"Error: {err}")
                    return False

                GLib.idle_add(finish_ui)
            except Exception as e:
                def err_ui():
                    self.send_btn.set_sensitive(True)
                    if status_check_lbl:
                        status_check_lbl.remove_css_class("chat-status")
                        status_check_lbl.add_css_class("chat-status-err")
                        status_check_lbl.set_text("✕")
                    self.status_lbl.set_text(f"Error: {e}")
                    return False

                GLib.idle_add(err_ui)

        threading.Thread(target=worker, daemon=True).start()

    def on_copy_clicked(self, btn):
        self._copy_text(self.text)
        self.copy_btn.set_label(_("copied"))
        self.copy_btn.add_css_class("success")

    def on_save_clicked(self, btn):
        self.saved_permanently = True
        self.save_btn.set_sensitive(False)
        self.save_btn.set_label(_("file_saved"))

    def on_close_request(self, win):
        if not self.saved_permanently and self.file_path and os.path.exists(self.file_path):
            try:
                os.remove(self.file_path)
            except Exception:
                pass
        return False


class TextApp(Adw.Application):
    def __init__(self, text, sender, file_path, sender_ip, sender_port, sender_protocol):
        super().__init__(application_id=f"es.pulsaros.FlyDrop.TextDialog.{os.getpid()}")
        self.text = text
        self.sender = sender
        self.file_path = file_path
        self.sender_ip = sender_ip
        self.sender_port = sender_port
        self.sender_protocol = sender_protocol

    def do_activate(self):
        win = TextDialogWindow(
            self,
            self.text,
            self.sender,
            self.file_path,
            self.sender_ip,
            self.sender_port,
            self.sender_protocol,
        )
        win.present()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--file", default=None)
    parser.add_argument("--text", default=None)
    parser.add_argument("--sender", default="Dispositivo")
    parser.add_argument("--ip", default="")
    parser.add_argument("--port", type=int, default=53317)
    parser.add_argument("--protocol", default="https")
    args, unknown = parser.parse_known_args()

    text_content = args.text or ""
    if args.file and os.path.exists(args.file):
        try:
            with open(args.file, "r", encoding="utf-8", errors="replace") as f:
                text_content = f.read()
        except Exception as e:
            text_content = f"Error leyendo texto: {e}"

    app = TextApp(text_content, args.sender, args.file, args.ip, args.port, args.protocol)
    app.run(sys.argv[:1])


if __name__ == "__main__":
    main()
