#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Pulsar Store - Modern App & Ecosystem Center for Pulsar OS.
Native Libadwaita / GTK4 Interface.
"""

import gettext
import os
import subprocess
import sys
import threading
import time
import urllib.request
from typing import Dict, Any, List, Optional

import gi
gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")
gi.require_version("GdkPixbuf", "2.0")
from gi.repository import Gtk, Adw, GLib, Gio, Gdk, GdkPixbuf

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
if SCRIPT_DIR not in sys.path:
    sys.path.insert(0, SCRIPT_DIR)

from store_core import StoreCore

_t = gettext.translation("pulsar-store", fallback=True)
_ = _t.gettext
pgettext = _t.pgettext


class PulsarStoreWindow(Adw.ApplicationWindow):
    def __init__(self, app):
        super().__init__(application=app, title=_("Store"))
        self.set_default_size(1040, 700)
        self.set_size_request(800, 520)

        self.core = StoreCore(
            log_fn=self.on_log_message,
            icon_loaded_cb=lambda: GLib.idle_add(self.render_current_view)
        )
        self.current_category = "discover"
        self.current_item = None
        self.active_operations: Dict[str, str] = {}  # item_id -> action
        # item_id -> selected edition key ("arch", "debian", "flatpak")
        self._selected_edition: Dict[str, str] = {}
        self._pending_install_id: Optional[str] = None
        self._catalog_ready = False

        self.load_css()
        self.build_ui()
        self.apply_fixed_theme()

        threading.Thread(target=self._initial_load, daemon=True).start()

    def load_css(self):
        css_file = os.path.join(SCRIPT_DIR, "styles.css")
        if os.path.exists(css_file):
            provider = Gtk.CssProvider()
            provider.load_from_path(css_file)
            Gtk.StyleContext.add_provider_for_display(
                Gdk.Display.get_default(),
                provider,
                Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION
            )

    def on_log_message(self, msg: str):
        print(f"[PulsarStore] {msg}")

    def apply_fixed_theme(self):
        """English: Force a fixed dark 'Mac App Store' look regardless of the
        installed system theme by overriding the GTK theme colors for this app.
        Español: Fuerza un aspecto fijo tipo 'Mac App Store' (oscuro) sin importar
        el tema del sistema, sobrescribiendo los colores GTK de esta app."""
        css = b"""
        window.unscaled, dialog.message, window.dialog {
            background-color: #1e1e20;
            color: #f2f2f7;
        }
        headerbar {
            background-color: #26262a;
            color: #f2f2f7;
        }
        headerbar button {
            color: #f2f2f7;
        }
        .navigation-sidebar {
            background-color: #26262a;
        }
        .navigation-sidebar > row {
            color: #f2f2f7;
        }
        .navigation-sidebar > row image {
            color: #0a84ff;
        }
        .navigation-sidebar > row:selected {
            background-color: alpha(#0a84ff, 0.22);
        }
        .navigation-sidebar > row:selected label {
            color: #ffffff;
        }
        scrollbar {
            background: transparent;
        }
        """
        provider = Gtk.CssProvider()
        try:
            provider.load_from_data(css)
        except TypeError:
            provider.load_from_data(css.decode("utf-8"))
        Gtk.StyleContext.add_provider_for_display(
            Gdk.Display.get_default(),
            provider,
            Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION + 1
        )
        self.add_css_class("store-root")

    def build_ui(self):
        self.toast_overlay = Adw.ToastOverlay()
        self.set_content(self.toast_overlay)

        self.toolbar_view = Adw.ToolbarView()
        self.toast_overlay.set_child(self.toolbar_view)

        # HeaderBar
        self.header_bar = Adw.HeaderBar()
        self.toolbar_view.add_top_bar(self.header_bar)

        # Back Button
        self.btn_back = Gtk.Button(icon_name="go-previous-symbolic")
        self.btn_back.set_tooltip_text(_("Back"))
        self.btn_back.set_visible(False)
        self.btn_back.connect("clicked", self.on_back_clicked)
        self.header_bar.pack_start(self.btn_back)

        # Search Entry in Header
        self.search_entry = Gtk.SearchEntry(placeholder_text=_("Search apps, extensions, Sayri AI…"))
        self.search_entry.set_hexpand(True)
        self.search_entry.set_max_width_chars(32)
        self.search_entry.add_css_class("store-search")
        self.search_entry.connect("search-changed", self.on_search_changed)
        self.header_bar.set_title_widget(self.search_entry)

        # Refresh Button
        self.btn_refresh = Gtk.Button(icon_name="view-refresh-symbolic")
        self.btn_refresh.set_tooltip_text(_("Refresh Store"))
        self.btn_refresh.connect("clicked", self.on_refresh_clicked)
        self.header_bar.pack_end(self.btn_refresh)

        # Navigation Split View
        self.split_view = Adw.NavigationSplitView()
        self.toolbar_view.set_content(self.split_view)

        # Sidebar Navigation (Compact)
        sidebar_page = Adw.NavigationPage(title=_("Categories"))
        sidebar_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=2)
        sidebar_box.set_margin_top(8)
        sidebar_box.set_margin_bottom(8)
        sidebar_box.set_margin_start(8)
        sidebar_box.set_margin_end(8)
        sidebar_box.add_css_class("store-sidebar")
        sidebar_page.set_child(sidebar_box)

        self.sidebar_list = Gtk.ListBox()
        self.sidebar_list.set_selection_mode(Gtk.SelectionMode.SINGLE)
        self.sidebar_list.add_css_class("navigation-sidebar")
        self.sidebar_list.connect("row-selected", self.on_category_selected)
        sidebar_box.append(self.sidebar_list)

        self.categories_data = [
            ("discover", _("Discover"), "starred-symbolic"),
            ("apps", _("Applications"), "application-x-executable-symbolic"),
            ("extensions", _("Extensions"), "application-x-addon-symbolic"),
            ("sayri", _("Sayri AI"), "emblem-system-symbolic"),
            # TRANSLATORS: sidebar category listing everything that is installed
            ("installed", pgettext("sidebar", "Installed"), "emblem-default-symbolic"),
            ("updates", _("Updates"), "software-update-available-symbolic"),
        ]

        for cat_id, title, icon_name in self.categories_data:
            row = Gtk.ListBoxRow()
            row.add_css_class("sidebar-compact-row")
            row.cat_id = cat_id

            hbox = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=10)
            hbox.set_margin_top(4)
            hbox.set_margin_bottom(4)
            hbox.set_margin_start(6)
            hbox.set_margin_end(6)

            icon = Gtk.Image.new_from_icon_name(icon_name)
            icon.set_pixel_size(16)
            icon.add_css_class("sidebar-icon")
            hbox.append(icon)

            lbl = Gtk.Label(label=title)
            lbl.add_css_class("sidebar-label")
            lbl.set_halign(Gtk.Align.START)
            hbox.append(lbl)

            row.set_child(hbox)
            self.sidebar_list.append(row)

        self.split_view.set_sidebar(sidebar_page)

        # Content View
        content_page = Adw.NavigationPage(title=_("Store Content"))
        self.content_stack = Gtk.Stack()
        self.content_stack.set_transition_type(Gtk.StackTransitionType.CROSSFADE)
        content_page.set_child(self.content_stack)
        self.split_view.set_content(content_page)

        # Page 1: Browser Scroll View
        self.browser_scroll = Gtk.ScrolledWindow()
        self.browser_scroll.set_vexpand(True)
        self.browser_clamp = Adw.Clamp()
        self.browser_clamp.set_maximum_size(960)
        self.browser_clamp.set_tightening_threshold(700)
        self.browser_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=16)
        self.browser_box.set_valign(Gtk.Align.START)
        self.browser_box.set_vexpand(False)
        self.browser_box.set_margin_top(18)
        self.browser_box.set_margin_bottom(24)
        self.browser_box.set_margin_start(18)
        self.browser_box.set_margin_end(18)
        self.browser_clamp.set_child(self.browser_box)
        self.browser_scroll.set_child(self.browser_clamp)
        self.content_stack.add_named(self.browser_scroll, "browser")

        # Page 2: Detail Scroll View
        self.detail_scroll = Gtk.ScrolledWindow()
        self.detail_scroll.set_vexpand(True)
        self.detail_clamp = Adw.Clamp()
        self.detail_clamp.set_maximum_size(860)
        self.detail_clamp.set_tightening_threshold(620)
        self.detail_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=18)
        self.detail_box.set_valign(Gtk.Align.START)
        self.detail_box.set_vexpand(False)
        self.detail_box.set_margin_top(18)
        self.detail_box.set_margin_bottom(28)
        self.detail_box.set_margin_start(18)
        self.detail_box.set_margin_end(18)
        self.detail_clamp.set_child(self.detail_box)
        self.detail_scroll.set_child(self.detail_clamp)
        self.content_stack.add_named(self.detail_scroll, "details")

        first_row = self.sidebar_list.get_row_at_index(0)
        if first_row:
            self.sidebar_list.select_row(first_row)

    def _initial_load(self):
        self.core.refresh_catalog()
        def _ready():
            self._catalog_ready = True
            self.render_current_view()
            self._process_pending_install()
        GLib.idle_add(_ready)

    @staticmethod
    def _progress_label(action: str, name: Optional[str] = None) -> str:
        """Present-progressive text for an action ("Installing…"), with or without the item name."""
        if name is None:
            return {
                "install": _("Installing…"),
                "uninstall": _("Removing…"),
                "update": _("Updating…"),
            }.get(action, _("Working…"))
        return {
            "install": _("Installing {name}…"),
            "uninstall": _("Removing {name}…"),
            "update": _("Updating {name}…"),
        }.get(action, _("Working on {name}…")).format(name=name)

    @staticmethod
    def _failure_label(action: str, name: str) -> str:
        return {
            "install": _("Could not install {name}."),
            "uninstall": _("Could not remove {name}."),
            "update": _("Could not update {name}."),
        }.get(action, _("The operation on {name} failed.")).format(name=name)

    def show_toast(self, message: str):
        toast = Adw.Toast.new(message)
        toast.set_timeout(3)
        self.toast_overlay.add_toast(toast)

    def show_success_dialog(self, item: Dict[str, Any], action: str):
        """Displays an overlay popup with green checkmark when action completes."""
        item_name = item.get("name", item.get("id", _("Package")))
        action_map = {
            "install": (_("Installed: {name}"), _("{name} has been installed successfully.")),
            "uninstall": (_("Removed: {name}"), _("{name} has been removed from your system.")),
            "update": (_("Updated: {name}"), _("{name} has been updated to the latest version.")),
        }
        act_title, act_desc = action_map.get(action, (_("Completed: {name}"), _("{name}: the operation has completed.")))

        dialog = Adw.MessageDialog(
            transient_for=self,
            heading=act_title.format(name=item_name),
            body=act_desc.format(name=item_name)
        )
        dialog.add_response("ok", _("Done"))
        dialog.set_default_response("ok")

        # Green checkmark badge
        check_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
        check_box.set_halign(Gtk.Align.CENTER)
        check_box.set_valign(Gtk.Align.CENTER)

        badge = Gtk.Box()
        badge.add_css_class("success-check-badge")
        badge.set_halign(Gtk.Align.CENTER)

        check_icon = Gtk.Image.new_from_icon_name("emblem-ok-symbolic")
        check_icon.set_pixel_size(48)
        badge.append(check_icon)
        check_box.append(badge)

        dialog.set_extra_child(check_box)
        dialog.present()

        # Auto-dismiss after 4s
        GLib.timeout_add_seconds(4, lambda: (dialog.close() if dialog.is_visible() else None))

    def on_refresh_clicked(self, _btn):
        if self.active_operations:
            return
        self.btn_refresh.set_sensitive(False)
        self.show_toast(_("Refreshing store catalog…"))

        def _do():
            self.core.refresh_catalog(force=True)
            GLib.idle_add(self._after_refresh)

        threading.Thread(target=_do, daemon=True).start()

    def _after_refresh(self):
        self.btn_refresh.set_sensitive(True)
        self.render_current_view()
        self.show_toast(_("Catalog updated from repository."))

    def on_search_changed(self, entry):
        query = entry.get_text()
        if query:
            self.btn_back.set_visible(False)
            self.content_stack.set_visible_child_name("browser")
            self.render_search_results(query)
        else:
            self.render_current_view()

    def on_category_selected(self, _listbox, row):
        if not row:
            return
        self.current_category = getattr(row, "cat_id", "discover")
        self.search_entry.set_text("")
        self.btn_back.set_visible(False)
        self.content_stack.set_visible_child_name("browser")
        self.render_current_view()

    def on_back_clicked(self, _btn):
        self.btn_back.set_visible(False)
        self.content_stack.set_visible_child_name("browser")

    def clear_container(self, container):
        while True:
            child = container.get_first_child()
            if not child:
                break
            container.remove(child)

    def get_item_icon_widget(self, item: Dict[str, Any], size: int = 48) -> Gtk.Widget:
        cached = self.core.get_cached_icon(item)
        if cached and os.path.isfile(cached):
            try:
                gfile = Gio.File.new_for_path(cached)
                texture = Gdk.Texture.new_from_file(gfile)
                img = Gtk.Image.new_from_paintable(texture)
                img.set_pixel_size(size)
                img.add_css_class("app-icon" if size <= 52 else "app-icon-detail")
                return img
            except Exception as e:
                print(f"[Icon Error] {e}")

        # Fallback to subtle letter avatar
        name = item.get("name", item.get("id", "?")).strip()
        first_char = (name[0] if name else "?").upper()

        box = Gtk.Box()
        box.set_size_request(size, size)
        box.set_valign(Gtk.Align.CENTER)
        box.set_halign(Gtk.Align.CENTER)
        box.add_css_class("letter-avatar" if size <= 52 else "letter-avatar-detail")

        lbl = Gtk.Label(label=first_char)
        lbl.set_hexpand(True)
        lbl.set_vexpand(True)
        lbl.set_valign(Gtk.Align.CENTER)
        lbl.set_halign(Gtk.Align.CENTER)
        box.append(lbl)
        return box

    def render_current_view(self):
        self.clear_container(self.browser_box)

        if self.current_category == "updates":
            self.render_updates_view()
            return

        items = self.core.get_items_by_category(self.current_category)

        cat_titles = {
            "discover": _("Discover & Highlights"),
            "apps": _("Applications"),
            "extensions": _("GNOME Shell Extensions"),
            "sayri": _("Sayri AI Ecosystem"),
            "installed": _("Installed Components")
        }
        title_text = cat_titles.get(self.current_category, self.current_category.capitalize())

        header_lbl = Gtk.Label(label=title_text)
        header_lbl.add_css_class("store-section-title")
        header_lbl.set_halign(Gtk.Align.START)
        self.browser_box.append(header_lbl)

        if not items:
            status = Adw.StatusPage()
            status.set_icon_name("emblem-default-symbolic")
            status.set_title(_("No packages available"))
            status.set_description(_("No items found in this section from the official repository."))
            self.browser_box.append(status)
            return

        # Mac App Store home: ranked two-column lists (1..N with GET buttons)
        columns = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=28)
        columns.set_homogeneous(True)
        columns.set_hexpand(True)
        self.browser_box.append(columns)

        half = (len(items) + 1) // 2
        for col_idx, chunk in enumerate((items[:half], items[half:])):
            list_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=0)
            list_box.set_hexpand(True)
            list_box.set_valign(Gtk.Align.START)
            columns.append(list_box)

            for rank, item in enumerate(chunk, start=(1 if col_idx == 0 else half + 1)):
                if col_idx == 1 and list_box.get_first_child():
                    sep = Gtk.Separator(orientation=Gtk.Orientation.HORIZONTAL)
                    sep.add_css_class("store-rank-sep")
                    list_box.append(sep)
                list_box.append(self.create_ranked_row(item, rank))

        # Announcement / Ad Space at bottom of Main / Discover page
        if self.current_category in ("discover", "apps"):
            ann = self.core.get_announcement()
            if ann:
                self.browser_box.append(self.create_announcement_banner(ann))

    def create_announcement_banner(self, ann: Dict[str, Any]) -> Gtk.Widget:
        card = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=16)
        card.add_css_class("announcement-card")

        vbox = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=4)
        vbox.set_hexpand(True)
        vbox.set_valign(Gtk.Align.CENTER)
        card.append(vbox)

        title_lbl = Gtk.Label(label=ann.get("title", _("Publish your App")))
        title_lbl.add_css_class("heading")
        title_lbl.set_halign(Gtk.Align.START)
        vbox.append(title_lbl)

        desc_lbl = Gtk.Label(label=ann.get("description", ""))
        desc_lbl.add_css_class("dim-label")
        desc_lbl.add_css_class("caption")
        desc_lbl.set_halign(Gtk.Align.START)
        desc_lbl.set_wrap(True)
        vbox.append(desc_lbl)

        btn = Gtk.Button(label=ann.get("action_label", _("Publish")))
        btn.add_css_class("suggested-action")
        btn.add_css_class("pill-action")
        btn.set_valign(Gtk.Align.CENTER)
        url = ann.get("action_url", "https://github.com/Inled-Pulsar-OS/store/issues/new/choose")
        btn.connect("clicked", lambda b: Gio.AppInfo.launch_default_for_uri(url, None))
        card.append(btn)

        return card

    def render_search_results(self, query: str):
        self.clear_container(self.browser_box)

        header_lbl = Gtk.Label(label=_("Results for “{query}”").format(query=query))
        header_lbl.add_css_class("store-section-title")
        header_lbl.set_halign(Gtk.Align.START)
        self.browser_box.append(header_lbl)

        results = self.core.search(query)
        if not results:
            status = Adw.StatusPage()
            status.set_icon_name("system-search-symbolic")
            status.set_title(_("No results found"))
            status.set_description(_("No packages found matching “{query}”.").format(query=query))
            self.browser_box.append(status)
            return

        list_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=0)
        list_box.set_valign(Gtk.Align.START)
        self.browser_box.append(list_box)

        for rank, item in enumerate(results, start=1):
            if list_box.get_first_child():
                sep = Gtk.Separator(orientation=Gtk.Orientation.HORIZONTAL)
                sep.add_css_class("store-rank-sep")
                list_box.append(sep)
            list_box.append(self.create_ranked_row(item, rank))

    def create_ranked_row(self, item: Dict[str, Any], rank: int) -> Gtk.Widget:
        """English: A Mac App Store style ranked row: number, icon, name and
        summary on the left, GET pill button on the right.
        Español: Una fila numerada estilo Mac App Store: número, icono, nombre y
        resumen a la izquierda, botón píldora Obtener a la derecha."""
        item_id = item.get("id", "")
        row_btn = Gtk.Button()
        row_btn.add_css_class("store-rank-row")
        row_btn.set_has_frame(False)
        row_btn.set_halign(Gtk.Align.FILL)

        hbox = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=10)
        row_btn.set_child(hbox)

        rank_lbl = Gtk.Label(label=str(rank))
        rank_lbl.add_css_class("store-rank-number")
        rank_lbl.set_valign(Gtk.Align.CENTER)
        hbox.append(rank_lbl)

        icon_widget = self.get_item_icon_widget(item, size=44)
        icon_widget.set_valign(Gtk.Align.CENTER)
        hbox.append(icon_widget)

        vbox = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=1)
        vbox.set_hexpand(True)
        vbox.set_valign(Gtk.Align.CENTER)
        hbox.append(vbox)

        name_lbl = Gtk.Label(label=item.get("name", _("Unnamed")))
        name_lbl.add_css_class("store-rank-name")
        name_lbl.set_halign(Gtk.Align.START)
        name_lbl.set_ellipsize(3)
        vbox.append(name_lbl)

        sub_text = item.get("summary") or item.get("description", "")
        sub_lbl = Gtk.Label(label=sub_text)
        sub_lbl.add_css_class("store-rank-sub")
        sub_lbl.set_halign(Gtk.Align.START)
        sub_lbl.set_ellipsize(3)
        vbox.append(sub_lbl)

        if item_id in self.active_operations:
            spinner = Gtk.Spinner(spinning=True)
            spinner.set_size_request(20, 20)
            spinner.set_valign(Gtk.Align.CENTER)
            hbox.append(spinner)
        else:
            is_inst = self.core.is_installed(item)
            action_btn = Gtk.Button()
            action_btn.add_css_class("pill-action")
            action_btn.set_valign(Gtk.Align.CENTER)
            if is_inst:
                action_btn.set_label(_("Installed"))
                action_btn.add_css_class("store-installed")
                action_btn.set_sensitive(False)
            else:
                # TRANSLATORS: button that downloads and installs an app, like "Get" in an app store
                action_btn.set_label(_("GET"))
                action_btn.add_css_class("store-get")
                action_btn.connect("clicked", lambda b, it=item: self.perform_action(it, "install"))
            hbox.append(action_btn)

        row_btn.connect("clicked", lambda b, it=item: self.open_details(it))
        return row_btn

    def create_item_tile(self, item: Dict[str, Any]) -> Gtk.Widget:
        item_id = item.get("id", "")
        button = Gtk.Button()
        button.add_css_class("store-tile")
        button.set_valign(Gtk.Align.START)
        button.set_vexpand(False)

        card_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=14)
        button.set_child(card_box)

        # Icon or Letter Avatar
        icon_widget = self.get_item_icon_widget(item, size=48)
        icon_widget.set_valign(Gtk.Align.CENTER)
        card_box.append(icon_widget)

        # Details VBox (Spacious Multi-Level Layout)
        vbox = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=5)
        vbox.set_hexpand(True)
        vbox.set_valign(Gtk.Align.CENTER)
        card_box.append(vbox)

        # Level 1: App Title
        title_lbl = Gtk.Label(label=item.get("name", _("Unnamed")))
        title_lbl.add_css_class("heading")
        title_lbl.set_halign(Gtk.Align.START)
        title_lbl.set_ellipsize(3)
        vbox.append(title_lbl)

        # Level 2: Summary Description
        summary_text = item.get("summary") or item.get("description", "")
        summary_lbl = Gtk.Label(label=summary_text)
        summary_lbl.set_halign(Gtk.Align.START)
        summary_lbl.set_wrap(True)
        summary_lbl.set_lines(2)
        summary_lbl.set_ellipsize(3)
        summary_lbl.add_css_class("dim-label")
        summary_lbl.add_css_class("caption")
        vbox.append(summary_lbl)

        # Level 3: Metadata Badges (Category/Format + Security Score)
        meta_row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=6)
        vbox.append(meta_row)

        itype = item.get("type", "app").replace("_", " ").upper()
        type_badge = Gtk.Label(label=itype)
        type_badge.add_css_class("tag-badge")
        meta_row.append(type_badge)

        sec_score = item.get("security_report", {}).get("score")
        if sec_score:
            score_badge = Gtk.Label(label=f"{sec_score}/100")
            score_badge.add_css_class("score-badge")
            meta_row.append(score_badge)

        # Action Pill Button / Live Spinner
        if item_id in self.active_operations:
            spin_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=6)
            spin_box.set_valign(Gtk.Align.CENTER)
            spinner = Gtk.Spinner(spinning=True)
            spinner.set_size_request(20, 20)
            spin_box.append(spinner)
            card_box.append(spin_box)
        else:
            is_inst = self.core.is_installed(item)
            action_btn = Gtk.Button()
            action_btn.add_css_class("pill-action")
            action_btn.set_valign(Gtk.Align.CENTER)

            if is_inst:
                action_btn.set_label(_("Installed"))
                action_btn.add_css_class("flat")
                action_btn.set_sensitive(False)
            else:
                # TRANSLATORS: button that downloads and installs an app, like "Get" in an app store
                action_btn.set_label(_("GET"))
                action_btn.add_css_class("suggested-action")
                action_btn.connect("clicked", lambda b, it=item: self.perform_action(it, "install"))

            card_box.append(action_btn)

        button.connect("clicked", lambda b, it=item: self.open_details(it))
        return button

    def open_details(self, item: Dict[str, Any]):
        self.current_item = item
        item_id = item.get("id", "")
        self.clear_container(self.detail_box)
        self.btn_back.set_visible(True)
        self.content_stack.set_visible_child_name("details")

        # ===== Hero header (Mac App Store style): icon, name, tagline, GET =====
        top_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=18)
        top_box.add_css_class("detail-hero")
        self.detail_box.append(top_box)

        icon_widget = self.get_item_icon_widget(item, size=96)
        icon_widget.set_valign(Gtk.Align.CENTER)
        top_box.append(icon_widget)

        meta_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=5)
        meta_box.set_hexpand(True)
        meta_box.set_valign(Gtk.Align.CENTER)
        top_box.append(meta_box)

        name_lbl = Gtk.Label(label=item.get("name", _("Unnamed")))
        name_lbl.add_css_class("detail-title")
        name_lbl.set_halign(Gtk.Align.START)
        name_lbl.set_wrap(True)
        meta_box.append(name_lbl)

        sub_text = item.get("summary") or item.get("description", "")
        sub_lbl = Gtk.Label(label=sub_text)
        sub_lbl.add_css_class("detail-subtitle")
        sub_lbl.set_halign(Gtk.Align.START)
        sub_lbl.set_wrap(True)
        sub_lbl.set_ellipsize(3)
        meta_box.append(sub_lbl)

        # Action Buttons / Live Spinner in Details (right-aligned pill)
        act_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=4)
        act_box.set_valign(Gtk.Align.CENTER)
        act_box.set_halign(Gtk.Align.END)
        top_box.append(act_box)

        if item_id in self.active_operations:
            spin_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)
            spinner = Gtk.Spinner(spinning=True)
            spinner.set_size_request(24, 24)
            spin_box.append(spinner)
            op_lbl = Gtk.Label(label=self._progress_label(self.active_operations[item_id]))
            op_lbl.add_css_class("dim-label")
            spin_box.append(op_lbl)
            act_box.append(spin_box)
        else:
            is_inst = self.core.is_installed(item)
            if not is_inst:
                # TRANSLATORS: button that downloads and installs an app, like "Get" in an app store
                btn_install = Gtk.Button(label=_("GET"))
                btn_install.add_css_class("store-get")
                btn_install.add_css_class("pill-action")
                btn_install.set_halign(Gtk.Align.END)
                btn_install.connect("clicked", lambda b: self.perform_action(item, "install"))
                act_box.append(btn_install)
            else:
                btn_uninstall = Gtk.Button(label=_("Uninstall"))
                btn_uninstall.add_css_class("destructive-action")
                btn_uninstall.add_css_class("pill-action")
                btn_uninstall.set_halign(Gtk.Align.END)
                btn_uninstall.connect("clicked", lambda b: self.perform_action(item, "uninstall"))
                act_box.append(btn_uninstall)

                btn_update = Gtk.Button(label=_("Reinstall"))
                btn_update.add_css_class("pill-action")
                btn_update.add_css_class("store-installed")
                btn_update.set_halign(Gtk.Align.END)
                btn_update.connect("clicked", lambda b: self.perform_action(item, "update"))
                act_box.append(btn_update)

        # ===== Editions (Debian / Arch / Flatpak) selector =====
        editions = self.core.get_editions(item)
        best = self.core.best_edition(item)
        if editions:
            best_key = best["key"] if best else editions[0]["key"]
            if self._selected_edition.get(item_id) not in [e["key"] for e in editions]:
                self._selected_edition[item_id] = best_key

            editions_group = Adw.PreferencesGroup()
            editions_group.set_title(_("Editions"))
            self.detail_box.append(editions_group)

            edition_rows: List[Gtk.CheckButton] = []
            edition_key_to_widget: Dict[str, Gtk.CheckButton] = {}
            installed_edition = self.core.get_installed_edition(item) if self.core.is_installed(item) else None
            active_edition = self._selected_edition.get(item_id) if item_id in self.active_operations else None

            for ed in editions:
                if ed["key"] == installed_edition:
                    ver = self.core.get_installed_version(item)
                    ver_str = f"v{ver}" if ver else ""
                else:
                    ver_str = f"v{item.get('version', '1.0')}"
                parts = [ver_str, ed.get("desc", "")]
                if ed["key"] == installed_edition:
                    parts.append(_("Installed"))
                elif not installed_edition and ed["key"] == best_key:
                    parts.append(_("Recommended for your system"))
                row = Adw.ActionRow(title=ed["label"], subtitle=" • ".join(p for p in parts if p))

                if ed["key"] == "flatpak":
                    prefix_icon = Gtk.Image.new_from_icon_name("application-x-addon-symbolic")
                elif ed["key"] == "arch":
                    prefix_icon = Gtk.Image.new_from_icon_name("package-x-generic-symbolic")
                else:
                    prefix_icon = Gtk.Image.new_from_icon_name("package-x-generic-symbolic")
                prefix_icon.set_pixel_size(20)
                row.add_prefix(prefix_icon)

                check = Gtk.CheckButton()
                check.set_active(ed["key"] == self._selected_edition.get(item_id, best_key))
                check.set_valign(Gtk.Align.CENTER)
                check.set_sensitive(False)
                edition_rows.append(check)
                edition_key_to_widget[ed["key"]] = check

                suffix_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)
                suffix_box.set_valign(Gtk.Align.CENTER)
                suffix_box.append(check)

                if ed["key"] == active_edition:
                    spinner = Gtk.Spinner(spinning=True)
                    spinner.set_size_request(20, 20)
                    suffix_box.append(spinner)
                elif ed["key"] == installed_edition:
                    inst_btn = Gtk.Button(label=_("Installed"))
                    inst_btn.add_css_class("store-installed")
                    inst_btn.add_css_class("pill-action")
                    inst_btn.set_sensitive(False)
                    suffix_box.append(inst_btn)
                else:
                    inst_btn = Gtk.Button(label=_("Install"))
                    inst_btn.add_css_class("suggested-action")
                    inst_btn.add_css_class("pill-action")
                    inst_btn.connect("clicked", lambda _b, it=item, key=ed["key"]: self._install_edition_by_key(item_id, key, edition_key_to_widget, it))
                    suffix_box.append(inst_btn)

                row.add_suffix(suffix_box)
                row.connect("activated", lambda _, e=ed: self._select_edition(item_id, e["key"], edition_key_to_widget))
                editions_group.add(row)

        # ===== Info bar: horizontal metadata columns over a thin rule =====
        sec = item.get("security_report") or {}
        infobar = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=0)
        infobar.add_css_class("detail-infobar")
        infobar.set_homogeneous(True)
        self.detail_box.append(infobar)

        def _info_col(value: str, label: str):
            col = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=2)
            col.set_halign(Gtk.Align.CENTER)
            col.set_valign(Gtk.Align.CENTER)
            v = Gtk.Label(label=value)
            v.add_css_class("detail-info-value")
            v.set_ellipsize(3)
            col.append(v)
            l = Gtk.Label(label=label.upper())
            l.add_css_class("detail-info-label")
            col.append(l)
            infobar.append(col)

        _info_col(f"v{self.core.get_installed_version(item) or item.get('version', '1.0')}", _("Version"))
        _info_col(str(item.get("type", "-")).replace("_", " ").upper(), _("Format"))
        _info_col(str(item.get("author", _("Community"))), _("Developer"))
        if sec.get("score"):
            _info_col(f"{sec.get('score')}/100", _("Security"))

        # Overview Section (plain text, MAS style, no card box)
        desc_title = Gtk.Label(label=_("About"))
        desc_title.add_css_class("detail-section-title")
        desc_title.set_halign(Gtk.Align.START)
        self.detail_box.append(desc_title)

        desc_text = item.get("description", item.get("summary", ""))
        desc_lbl = Gtk.Label(label=desc_text)
        desc_lbl.add_css_class("detail-body")
        desc_lbl.set_wrap(True)
        desc_lbl.set_halign(Gtk.Align.START)
        desc_lbl.set_xalign(0)
        self.detail_box.append(desc_lbl)

        # Security Audit Group
        sec = item.get("security_report")
        if sec:
            sec_group = Adw.PreferencesGroup()
            sec_group.set_title(_("Security Audit"))
            self.detail_box.append(sec_group)

            score_row = Adw.ActionRow(title=_("Audit Score"))
            score_lbl = Gtk.Label(label=f"{sec.get('score', 90)}/100 ({sec.get('status', 'PASSED')})")
            score_lbl.add_css_class("score-badge")
            score_row.add_suffix(score_lbl)
            sec_group.add(score_row)

            if sec.get("audited_by"):
                aud_row = Adw.ActionRow(title=_("Audited By"))
                aud_lbl = Gtk.Label(label=sec.get("audited_by"))
                aud_lbl.add_css_class("dim-label")
                aud_row.add_suffix(aud_lbl)
                sec_group.add(aud_row)

            if sec.get("summary"):
                sum_row = Adw.ActionRow()
                sum_lbl = Gtk.Label(label=sec.get("summary"))
                sum_lbl.set_wrap(True)
                sum_lbl.set_halign(Gtk.Align.START)
                sum_lbl.set_margin_top(10)
                sum_lbl.set_margin_bottom(10)
                sum_lbl.set_margin_start(12)
                sum_lbl.set_margin_end(12)
                sum_row.set_child(sum_lbl)
                sec_group.add(sum_row)

        # Package Files & Destination Group
        files_group = Adw.PreferencesGroup()
        # TRANSLATORS: group title, Pango markup: keep "&amp;" for an ampersand
        files_group.set_title(_("Package Files &amp; Destination"))
        self.detail_box.append(files_group)

        pkg_files = self.get_package_files(item)
        for f in pkg_files:
            file_row = Adw.ActionRow(title=f["path"], subtitle=f["desc"])
            img = Gtk.Image.new_from_icon_name(f.get("icon", "text-x-generic-symbolic"))
            img.set_pixel_size(20)
            file_row.add_prefix(img)
            files_group.add(file_row)

        # Documentation Preview Group
        raw_content = item.get("raw_content") or item.get("skill_md")
        readme_url = item.get("readme_url")

        if raw_content or readme_url:
            doc_group = Adw.PreferencesGroup()
            doc_group.set_title(_("Documentation & Preview"))
            self.detail_box.append(doc_group)

            doc_row = Adw.ActionRow()
            doc_scroll = Gtk.ScrolledWindow()
            doc_scroll.set_min_content_height(140)
            doc_scroll.set_max_content_height(280)
            doc_scroll.set_hexpand(True)
            doc_scroll.set_vexpand(False)

            text_view = Gtk.TextView()
            text_view.set_editable(False)
            text_view.set_cursor_visible(False)
            text_view.set_wrap_mode(Gtk.WrapMode.WORD_CHAR)
            text_view.set_monospace(True)
            text_view.add_css_class("doc-preview-box")

            text_buffer = text_view.get_buffer()

            if raw_content:
                text_buffer.set_text(raw_content)
            elif readme_url:
                text_buffer.set_text(_("Loading README documentation from repository…"))
                def _fetch_readme(url=readme_url, buf=text_buffer):
                    try:
                        req = urllib.request.Request(url, headers={"User-Agent": "PulsarStore/1.0"})
                        with urllib.request.urlopen(req, timeout=5) as resp:
                            if resp.status == 200:
                                content = resp.read().decode("utf-8")
                                GLib.idle_add(buf.set_text, content)
                    except Exception as e:
                        GLib.idle_add(buf.set_text, _("Could not load README from {url}: {error}").format(url=url, error=e))
                threading.Thread(target=_fetch_readme, daemon=True).start()

            doc_scroll.set_child(text_view)
            doc_row.set_child(doc_scroll)
            doc_group.add(doc_row)

        # Package Details Group
        info_group = Adw.PreferencesGroup()
        info_group.set_title(_("Package Details"))
        self.detail_box.append(info_group)

        info_data = [
            (_("Package ID"), item.get("id", "-")),
            (_("Format"), item.get("type", "-").replace("_", " ").upper()),
            (_("Version"), str(item.get("version", "1.0"))),
            (_("Developer"), item.get("author", _("Community"))),
        ]

        for title, value in info_data:
            row = Adw.ActionRow(title=title)
            val_lbl = Gtk.Label(label=value)
            val_lbl.add_css_class("dim-label")
            row.add_suffix(val_lbl)
            info_group.add(row)

    def _select_edition(self, item_id: str, key: str, edition_key_to_widget: Dict[str, Gtk.CheckButton]):
        """English: Marks an edition as selected for an item and updates the
        radio widgets. / Español: Marca una edición como seleccionada y actualiza
        los widgets de radio."""
        self._selected_edition[item_id] = key
        for k, chk in edition_key_to_widget.items():
            chk.set_active(k == key)

    def _install_edition_by_key(self, item_id: str, key: str, edition_key_to_widget: Dict[str, Gtk.CheckButton], item: Dict[str, Any]):
        """English: Installs a specific edition of the given item.
        Español: Instala una edición concreta del ítem."""
        if item_id in self.active_operations:
            self.show_toast(_("Installation already in progress."))
            return
        self._select_edition(item_id, key, edition_key_to_widget)
        self.perform_action(item, "install")

    def get_package_files(self, item: Dict[str, Any]) -> List[Dict[str, str]]:
        item_id = item.get("id", "")
        item_type = item.get("type", "")
        if item_type == "sayri_skill":
            return [
                {"path": f"~/.local/share/sayri/skills/{item_id}/SKILL.md", "desc": _("Skill system prompt, persona & tool definitions"), "icon": "text-x-generic-symbolic"},
                {"path": f"~/.local/share/sayri/skills/{item_id}/metadata.json", "desc": _("Security audit parameters & manifest"), "icon": "document-properties-symbolic"},
            ]
        elif item_type == "sayri_plugin":
            return [
                {"path": f"~/.local/share/sayri/plugins/{item_id}/manifest.json", "desc": _("Plugin sandbox manifest & OTP pairing configuration"), "icon": "document-properties-symbolic"},
                {"path": f"~/.local/share/sayri/plugins/{item_id}/gateway.py", "desc": _("Bridge service executable script"), "icon": "system-run-symbolic"},
                {"path": f"~/.local/share/sayri/plugins/{item_id}/README.md", "desc": _("Setup guide and token instructions"), "icon": "text-x-generic-symbolic"},
            ]
        elif item_type == "gnome_extension":
            uuid = item.get("metadata", {}).get("uuid", item_id)
            return [
                {"path": f"~/.local/share/gnome-shell/extensions/{uuid}/metadata.json", "desc": _("GNOME Shell UUID metadata definition"), "icon": "document-properties-symbolic"},
                {"path": f"~/.local/share/gnome-shell/extensions/{uuid}/extension.js", "desc": _("GNOME JavaScript (GJS) extension code"), "icon": "application-x-executable-symbolic"},
                {"path": f"~/.local/share/gnome-shell/extensions/{uuid}/stylesheet.css", "desc": _("Extension visual stylesheet"), "icon": "image-x-generic-symbolic"},
                {"path": f"~/.local/share/gnome-shell/extensions/{uuid}/schemas/", "desc": _("GSettings configuration schemas"), "icon": "folder-symbolic"},
            ]
        elif item_type == "flatpak":
            return [
                {"path": f"/var/lib/flatpak/app/{item_id}/", "desc": _("Sandboxed OSTree runtime &amp; application binaries"), "icon": "package-x-generic-symbolic"},
                {"path": f"/var/lib/flatpak/exports/share/applications/{item_id}.desktop", "desc": _("Desktop launch entry"), "icon": "preferences-desktop-display-symbolic"},
                {"path": f"/var/lib/flatpak/exports/share/icons/hicolor/128x128/apps/{item_id}.png", "desc": _("High-resolution desktop icon"), "icon": "image-x-generic-symbolic"},
            ]
        else:
            return [
                {"path": f"/usr/bin/{item_id}", "desc": _("Application executable binary"), "icon": "system-run-symbolic"},
                {"path": f"/usr/share/applications/{item_id}.desktop", "desc": _("Desktop integration entry"), "icon": "preferences-desktop-display-symbolic"},
            ]

    def render_updates_view(self):
        header_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=12)
        lbl = Gtk.Label(label=_("Updates"))
        lbl.add_css_class("title-2")
        lbl.set_halign(Gtk.Align.START)
        lbl.set_hexpand(True)
        header_box.append(lbl)

        btn_update_all = Gtk.Button(label=_("Update All"))
        btn_update_all.add_css_class("suggested-action")
        btn_update_all.add_css_class("pill-action")
        btn_update_all.set_sensitive(False if self.active_operations else True)
        btn_update_all.connect("clicked", self.on_update_all_clicked)
        header_box.append(btn_update_all)

        self.browser_box.append(header_box)

        updates = self.core.check_updates()
        if not updates:
            btn_update_all.set_sensitive(False)
            status = Adw.StatusPage()
            status.set_icon_name("emblem-ok-symbolic")
            status.set_title(_("Up to Date"))
            status.set_description(_("All packages, extensions, and AI plugins are up to date."))
            self.browser_box.append(status)
            return

        group = Adw.PreferencesGroup()
        self.browser_box.append(group)

        for update_info in updates:
            item = update_info["item"]
            row = Adw.ActionRow(
                title=item.get("name", _("Unknown")),
                subtitle=f"v{update_info['current_version']} -> v{update_info['available_version']}"
            )
            icon_widget = self.get_item_icon_widget(item, size=24)
            row.add_prefix(icon_widget)

            if item.get("id", "") in self.active_operations:
                spin_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=6)
                spinner = Gtk.Spinner(spinning=True)
                spinner.set_size_request(20, 20)
                spin_box.append(spinner)
                op_lbl = Gtk.Label(label=_("Updating…"))
                op_lbl.add_css_class("dim-label")
                spin_box.append(op_lbl)
                spin_box.set_valign(Gtk.Align.CENTER)
                row.add_suffix(spin_box)
            else:
                btn = Gtk.Button(label=_("Update"))
                btn.add_css_class("suggested-action")
                btn.add_css_class("pill-action")
                btn.set_valign(Gtk.Align.CENTER)
                btn.connect("clicked", lambda b, it=item: self.perform_action(it, "update"))
                row.add_suffix(btn)

            group.add(row)

    def perform_action(self, item: Dict[str, Any], action: str):
        item_id = item.get("id", "")
        if item_id in self.active_operations:
            self.show_toast(_("Operation already in progress for this item."))
            return

        # Install always shows the package page with a live progress bar and errors
        if action == "install":
            self.run_install_with_progress(item)
            return

        self.active_operations[item_id] = action
        item_name = item.get("name", item_id)
        self.show_toast(self._progress_label(action, item_name))

        # Re-render immediately to show spinner
        if self.current_item and self.current_item.get("id") == item_id:
            self.open_details(item)
        else:
            self.render_current_view()

        def _worker():
            success = False
            if action == "uninstall":
                success = self.core.uninstall(item)
            elif action == "update":
                success = self.core.update_item(item)

            GLib.idle_add(self._after_action, item, action, success)

        threading.Thread(target=_worker, daemon=True).start()

    def _after_action(self, item: Dict[str, Any], action: str, success: bool):
        item_id = item.get("id", "")
        self.active_operations.pop(item_id, None)
        item_name = item.get("name", item_id)

        if success:
            self.show_toast(_("{name} completed.").format(name=item_name))
            self.show_success_dialog(item, action)
        else:
            self.show_toast(self._failure_label(action, item_name))

        if self.current_item and self.current_item.get("id") == item_id:
            self.open_details(item)
        else:
            self.render_current_view()

    def on_update_all_clicked(self, _btn):
        if self.active_operations:
            return
        updates = self.core.check_updates()
        if not updates:
            return

        self.show_toast(_("Updating all components…"))

        def _worker():
            for update_info in updates:
                it = update_info["item"]
                iid = it.get("id", "")
                self.active_operations[iid] = "update"
                GLib.idle_add(self.render_current_view)
                self.core.update_item(it)
                self.active_operations.pop(iid, None)
            GLib.idle_add(self._after_update_all)

        threading.Thread(target=_worker, daemon=True).start()

    def _after_update_all(self):
        self.show_toast(_("All updates applied."))
        self.render_current_view()

    def install_package_by_id(self, package_id: str):
        """Install a package by its ID (called from URL handler)."""
        if not package_id:
            return

        item = next((i for i in self.core.items if i.get("id") == package_id), None)
        if item:
            self.run_install_with_progress(item)
        else:
            self.show_error_dialog(
                _("Package “{id}” not found").format(id=package_id),
                _("The requested package is not present in the Pulsar Store catalog."),
            )

    def queue_install(self, package_id: str):
        """Queue a pulsar://install request, waiting for the catalog if needed."""
        if not package_id:
            return
        self._pending_install_id = package_id
        if getattr(self, "_catalog_ready", False):
            self._process_pending_install()
        else:
            self.show_toast(_("Loading store catalog…"))
            threading.Thread(target=self._wait_catalog_then_install, daemon=True).start()

    def _wait_catalog_then_install(self):
        deadline = time.time() + 30
        while time.time() < deadline and not getattr(self, "_catalog_ready", False):
            time.sleep(0.25)
        GLib.idle_add(self._process_pending_install)

    def _process_pending_install(self):
        if not getattr(self, "_pending_install_id", None):
            return
        pkg_id = self._pending_install_id
        self._pending_install_id = None
        self.install_package_by_id(pkg_id)

    def run_install_with_progress(self, item: Dict[str, Any]):
        """Install a package showing the detail page, a live progress bar and errors."""
        item_id = item.get("id", "")
        item_name = item.get("name", item_id)
        if item_id in self.active_operations:
            self.show_toast(_("Installation already in progress."))
            return
        self.active_operations[item_id] = "install"

        chosen = self._selected_edition.get(item_id)
        if chosen not in ("arch", "debian", "flatpak"):
            best = self.core.best_edition(item)
            chosen = best["key"] if best else None
        self._selected_edition[item_id] = chosen or ""

        # Open the dedicated package page for context
        self.open_details(item)

        dialog = Adw.MessageDialog(transient_for=self, heading=_("Installing {name}").format(name=item_name))
        dialog.add_response("close", _("Close"))
        dialog.set_close_response("close")
        dialog.set_default_response("close")
        dialog.set_modal(True)

        content = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=10)
        content.set_margin_top(6)
        content.set_margin_bottom(6)
        content.set_margin_start(8)
        content.set_margin_end(8)

        edition_tag = f" • {chosen.upper()}" if chosen else ""
        meta_lbl = Gtk.Label(label=f"{item_id}{edition_tag}")
        meta_lbl.set_halign(Gtk.Align.START)
        meta_lbl.add_css_class("dim-label")
        content.append(meta_lbl)

        pbar = Gtk.ProgressBar()
        pbar.set_pulse_step(0.12)
        content.append(pbar)

        status_lbl = Gtk.Label(label=_("Connecting to Pulsar Store…"))
        status_lbl.set_halign(Gtk.Align.START)
        status_lbl.set_wrap(True)
        content.append(status_lbl)

        err_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        err_box.set_visible(False)
        content.append(err_box)

        sw = Gtk.ScrolledWindow()
        sw.set_min_content_height(90)
        sw.set_max_content_height(180)
        err_box.append(sw)

        err_view = Gtk.TextView()
        err_view.set_editable(False)
        err_view.set_cursor_visible(False)
        err_view.set_wrap_mode(Gtk.WrapMode.WORD_CHAR)
        err_view.set_monospace(True)
        sw.set_child(err_view)

        btn_copy = Gtk.Button(label=_("Copy Error"))
        btn_copy.set_halign(Gtk.Align.END)
        btn_copy.set_visible(False)
        err_box.append(btn_copy)

        dialog.set_extra_child(content)
        dialog.present()

        def _pulse():
            if dialog.is_visible():
                pbar.pulse()
                return True
            return False

        GLib.timeout_add(120, _pulse)

        def _copy(_btn):
            buf = err_view.get_buffer()
            text = buf.get_text(buf.get_start_iter(), buf.get_end_iter(), False)
            self._copy_text(text)
            btn_copy.set_label(_("Copied!"))

        btn_copy.connect("clicked", _copy)

        ctx = {
            "dialog": dialog,
            "pbar": pbar,
            "status_lbl": status_lbl,
            "err_box": err_box,
            "err_view": err_view,
            "btn_copy": btn_copy,
            "item": item,
            "edition": chosen,
        }

        def _worker():
            try:
                GLib.idle_add(lambda st=status_lbl: st.set_label(_("Downloading & configuring package files…")))
                success = self.core.install(item, edition=chosen)
                GLib.idle_add(lambda: self._progress_install_done(ctx, success, None))
            except Exception as exc:
                GLib.idle_add(lambda: self._progress_install_done(ctx, False, exc))

        threading.Thread(target=_worker, daemon=True).start()

    def _progress_install_done(self, ctx: Dict[str, Any], success: bool, exc: Optional[Exception]):
        item = ctx["item"]
        item_id = item.get("id", "")
        item_name = item.get("name", item_id)
        dialog = ctx["dialog"]
        pbar = ctx["pbar"]
        status_lbl = ctx["status_lbl"]
        self.active_operations.pop(item_id, None)

        if success:
            pbar.set_fraction(1.0)
            status_lbl.set_label(_("Done."))
            dialog.close()
            self.open_details(item)
            GLib.idle_add(self.render_current_view)
            self.show_success_dialog(item, "install")
            return

        err_text = (
            str(exc) if exc is not None else (
                _("Pulsar Store could not install “{name}”.").format(name=item_name)
                if getattr(self.core, "last_error", None) else
                _("Pulsar Store could not install “{name}”. "
                  "Check that Flatpak, the package manager and dependencies are available.").format(name=item_name)
            )
        )
        if exc is None and getattr(self.core, "last_error", None):
            err_text += "\n\n" + self.core.last_error
        pbar.set_fraction(1.0)
        status_lbl.set_markup("<span foreground='#ef4444'>%s</span>" % GLib.markup_escape_text(_("Installation failed.")))
        ctx["err_box"].set_visible(True)
        ctx["btn_copy"].set_visible(True)
        ctx["err_view"].get_buffer().set_text(err_text)
        self.open_details(item)

    def show_error_dialog(self, title: str, message: str):
        dialog = Adw.MessageDialog(
            transient_for=self,
            heading=title,
            body=message,
        )
        dialog.add_response("ok", _("OK"))
        dialog.set_default_response("ok")
        dialog.present()

    def _copy_text(self, text: str):
        copied = False
        try:
            display = Gdk.Display.get_default()
            if display:
                display.get_clipboard().set(text)
                copied = True
        except Exception:
            pass
        if not copied:
            for tool in (["wl-copy"], ["xclip", "-selection", "clipboard"], ["xsel", "--clipboard", "--input"]):
                try:
                    subprocess.run(tool, input=text, text=True, check=True)
                    copied = True
                    break
                except Exception:
                    continue


class PulsarStoreApp(Adw.Application):
    def __init__(self):
        super().__init__(
            application_id="es.inled.PulsarStore",
            flags=Gio.ApplicationFlags.HANDLES_COMMAND_LINE
        )
        self.connect("command-line", self.on_command_line)

    def on_command_line(self, app, command_line):
        args = command_line.get_arguments() or []

        win = self.props.active_window
        if not win:
            win = PulsarStoreWindow(self)
        win.present()

        for arg in args:
            if arg.startswith("pulsar://install/"):
                package_id = arg.replace("pulsar://install/", "").strip()
                if package_id:
                    win.queue_install(package_id)
                break

        return 0

    def do_activate(self):
        win = self.props.active_window
        if not win:
            win = PulsarStoreWindow(self)
        win.present()


def main():
    app = PulsarStoreApp()
    return app.run(sys.argv)


if __name__ == "__main__":
    sys.exit(main())
