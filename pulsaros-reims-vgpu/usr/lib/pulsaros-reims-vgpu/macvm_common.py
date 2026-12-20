#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Shared bits for the MacOS app: translations, CSS, threads and dialogs."""

import gettext
import os
import threading

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")
from gi.repository import Adw, Gdk, GLib, Gtk  # noqa: E402

_t = gettext.translation("pulsaros-reims-vgpu", fallback=True)
_ = _t.gettext
ngettext = _t.ngettext


def N_(message):
    """Marks a message for translation; it is translated later with _()."""
    return message


def format_size(memory_gb):
    return "%d GB" % memory_gb


def human_state(state):
    states = {"running": N_("running"), "stopped": N_("stopped"), "broken": N_("broken")}
    if state in states:
        return _(states[state])
    return state


_CSS = b"""
.macvm-mono {
  font-family: monospace;
  font-size: 0.92em;
}
.macvm-banner {
  padding: 8px 12px;
}
"""


def install_css():
    provider = Gtk.CssProvider()
    provider.load_from_data(_CSS)
    display = Gdk.Display.get_default()
    if display is not None:
        Gtk.StyleContext.add_provider_for_display(
            display, provider, Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION
        )


def make_text_view(wrap=True, monospace=True):
    view = Gtk.TextView()
    view.set_editable(False)
    view.set_cursor_visible(False)
    view.set_monospace(monospace)
    view.set_wrap_mode(Gtk.WrapMode.WORD_CHAR if wrap else Gtk.WrapMode.NONE)
    view.set_left_margin(10)
    view.set_right_margin(10)
    view.set_top_margin(8)
    view.set_bottom_margin(8)
    view.add_css_class("macvm-mono")
    buffer = view.get_buffer()
    buffer.create_tag("ok", foreground="#2ec27e")
    buffer.create_tag("fail", foreground="#e01b24", weight=700)
    return view


def set_text(view, text):
    view.get_buffer().set_text(text or "")


def append_line(view, line):
    buffer = view.get_buffer()
    end = buffer.get_end_iter()
    if buffer.get_char_count():
        buffer.insert(end, "\n")
        end = buffer.get_end_iter()
    buffer.insert(end, line)
    mark = buffer.create_mark(None, buffer.get_end_iter(), False)
    view.scroll_mark_onscreen(mark)


def run_async(function, on_done):
    """Run `function` in a thread and hand its result (or exception) to the UI."""

    def runner():
        try:
            result = function()
        except Exception as error:  # noqa: BLE001 - reported in the UI
            result = error

        def deliver():
            on_done(result)
            return False

        GLib.idle_add(deliver)

    threading.Thread(target=runner, daemon=True).start()


def run_stream(command, on_line, on_done):
    """Run a command streaming lines to `on_line`, then report to `on_done`."""
    import reims_backend as backend

    def emit(line):
        GLib.idle_add(_emit_line, on_line, line)

    def runner():
        try:
            status, output = backend.run_stream(command, emit)
        except Exception as error:  # noqa: BLE001
            status, output = -1, str(error)

        def deliver():
            on_done(status, output)
            return False

        GLib.idle_add(deliver)

    threading.Thread(target=runner, daemon=True).start()


def _emit_line(on_line, line):
    on_line(line)
    return False


def confirm(parent, heading, body, accept_label, on_accept):
    """Ask before a destructive action."""
    if hasattr(Adw, "AlertDialog"):
        dialog = Adw.AlertDialog(heading=heading, body=body)
        dialog.add_response("cancel", _("Cancel"))
        dialog.add_response("accept", accept_label)
        dialog.set_response_appearance("accept", Adw.ResponseAppearance.DESTRUCTIVE)
        dialog.set_default_response("cancel")
        dialog.set_close_response("cancel")

        def response(_dialog, response_id):
            if response_id == "accept":
                on_accept()

        dialog.connect("response", response)
        dialog.present(parent)
        return
    dialog = Adw.MessageDialog(transient_for=parent, modal=True, heading=heading, body=body)
    dialog.add_response("cancel", _("Cancel"))
    dialog.add_response("accept", accept_label)
    dialog.set_response_appearance("accept", Adw.ResponseAppearance.DESTRUCTIVE)
    dialog.set_default_response("cancel")

    def response(_dialog, response_id):
        if response_id == "accept":
            on_accept()

    dialog.connect("response", response)
    dialog.present()


def show_text_dialog(parent, title, text):
    """A read-only window with monospaced text (logs, QEMU command, ...)."""
    view = make_text_view(wrap=False)
    set_text(view, text)
    scroller = Gtk.ScrolledWindow()
    scroller.set_child(view)
    scroller.set_vexpand(True)
    scroller.set_hexpand(True)

    header = Adw.HeaderBar()
    header.set_title_widget(Gtk.Label(label=title))
    toolbar = Adw.ToolbarView()
    toolbar.add_top_bar(header)
    toolbar.set_content(scroller)

    if hasattr(Adw, "Dialog"):
        dialog = Adw.Dialog()
        dialog.set_title(title)
        dialog.set_content_width(760)
        dialog.set_content_height(540)
        dialog.set_child(toolbar)
        dialog.present(parent)
        return
    window = Gtk.Window(title=title)
    window.set_transient_for(parent)
    window.set_modal(True)
    window.set_default_size(760, 540)
    window.set_child(toolbar)
    window.present()
