#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Pulsar HBlock - GTK4 / libadwaita window with a WebKit interface.

One window, no separate title bar: the window buttons float over the top of
the card and the whole top strip (and any empty background) drags the window.
"""
import json
import os
import sys
import warnings
import threading
import locale
import gettext

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

try:
    locale.setlocale(locale.LC_ALL, "")
except Exception:
    pass

_t = gettext.translation("pulsaros-hblock", localedir=os.environ.get("PULSAR_HBLOCK_LOCALEDIR") if os.environ.get("PULSAR_HBLOCK_ROOT") else None, fallback=True)
_ = _t.gettext
ngettext = _t.ngettext


def N_(s):
    """Mark a string for translation without translating it yet."""
    return s


warnings.filterwarnings("ignore", category=DeprecationWarning)
import gi  # noqa: E402
gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")
gi.require_version("WebKit", "6.0")
from gi.repository import Gtk, Adw, GLib, Gdk, Gio, WebKit  # noqa: E402

import hblock_core as core  # noqa: E402
import hblock_lists as lists  # noqa: E402

APP_ID = "es.inled.PulsarHBlock"
HERE = os.path.dirname(os.path.abspath(__file__))
TESTING = core.TESTING

# ---------------------------------------------------------------------------
# Every string the web page shows. The page asks for them by their English
# text (t("Update now")), so translators only deal with these N_() calls.
# ---------------------------------------------------------------------------
UI = [
    N_("Ad Block"),
    N_("Overview"), N_("Lists"), N_("Rules"),
    N_("Protection is on"), N_("Protection is off"),
    N_("{count} domains are blocked on this computer."),
    N_("Turn it on to block ads, trackers and malicious domains in every app."),
    N_("hblock is not installed."),
    N_("Update now"), N_("Updating lists..."), N_("Working..."),
    N_("Blocked domains"), N_("Active lists"), N_("{active} of {total}"),
    N_("Last update"), N_("Next automatic update"), N_("Not scheduled"), N_("Never"),
    N_("{raw} entries in the lists became {total} unique domains."),
    N_("Largest lists"), N_("Domains each active list contributes, as of the last update from this app."),
    N_("Update once to see how many domains each list provides."),
    N_("Domains over time"), N_("Total blocked domains after each update."),
    N_("The history grows with every update. At least two updates are needed."),
    N_("The daily automatic update ran after the last update from this app, so the per-list numbers may be older."),
    N_("Check a domain"), N_("Find out whether a domain is blocked and which list blocks it."),
    N_("Check"),
    N_("{domain} is blocked."), N_("{domain} is not blocked."),
    N_("Blocked by: {names}"),
    N_("It is in your \"Always block\" rules."),
    N_("It is in your \"Always allow\" rules, so it is let through."),
    N_("Protection is off, so nothing is blocked right now."),
    N_("The lists have not been downloaded yet, so the source cannot be shown."),
    N_("It appears in a list that is currently turned off: {names}"),
    N_("Blocked requests are not counted"),
    N_("Ad Block works through the hosts file. Apps read it before they ask any DNS server, so blocked lookups never reach a resolver and there is no query log to count. Showing live blocked requests, top queried domains or queries per hour would need a local DNS server that replaces your system DNS. Ad Block does not do that, so those numbers are not shown instead of being invented."),
    N_("Search lists"), N_("Add list"),
    N_("Add a blocklist"),
    N_("Hosts files (0.0.0.0 domain) and plain domain lists work. Lists in Adblock syntax (||domain^) are not supported."),
    N_("Address"),
    N_("Name (optional)"), N_("My list"),
    N_("Check and add"), N_("Checking..."), N_("Cancel"),
    N_("Found {count} domains in this list."),
    N_("Your lists"), N_("hblock default lists"),
    N_("Default lists can be turned off but not removed."),
    N_("You have not added any list yet."),
    N_("{count} domains"), N_("Not downloaded yet"), N_("Using the last good copy"),
    N_("Not applied yet"), N_("Remove"), N_("No lists match your search."),
    N_("{count} unapplied changes"), N_("Discard"), N_("Apply"),
    N_("Always allow"), N_("Domains that are never blocked, even if a list contains them. Exact domains only."),
    N_("Always block"), N_("Extra domains to block on top of the lists."),
    N_("Add"), N_("No domains yet."),
    N_("Applied. {count} domains are blocked."),
    N_("Saved. The changes will be used the next time protection is turned on."),
    N_("Updated: {total} domains from {lists} lists."),
    N_("{failed} lists could not be downloaded."),
    N_("Protection turned on: {total} domains blocked."), N_("Protection turned off."),
    N_("The first update downloads about 50 lists and can take a minute."),
    # errors
    N_("Only http:// and https:// addresses are supported."),
    N_("Enter an address."),
    N_("The address is too long."),
    N_("The address cannot contain spaces."),
    N_("This is not a valid address."),
    N_("Addresses with a user name or password are not accepted."),
    N_("This list is already in your lists."),
    N_("Could not reach the server."),
    N_("The server took too long to answer."),
    N_("The list was not found (error 404)."),
    N_("The server answered with error {code}."),
    N_("The list is too big (over 80 MB)."),
    N_("This list uses Adblock syntax (||domain^), which hblock cannot read. Look for its hosts or domains version."),
    N_("No domains were found in this list."),
    N_("Enter a domain."),
    N_("This is not a valid domain. Use only the name, for example ads.example.com."),
    N_("This domain is already in the list."),
    N_("Authorization was cancelled."),
    N_("The helper could not be found. Reinstall pulsaros-hblock."),
    N_("hblock is not installed. Install the hblock package first."),
    N_("The operation took too long."),
    N_("Another operation is already running."),
    N_("hblock failed: {detail}"),
    N_("hblock returned an unexpected result."),
    N_("Protection is not on. Turn it on first."),
    N_("Something unexpected went wrong: {detail}"),
    N_("Too many entries."),
    N_("The configuration is not valid."),
    N_("Error: {code}"),
]

ERR = {
    "url_scheme": "Only http:// and https:// addresses are supported.",
    "url_empty": "Enter an address.",
    "url_long": "The address is too long.",
    "url_space": "The address cannot contain spaces.",
    "url_invalid": "This is not a valid address.",
    "url_credentials": "Addresses with a user name or password are not accepted.",
    "dup": "This list is already in your lists.",
    "network": "Could not reach the server.",
    "timeout": "The server took too long to answer.",
    "http_404": "The list was not found (error 404).",
    "too_big": "The list is too big (over 80 MB).",
    "format_adblock": "This list uses Adblock syntax (||domain^), which hblock cannot read. Look for its hosts or domains version.",
    "empty": "No domains were found in this list.",
    "domain_empty": "Enter a domain.",
    "domain_invalid": "This is not a valid domain. Use only the name, for example ads.example.com.",
    "domain_dup": "This domain is already in the list.",
    "auth_cancelled": "Authorization was cancelled.",
    "no_helper": "The helper could not be found. Reinstall pulsaros-hblock.",
    "no_hblock": "hblock is not installed. Install the hblock package first.",
    "busy": "Another operation is already running.",
    "hblock_failed": "hblock failed: {detail}",
    "hblock_bad_output": "hblock returned an unexpected result.",
    "not_enabled": "Protection is not on. Turn it on first.",
    "internal": "Something unexpected went wrong: {detail}",
    "lists_too_many": "Too many entries.",
    "rules_too_many": "Too many entries.",
    "config_invalid": "The configuration is not valid.",
    "validation": "The configuration is not valid.",
    "usage": "The configuration is not valid.",
}
ERR_TIMEOUT_OP = "The operation took too long."

# JS names of the strings that are reached by code, not by their English text.
PAGE_STRINGS = {"errors": {k: _(v) for k, v in {**ERR, "timeout_op": ERR_TIMEOUT_OP}.items()}}
PAGE_STRINGS["errors"]["http_x"] = _("The server answered with error {code}.")
PAGE_STRINGS["errors"]["generic"] = _("Error: {code}")


def catalog():
    return {s: _(s) for s in UI}


# ---------------------------------------------------------------------------


class Win(Adw.ApplicationWindow):
    def __init__(self, app):
        super().__init__(application=app, title=_("Ad Block"))
        self.set_default_size(980, 700)
        self.set_size_request(560, 480)
        if TESTING and os.environ.get("PULSAR_HBLOCK_SIZE"):
            w, h = os.environ["PULSAR_HBLOCK_SIZE"].split("x")
            self.set_default_size(int(w), int(h))
        self.add_css_class("hblock-window")
        self._press = None  # last button press seen by the web view, for begin_move
        self._busy = False

        if TESTING:
            # Plain, predictable controls in the private test session.
            Gtk.Settings.get_default().set_property("gtk-decoration-layout", "close,minimize,maximize:")
            scheme = os.environ.get("PULSAR_HBLOCK_SCHEME")
            if scheme:
                Adw.StyleManager.get_default().set_color_scheme(
                    Adw.ColorScheme.FORCE_DARK if scheme == "dark" else Adw.ColorScheme.FORCE_LIGHT)

        self.webview = self._make_webview()

        # Window buttons live INSIDE the card, over the web content (no title bar).
        controls_l = Gtk.WindowControls(side=Gtk.PackType.START)
        controls_r = Gtk.WindowControls(side=Gtk.PackType.END)
        for c in (controls_l, controls_r):
            c.set_valign(Gtk.Align.CENTER)
        bar = Gtk.CenterBox()
        bar.set_start_widget(controls_l)
        bar.set_end_widget(controls_r)
        bar.set_margin_start(14)
        bar.set_margin_end(14)
        bar.set_size_request(-1, 52)
        handle = Gtk.WindowHandle()  # drag the window by this strip; double click maximizes
        handle.set_child(bar)
        handle.set_valign(Gtk.Align.START)
        handle.set_hexpand(True)

        overlay = Gtk.Overlay()
        overlay.set_child(self.webview)
        overlay.add_overlay(handle)
        self.set_content(overlay)

        # remember the last press (for dragging from the page background)
        click = Gtk.GestureClick()
        click.set_button(0)
        click.set_propagation_phase(Gtk.PropagationPhase.CAPTURE)
        click.connect("pressed", self._on_press)
        self.webview.add_controller(click)

        if TESTING and os.environ.get("PULSAR_HBLOCK_LOGMOTION"):
            mot = Gtk.EventControllerMotion()
            mot.set_propagation_phase(Gtk.PropagationPhase.CAPTURE)
            mot.connect("motion", lambda c, x, y: print("MOT %.0f %.0f" % (x, y), flush=True))
            self.add_controller(mot)
            self.connect("notify::maximized", lambda *a: print("MAX", self.is_maximized(), flush=True))

        sm = Adw.StyleManager.get_default()
        sm.connect("notify::dark", lambda *a: self._push_theme())
        if hasattr(sm.props, "accent_color_rgba"):
            sm.connect("notify::accent-color-rgba", lambda *a: self._push_theme())

    # -- web view ---------------------------------------------------------
    def _make_webview(self):
        ucm = WebKit.UserContentManager()
        ucm.register_script_message_handler("pulsar", None)
        ucm.connect("script-message-received::pulsar", self._on_message)
        boot = "window.PULSAR = %s;" % json.dumps({
            "strings": catalog(),
            "errors": PAGE_STRINGS["errors"],
            "lang": (locale.getlocale()[0] or "en").replace("_", "-"),
            "testing": TESTING,
        })
        ucm.add_script(WebKit.UserScript.new(
            boot, WebKit.UserContentInjectedFrames.TOP_FRAME, WebKit.UserScriptInjectionTime.START, None, None))
        wv = WebKit.WebView(user_content_manager=ucm)
        wv.set_hexpand(True)
        wv.set_vexpand(True)
        wv.set_background_color(Gdk.RGBA())
        s = wv.get_settings()
        s.set_enable_developer_extras(False)
        s.set_enable_javascript(True)
        s.set_allow_file_access_from_file_urls(False)
        wv.connect("context-menu", lambda *a: True)
        wv.connect("decide-policy", self._on_policy)
        wv.connect("load-changed", self._on_load)
        wv.load_uri("file://" + os.path.join(HERE, "app.html"))
        return wv

    def _on_policy(self, wv, decision, dtype):
        if dtype in (WebKit.PolicyDecisionType.NAVIGATION_ACTION, WebKit.PolicyDecisionType.NEW_WINDOW_ACTION):
            uri = decision.get_navigation_action().get_request().get_uri()
            if not uri.startswith("file://" + HERE):
                decision.ignore()
                return True
        return False

    def _on_load(self, wv, event):
        if event == WebKit.LoadEvent.FINISHED:
            self._push_theme()
            if TESTING and os.environ.get("PULSAR_HBLOCK_TEST_SCRIPT"):
                GLib.timeout_add(600, self._run_test_script)

    def _push_theme(self):
        sm = Adw.StyleManager.get_default()
        accent = "#0a84ff"
        try:
            c = sm.get_accent_color_rgba()
            accent = "rgb(%d,%d,%d)" % (round(c.red * 255), round(c.green * 255), round(c.blue * 255))
        except Exception:
            pass
        win = self._window_color()
        self.webview.set_background_color(win)
        self.js("window.__setTheme && window.__setTheme(%s, %s, %s)" % (
            json.dumps("dark" if sm.get_dark() else "light"), json.dumps(accent), json.dumps(win.to_string())))

    def _window_color(self):
        """The theme's window background, so the page blends with the window."""
        try:
            ok, rgba = self.get_style_context().lookup_color("window_bg_color")
            if ok:
                return rgba
        except Exception:
            pass
        rgba = Gdk.RGBA()
        rgba.parse("#242424" if Adw.StyleManager.get_default().get_dark() else "#fafafa")
        return rgba

    def js(self, code):
        self.webview.evaluate_javascript(code, -1, None, None, None, None, None)

    # -- window actions ---------------------------------------------------
    def _on_press(self, gesture, n_press, x, y):
        ev = gesture.get_current_event()
        self._press = (gesture.get_current_button(), x, y, ev.get_time() if ev else 0, ev.get_device() if ev else None, n_press)

    def _begin_move(self):
        if not self._press or self.is_maximized() or self.is_fullscreen():
            return
        button, x, y, ts, device, _n = self._press
        if not device:
            return
        native = self.get_native() or self
        surface = native.get_surface()
        pt = self.webview.translate_coordinates(native, x, y)
        wx, wy = pt if pt else (x, y)
        try:
            ox, oy = native.get_surface_transform()
        except Exception:
            ox, oy = 0, 0
        surface.begin_move(device, button or 1, wx + ox, wy + oy, ts)

    def _toggle_max(self):
        if self.is_maximized():
            self.unmaximize()
        else:
            self.maximize()

    # -- bridge -----------------------------------------------------------
    METHODS = {
        "overview": lambda p: core.get_overview(),
        "config": lambda p: core.get_config(),
        "preview": lambda p: core.preview_list(p.get("url", "")),
        "check": lambda p: core.check_domain(p.get("domain", "")),
        "validate_url": lambda p: _validate_url(p.get("url", "")),
        "validate_domain": lambda p: _validate_domain(p.get("domain", "")),
        "toggle": lambda p: core.run_action("enable" if p.get("on") else "disable"),
        "update": lambda p: core.run_action("update"),
        "apply": lambda p: core.run_action("apply", p.get("config")),
    }

    def _on_message(self, ucm, value):
        try:
            msg = json.loads(value.to_string())
        except Exception:
            return
        m = msg.get("method")
        if m == "begin_move":
            self._begin_move()
            return
        if m == "toggle_max":
            self._toggle_max()
            return
        if m == "log" and TESTING:  # test hook
            print("JS:", msg.get("text"), flush=True)
            return
        fn = self.METHODS.get(m)
        rid = msg.get("id")
        if not fn or rid is None:
            return
        params = msg.get("params") or {}

        def work():
            try:
                res = fn(params)
            except Exception as exc:  # noqa: BLE001
                res = {"ok": False, "code": "internal", "data": {"detail": "%s: %s" % (type(exc).__name__, exc)}}
            GLib.idle_add(self.js, "window.__reply(%d, %s)" % (int(rid), json.dumps(res)))

        threading.Thread(target=work, daemon=True).start()

    # -- test driver (only with PULSAR_HBLOCK_ROOT, never in a real session) ---
    def _run_test_script(self):
        try:
            with open(os.environ["PULSAR_HBLOCK_TEST_SCRIPT"], encoding="utf-8") as f:
                self._steps = json.load(f)
        except Exception as exc:  # noqa: BLE001
            print("test script error:", exc, flush=True)
            self.get_application().quit()
            return False
        self._step_i = 0
        GLib.idle_add(self._next_step)
        return False

    def _next_step(self):
        if self._step_i >= len(self._steps):
            print("TEST-DONE", flush=True)
            self.get_application().quit()
            return False
        st = self._steps[self._step_i]
        self._step_i += 1
        delay = int(st.get("wait", 300))
        if "js" in st:
            self.js(st["js"])
        if "size" in st:
            self.set_default_size(*st["size"])
        if "move" in st:  # exercise the same code path the page uses
            self._press = (1, 200, 20, Gdk.CURRENT_TIME, self._test_device(), 1)
            self._begin_move()
        if "toggle_max" in st:
            self._toggle_max()
        if "shot" in st:
            GLib.timeout_add(delay, self._shot, st["shot"])
        else:
            GLib.timeout_add(delay, self._next_step)
        return False

    def _test_device(self):
        seat = Gdk.Display.get_default().get_default_seat()
        return seat.get_pointer() if seat else None

    def _shot(self, path):
        sm = Adw.StyleManager.get_default()
        print("JS: theme dark=%s scheme=%s" % (sm.get_dark(), sm.get_color_scheme()), flush=True)
        paintable = Gtk.WidgetPaintable.new(self)
        w, h = self.get_width(), self.get_height()
        snap = Gtk.Snapshot()
        paintable.snapshot(snap, w, h)
        node = snap.to_node()
        renderer = self.get_native().get_renderer()
        if node and renderer:
            tex = renderer.render_texture(node, None)
            tex.save_to_png(path)
            print("SHOT", path, w, h, flush=True)
        else:
            self._shot_tries = getattr(self, "_shot_tries", 0) + 1
            if self._shot_tries < 10:
                self.webview.queue_draw()
                GLib.timeout_add(300, self._shot, path)
                return False
            print("SHOT-FAILED", path, flush=True)
        self._shot_tries = 0
        GLib.timeout_add(100, self._next_step)
        return False


def _validate_url(url):
    u, err = lists.validate_url(url)
    return {"ok": err is None, "url": u, "error": err}


def _validate_domain(d):
    v, err = lists.validate_domain(d)
    return {"ok": err is None, "domain": v, "error": err}


class App(Adw.Application):
    def __init__(self):
        super().__init__(application_id=APP_ID)
        self.win = None

    def do_activate(self):
        if not self.win:
            self.win = Win(self)
        self.win.present()


if __name__ == "__main__":
    sys.exit(App().run(sys.argv))
