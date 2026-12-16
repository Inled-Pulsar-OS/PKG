#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
MacOS - a small GTK4 / Libadwaita front-end for reims-vgpu.

reims-vgpu gives x86-64 macOS guests in QEMU accelerated graphics on the host's
Vulkan driver. This window wraps its reims-ctl tool: one view lists the VMs and
creates new ones; the diagnosis runs by itself and only shows up when something
fails, with its output kept in the settings.
"""

import re
import sys

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")
from gi.repository import Adw, Gio, GLib, Gtk  # noqa: E402

import reims_backend as backend  # noqa: E402
import macvm_common as common  # noqa: E402
from macvm_common import t  # noqa: E402

APP_ID = "es.pulsaros.MacVM"

NAME_RE = re.compile(r"^[A-Za-z0-9_.-]+$")


class MacVmApplication(Adw.Application):
    def __init__(self):
        super().__init__(application_id=APP_ID, flags=Gio.ApplicationFlags.DEFAULT_FLAGS)

    def do_activate(self):
        window = self.props.active_window
        if window is None:
            window = MacVmWindow(self)
        window.present()


def _graphics_subtitle():
    if backend.graphics_default() == "reims-vgpu":
        return t("reims-vgpu on the host's Vulkan driver, accelerated")
    return t(
        "QEMU's VMware SVGA: no acceleration on this computer, whose QEMU "
        "does not carry reims-vgpu's GPU device"
    )


def _svga():
    """True when the display is QEMU's VMware SVGA, which macOS has no driver for."""
    return backend.graphics_default() == "vmware-svga"


def _resolution_subtitle():
    if _svga():
        return t(
            "macOS decides it: with no driver for VMware SVGA the guest keeps "
            "the size it boots with"
        )
    return t("the size the window opens at; the guest follows the window")


def _mode_subtitle():
    subtitle = t(
        "borderless fills the whole screen, with no title bar or borders "
        "(Ctrl+Alt+F leaves it)"
    )
    if _svga():
        subtitle += " " + t(
            "the guest keeps its own size, so fullscreen scales the picture and "
            "may leave black bars"
        )
    return subtitle


class MacVmWindow(Adw.ApplicationWindow):
    def __init__(self, app):
        super().__init__(application=app, title=t("MacOS"))
        self.set_default_size(900, 680)
        self.ctl = backend.ctl_path()
        self.vms = []
        self.vm_rows = []
        self.host = backend.host_defaults()
        self.doctor_status = None
        self.doctor_lines = []
        self.doctor_failures = 0
        self.doctor_running = False
        self._doctor_listeners = []

        common.install_css()
        self._build_ui()

        self.refresh_vms()
        if self.ctl:
            GLib.idle_add(self._startup_doctor)
            GLib.timeout_add_seconds(2, self._startup_engine_check)

    # ------------------------------------------------------------------ UI
    def _build_ui(self):
        self.toasts = Adw.ToastOverlay()
        toolbar = Adw.ToolbarView()
        header = Adw.HeaderBar()
        header.set_title_widget(Adw.WindowTitle(title=t("MacOS")))

        self.settings_button = Gtk.Button.new_from_icon_name("preferences-system-symbolic")
        self.settings_button.set_tooltip_text(t("Settings"))
        self.settings_button.connect("clicked", self.open_settings)
        header.pack_end(self.settings_button)

        self.new_button = Gtk.Button.new_from_icon_name("list-add-symbolic")
        self.new_button.set_tooltip_text(t("New VM"))
        self.new_button.add_css_class("suggested-action")
        self.new_button.connect("clicked", self.new_vm)
        header.pack_end(self.new_button)

        self.banner = self._build_banner()
        self.engine_banner = self._build_engine_banner()

        self.stack = Gtk.Stack()
        self.stack.set_transition_type(Gtk.StackTransitionType.CROSSFADE)
        self.stack.add_named(self._build_empty_page(), "empty")
        self.stack.add_named(self._build_list_page(), "list")
        self.stack.set_visible_child_name("empty")

        content = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
        content.append(self.banner)
        content.append(self.engine_banner)
        content.append(self.stack)

        toolbar.add_top_bar(header)
        toolbar.set_content(content)
        self.toasts.set_child(toolbar)
        self.set_content(self.toasts)
        self._sync_buttons()

    def _build_banner(self):
        revealer = Gtk.Revealer()
        revealer.set_transition_type(Gtk.RevealerTransitionType.SLIDE_DOWN)
        bar = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=12)
        bar.add_css_class("card")
        bar.add_css_class("macvm-banner")
        bar.set_margin_top(8)
        bar.set_margin_start(12)
        bar.set_margin_end(12)
        icon = Gtk.Image.new_from_icon_name("dialog-warning-symbolic")
        bar.append(icon)
        label = Gtk.Label(label=t("The diagnosis found problems"), xalign=0, wrap=True)
        label.set_hexpand(True)
        bar.append(label)
        details = Gtk.Button(label=t("See details"))
        details.set_valign(Gtk.Align.CENTER)
        details.connect("clicked", self.open_settings)
        bar.append(details)
        revealer.set_child(Adw.Clamp(child=bar, maximum_size=760))
        revealer.set_reveal_child(False)
        return revealer

    def _build_engine_banner(self):
        revealer = Gtk.Revealer()
        revealer.set_transition_type(Gtk.RevealerTransitionType.SLIDE_DOWN)
        bar = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=12)
        bar.add_css_class("card")
        bar.add_css_class("macvm-banner")
        bar.set_margin_top(8)
        bar.set_margin_start(12)
        bar.set_margin_end(12)
        bar.append(Gtk.Image.new_from_icon_name("software-update-available-symbolic"))
        texts = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=2)
        texts.set_hexpand(True)
        self.engine_title = Gtk.Label(label=t("A newer reims engine is available"), xalign=0, wrap=True)
        self.engine_title.add_css_class("heading")
        self.engine_detail = Gtk.Label(
            label=t("The engine in use is out of date compared with the official reims-vgpu repository."),
            xalign=0,
            wrap=True,
        )
        self.engine_detail.add_css_class("dim-label")
        texts.append(self.engine_title)
        texts.append(self.engine_detail)
        bar.append(texts)
        self.engine_later = Gtk.Button(label=t("Later"))
        self.engine_later.set_valign(Gtk.Align.CENTER)
        self.engine_later.connect("clicked", lambda *_a: self.engine_banner.set_reveal_child(False))
        bar.append(self.engine_later)
        self.engine_button = Gtk.Button(label=t("Update engine"))
        self.engine_button.add_css_class("suggested-action")
        self.engine_button.set_valign(Gtk.Align.CENTER)
        self.engine_button.connect("clicked", self.update_engine)
        bar.append(self.engine_button)
        revealer.set_child(Adw.Clamp(child=bar, maximum_size=760))
        revealer.set_reveal_child(False)
        return revealer

    def _startup_engine_check(self):
        """Compare the engine in use with the official repository, off the UI thread."""

        def done(result):
            if isinstance(result, Exception):
                return
            _current, _latest, outdated = result
            if outdated:
                self.engine_banner.set_reveal_child(True)

        common.run_async(backend.engine_check, done)
        return False

    def update_engine(self, *_args):
        missing = backend.engine_update_tools_missing()
        if missing:
            self.toast(t("Updating needs git, cargo and patch (missing: %s)") % ", ".join(missing))
            return
        self.engine_button.set_sensitive(False)
        self.engine_later.set_sensitive(False)
        self.engine_title.set_label(t("Updating the engine…"))

        def progress(line):
            if line.startswith("==>"):
                GLib.idle_add(self.engine_detail.set_label, line[4:])

        def done(result):
            self.engine_button.set_sensitive(True)
            self.engine_later.set_sensitive(True)
            ok = not isinstance(result, Exception) and result[0] == 0
            if ok:
                self.engine_banner.set_reveal_child(False)
                self.toast(t("Engine updated. New VM starts use it."))
            else:
                self.engine_title.set_label(t("Engine update failed; the current engine was kept"))
                self.engine_detail.set_label(
                    (str(result) if isinstance(result, Exception) else result[1].strip().splitlines()[-1])[:200]
                )

        common.run_async(lambda: backend.update_engine(progress), done)

    def _build_empty_page(self):
        page = Adw.StatusPage(
            icon_name="computer-symbolic",
            title=t("No virtual machines yet"),
            description=t("Create a macOS virtual machine to get started."),
        )
        button = Gtk.Button(label=t("Create a virtual machine"))
        button.add_css_class("suggested-action")
        button.add_css_class("pill")
        button.set_halign(Gtk.Align.CENTER)
        button.connect("clicked", self.new_vm)
        page.set_child(button)
        self.empty_button = button
        return page

    def _build_list_page(self):
        page = Adw.PreferencesPage()
        self.vms_group = Adw.PreferencesGroup(
            title=t("Virtual machines"),
            description=t("started and configured through reims-ctl"),
        )
        refresh = Gtk.Button.new_from_icon_name("view-refresh-symbolic")
        refresh.add_css_class("flat")
        refresh.set_tooltip_text(t("Refresh"))
        refresh.set_valign(Gtk.Align.CENTER)
        refresh.connect("clicked", self.refresh_vms)
        self.vms_group.set_header_suffix(refresh)
        page.add(self.vms_group)
        return page

    def _sync_buttons(self):
        self.new_button.set_visible(bool(self.vms))
        self.new_button.set_sensitive(self.ctl is not None)
        self.empty_button.set_sensitive(self.ctl is not None)

    def toast(self, message):
        self.toasts.add_toast(Adw.Toast(title=message, timeout=4))

    def refresh_vms(self, *_args):
        try:
            self.vms = backend.list_vms()
        except Exception as error:  # noqa: BLE001
            self.vms = []
            self.toast(str(error))
        for row in self.vm_rows:
            self.vms_group.remove(row)
        self.vm_rows = []

        for vm in self.vms:
            row = self._vm_row(vm)
            self.vms_group.add(row)
            self.vm_rows.append(row)

        self.stack.set_visible_child_name("list" if self.vms else "empty")
        self._sync_buttons()

    def _vm_row(self, vm):
        running = vm.get("state") == "running"
        config = backend.read_vm_config(vm.get("dir"))
        parts = [common.human_state(vm.get("state", "stopped"))]
        if config.get("cpus"):
            parts.append("%d vCPU" % config["cpus"])
        if config.get("memory_gb"):
            parts.append(common.format_size(config["memory_gb"]))
        if config.get("resolution") and config.get("graphics") != "vmware-svga":
            parts.append(config["resolution"])
        parts.append(
            t("Borderless fullscreen")
            if config.get("borderless")
            else t("Normal window")
        )
        if config.get("graphics") == "vmware-svga":
            parts.append("VMware SVGA")

        row = Adw.ActionRow(title=vm.get("name", "?"), subtitle=" \u00b7 ".join(parts))

        toggle = Gtk.Button.new_from_icon_name(
            "media-playback-stop-symbolic" if running else "media-playback-start-symbolic"
        )
        toggle.add_css_class("flat")
        toggle.set_valign(Gtk.Align.CENTER)
        toggle.set_tooltip_text(t("Stop") if running else t("Start"))
        toggle.connect("clicked", lambda *_: self.toggle_vm(vm))
        row.add_suffix(toggle)

        settings = Gtk.Button.new_from_icon_name("preferences-system-symbolic")
        settings.add_css_class("flat")
        settings.set_valign(Gtk.Align.CENTER)
        settings.set_tooltip_text(t("Settings"))
        settings.connect("clicked", lambda *_: self.open_vm_settings(vm))
        row.add_suffix(settings)

        menu = Gtk.MenuButton()
        menu.set_icon_name("view-more-symbolic")
        menu.add_css_class("flat")
        menu.set_valign(Gtk.Align.CENTER)
        menu.set_tooltip_text(t("More"))
        menu.set_popover(self._vm_menu(vm, running))
        row.add_suffix(menu)
        return row

    def _vm_menu(self, vm, running):
        popover = Gtk.Popover()
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=2)
        box.set_margin_top(6)
        box.set_margin_bottom(6)
        box.set_margin_start(6)
        box.set_margin_end(6)
        popover.set_child(box)

        def item(label, callback):
            button = Gtk.Button(label=label)
            button.add_css_class("flat")
            button.set_halign(Gtk.Align.FILL)

            def clicked(*_args):
                popover.popdown()
                callback()

            button.connect("clicked", clicked)
            box.append(button)

        item(t("QEMU log"), lambda: self.show_logs(vm, serial=False))
        item(t("Serial console"), lambda: self.show_logs(vm, serial=True))
        item(t("QEMU command"), lambda: self.show_command(vm))
        item(t("Settings"), lambda: self.open_vm_settings(vm))
        if running:
            item(t("Power off now"), lambda: self.power_off(vm))
        item(t("Delete\u2026"), lambda: self.delete_vm(vm))
        return popover

    def toggle_vm(self, vm):
        if not self._require_ctl():
            return
        name = vm.get("name")
        if vm.get("state") == "running":
            self.stop_vm(vm)
            return
        self.toast(t("Starting %s\u2026") % name)

        def done(result):
            if isinstance(result, Exception):
                self.toast(str(result))
            else:
                self.toast(t("%s started") % name)
            self.refresh_vms()

        common.run_async(lambda: backend.start_vm(name), done)

    def stop_vm(self, vm):
        name = vm.get("name")
        self.toast(t("Stopping %s\u2026") % name)

        def done(result):
            if isinstance(result, Exception):
                self.toast(str(result))
            else:
                self.toast(t("%s stopped") % name)
            self.refresh_vms()

        common.run_async(lambda: backend.stop_vm(name), done)

    def power_off(self, vm):
        name = vm.get("name")

        def accept():
            def done(result):
                if isinstance(result, Exception):
                    self.toast(str(result))
                else:
                    self.toast(t("%s stopped") % name)
                self.refresh_vms()

            common.run_async(lambda: backend.stop_vm(name, force=True), done)

        common.confirm(
            self,
            t("Power off now?"),
            t(
                "The guest is powered off at once, as if the cable were pulled. Unsaved "
                "work in macOS is lost."
            ),
            t("Power off"),
            accept,
        )

    def delete_vm(self, vm):
        name = vm.get("name")

        def accept():
            def done(result):
                if isinstance(result, Exception):
                    self.toast(str(result))
                else:
                    self.toast(t("%s deleted") % name)
                self.refresh_vms()

            common.run_async(lambda: backend.delete_vm(name), done)

        common.confirm(
            self,
            t("Delete \u201c%s\u201d?") % name,
            t("Its disk and settings are deleted too. This cannot be undone."),
            t("Delete"),
            accept,
        )

    def show_logs(self, vm, serial=False):
        name = vm.get("name")
        title = t("Serial console") if serial else t("QEMU log")

        def done(result):
            if isinstance(result, Exception):
                self.toast(str(result))
            else:
                common.show_text_dialog(self, "%s \u2013 %s" % (name, title), result)

        common.run_async(lambda: backend.logs(name, serial=serial), done)

    def show_command(self, vm):
        name = vm.get("name")

        def done(result):
            if isinstance(result, Exception):
                self.toast(str(result))
            else:
                common.show_text_dialog(self, t("QEMU command"), result)

        common.run_async(lambda: backend.stdout_of("command", name), done)

    def open_vm_settings(self, vm):
        if not self._require_ctl():
            return
        VmSettingsDialog(self, vm.get("name"), vm.get("dir"))

    def new_vm(self, *_args):
        if not self._require_ctl():
            return
        NewVmDialog(self)

    def _require_ctl(self):
        self.ctl = backend.ctl_path()
        self._sync_buttons()
        if not self.ctl:
            self.toast(t("reims-ctl is not installed"))
            self.open_settings()
            return False
        return True

    # --------------------------------------------------------- diagnosis
    def open_settings(self, *_args):
        AppSettingsDialog(self)

    def add_doctor_listener(self, callback):
        if callback not in self._doctor_listeners:
            self._doctor_listeners.append(callback)

    def remove_doctor_listener(self, callback):
        if callback in self._doctor_listeners:
            self._doctor_listeners.remove(callback)

    def _notify_doctor(self):
        for callback in list(self._doctor_listeners):
            try:
                callback()
            except Exception:  # noqa: BLE001 - a closed dialog
                pass

    def _startup_doctor(self):
        self.run_doctor(silent=True)
        return False

    def run_doctor(self, silent=False):
        self.ctl = backend.ctl_path()
        if not self.ctl:
            if not silent:
                self.toast(t("reims-ctl is not installed"))
            return
        self.doctor_running = True
        self._notify_doctor()

        def done(result):
            self.doctor_running = False
            if isinstance(result, Exception):
                self._report_doctor(-1, str(result))
            else:
                self._report_doctor(*result)
            if not silent:
                self.toast(t("Diagnosis finished"))

        common.run_async(backend.doctor, done)

    def _report_doctor(self, status, output):
        lines = (output or "").splitlines()
        if backend.is_bundled():
            # This copy has no git checkout behind it: it comes from the package.
            lines = [
                "ok   checkout: " + t("bundled with the app (updated with Pulsar OS)")
                if line.startswith("FAIL checkout")
                else line
                for line in lines
            ]
        self.doctor_status = status
        self.doctor_lines = lines
        self.doctor_failures = sum(1 for line in lines if line.startswith("FAIL"))
        self.banner.set_reveal_child(self.doctor_failures > 0)
        self._notify_doctor()

    def doctor_summary(self):
        if self.doctor_running:
            return t("Running diagnosis\u2026")
        if self.doctor_status is None:
            return t("Diagnosis not run yet")
        if self.doctor_failures == 0 and self.doctor_status in (0, 1):
            return t("Everything is ready: this computer can run macOS VMs.")
        if self.doctor_failures == 1:
            return t("%d check failed.") % 1
        if self.doctor_failures > 1:
            return t("%d checks failed.") % self.doctor_failures
        return t("The diagnosis reported problems.")


class AppSettingsDialog:
    """The app's settings: the system diagnosis and what drives the VMs."""

    def __init__(self, window):
        self.window = window
        page = Adw.PreferencesPage()

        if not window.ctl:
            group = Adw.PreferencesGroup(
                title=t("The built-in reims-ctl is missing"),
                description=t(
                    "reims-ctl and reims-util come inside this package, so nothing is "
                    "downloaded at run time. If they do not appear, the installation is "
                    "incomplete: reinstall MacOS from Pulsar Store."
                ),
            )
            box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
            box.set_margin_top(8)
            box.set_margin_bottom(8)
            box.set_margin_start(12)
            box.set_margin_end(12)
            again = Gtk.Button(label=t("Search again"))
            again.add_css_class("suggested-action")
            again.set_halign(Gtk.Align.START)
            again.connect("clicked", self._search_again)
            box.append(again)
            group.add(box)
            page.add(group)

        diagnosis = Adw.PreferencesGroup(
            title=t("System diagnosis"),
            description=t(
                "Checks that this computer can run macOS with graphics acceleration: "
                "KVM, Vulkan, the GPU, udmabuf, QEMU and reims-util."
            ),
        )
        self.status_row = Adw.ActionRow(title=t("Status"), subtitle=t("Diagnosis not run yet"))
        self.status_icon = Gtk.Image.new_from_icon_name("dialog-question-symbolic")
        self.status_row.add_prefix(self.status_icon)
        self.run_button = Gtk.Button(label=t("Run diagnosis"))
        self.run_button.add_css_class("suggested-action")
        self.run_button.set_valign(Gtk.Align.CENTER)
        self.run_button.connect("clicked", lambda *_: self.window.run_doctor())
        self.status_row.add_suffix(self.run_button)
        diagnosis.add(self.status_row)
        page.add(diagnosis)

        self.output_group = Adw.PreferencesGroup(title=t("Output"))
        self.output_view = common.make_text_view()
        scroller = Gtk.ScrolledWindow()
        scroller.set_child(self.output_view)
        scroller.set_min_content_height(260)
        scroller.add_css_class("card")
        self.output_group.add(scroller)
        self.output_group.set_visible(False)
        page.add(self.output_group)

        engine = Adw.PreferencesGroup(title=t("Engine"))
        self.engine_row = Adw.ActionRow(title="reims-ctl", subtitle=window.ctl or "")
        engine.add(self.engine_row)
        engine.add(Adw.ActionRow(title=t("Graphics"), subtitle=_graphics_subtitle()))
        page.add(engine)

        self.dialog = Adw.PreferencesDialog()
        try:
            self.dialog.set_title(t("Settings"))
        except Exception:  # noqa: BLE001 - older libadwaita
            pass
        self.dialog.add(page)
        self.dialog.connect("closed", lambda *_: self._closed())
        window.add_doctor_listener(self.sync)
        self.sync()
        self.dialog.present(window)

    def _closed(self):
        self.window.remove_doctor_listener(self.sync)

    def _search_again(self, *_args):
        self.window.ctl = backend.ctl_path()
        self.window._sync_buttons()
        if self.window.ctl:
            self.window.toast(t("reims-ctl found"))
            self.engine_row.set_subtitle(self.window.ctl)
            self.window.run_doctor()

    def sync(self):
        if self.window.doctor_running:
            self.status_row.set_subtitle(t("Running diagnosis\u2026"))
            self.status_icon.set_from_icon_name("content-loading-symbolic")
            self.run_button.set_sensitive(False)
            self.run_button.set_label(t("Running diagnosis\u2026"))
        else:
            self.status_row.set_subtitle(self.window.doctor_summary())
            self.run_button.set_sensitive(True)
            self.run_button.set_label(t("Run diagnosis"))
            if self.window.doctor_status is None:
                icon = "dialog-question-symbolic"
            elif self.window.doctor_failures:
                icon = "dialog-warning-symbolic"
            else:
                icon = "emblem-ok-symbolic"
            self.status_icon.set_from_icon_name(icon)
        self.output_group.set_visible(bool(self.window.doctor_lines))
        self.engine_row.set_subtitle(self.window.ctl or "")
        self._fill_output()

    def _fill_output(self):
        buffer = self.output_view.get_buffer()
        buffer.set_text("")
        for line in self.window.doctor_lines:
            if line.startswith("FAIL"):
                tag = "fail"
            elif line.startswith("ok "):
                tag = "ok"
            else:
                tag = None
            end = buffer.get_end_iter()
            if tag:
                buffer.insert_with_tags_by_name(end, line, tag)
            else:
                buffer.insert(end, line)
            buffer.insert(buffer.get_end_iter(), "\n")


class NewVmDialog:
    """The form that creates a VM."""

    def __init__(self, window):
        self.window = window
        self.versions = list(backend.FALLBACK_VERSIONS)
        self.graphics = backend.graphics_default()

        self.stack = Gtk.Stack()
        self.stack.add_named(self._build_form(), "form")
        self.stack.add_named(self._build_progress(), "progress")
        self.stack.set_visible_child_name("form")

        header = Adw.HeaderBar()
        header.set_show_end_title_buttons(False)
        header.set_title_widget(Gtk.Label(label=t("New virtual machine")))
        cancel = Gtk.Button(label=t("Cancel"))
        cancel.connect("clicked", lambda *_: self.dialog.close())
        header.pack_start(cancel)

        toolbar = Adw.ToolbarView()
        toolbar.add_top_bar(header)
        toolbar.set_content(self.stack)

        self.dialog = Adw.Dialog()
        self.dialog.set_content_width(680)
        self.dialog.set_content_height(780)
        self.dialog.set_child(toolbar)
        self.dialog.present(window)
        self._load_versions()

    @staticmethod
    def _combo_row(title, subtitle, options):
        row = Adw.ComboRow(title=title, model=Gtk.StringList.new(options))
        if subtitle:
            row.set_subtitle(subtitle)
        return row

    @staticmethod
    def _spin_row(title, subtitle, value, lower, upper, step):
        adjustment = Gtk.Adjustment(
            value=value,
            lower=lower,
            upper=upper,
            step_increment=step,
            page_increment=step,
        )
        row = Adw.SpinRow(adjustment=adjustment, climb_rate=1, digits=0)
        row.set_title(title)
        if subtitle:
            row.set_subtitle(subtitle)
        return row

    def _build_form(self):
        host = self.window.host
        page = Adw.PreferencesPage()

        group = Adw.PreferencesGroup(
            title=t("macOS"),
            description=t("reims-ctl downloads the installer from Apple and installs it."),
        )
        self.version_row = self._combo_row(
            t("Version"),
            t("the macOS that reims-ctl downloads from Apple and installs"),
            [version["name"] for version in self.versions],
        )
        self.version_row.set_selected(0)
        group.add(self.version_row)

        self.offline_row = Adw.SwitchRow(
            title=t("Offline installer"),
            subtitle=t("one whole release (13 to 20 GB) that installs without a network"),
        )
        group.add(self.offline_row)

        self.name_row = Adw.EntryRow(title=t("Name"))
        self.name_row.set_tooltip_text(
            t("letters, digits, - _ and . ; empty names it after the macOS version")
        )
        try:
            self.name_row.set_show_apply_button(False)
        except Exception:  # noqa: BLE001
            pass
        group.add(self.name_row)
        page.add(group)

        resources = Adw.PreferencesGroup(title=t("Resources"))
        self.cpus_row = self._spin_row(
            t("CPU cores"), "%d" % host["host_cpus"], host["cpus"], 1, 32, 1
        )
        resources.add(self.cpus_row)
        self.memory_row = self._spin_row(
            t("Memory"),
            t("in GB; this host has %d GB") % host["host_memory_gb"],
            host["memory_gb"],
            1,
            max(4, host["host_memory_gb"]),
            1,
        )
        resources.add(self.memory_row)
        self.disk_row = self._spin_row(
            t("Disk size"), t("in GB; it only takes what the guest writes"), 128, 16, 2048, 16
        )
        resources.add(self.disk_row)
        page.add(resources)

        display = Adw.PreferencesGroup(title=t("Display"))
        graphics_row = Adw.ActionRow(title=t("Graphics"), subtitle=_graphics_subtitle())
        graphics_row.add_prefix(Gtk.Image.new_from_icon_name("video-display-symbolic"))
        display.add(graphics_row)
        self.resolution_row = self._combo_row(
            t("Resolution"), _resolution_subtitle(), list(backend.RESOLUTIONS)
        )
        self.resolution_row.set_selected(0)
        self.resolution_row.set_sensitive(not _svga())
        display.add(self.resolution_row)
        self.mode_row = self._combo_row(
            t("Window mode"),
            _mode_subtitle(),
            [t("Normal window"), t("Borderless fullscreen")],
        )
        self.mode_row.set_selected(0)
        display.add(self.mode_row)
        page.add(display)

        devices = Adw.PreferencesGroup(title=t("Devices"))
        self.audio_row = Adw.SwitchRow(
            title=t("Audio"), subtitle=t("Sound and microphone in the guest")
        )
        self.audio_row.set_active(True)
        devices.add(self.audio_row)
        self.network_row = Adw.SwitchRow(
            title=t("Network"), subtitle=t("user-mode networking (NAT)")
        )
        self.network_row.set_active(True)
        devices.add(self.network_row)
        self.start_row = Adw.SwitchRow(title=t("Start it once created"))
        self.start_row.set_active(True)
        devices.add(self.start_row)
        page.add(devices)

        footer = Adw.PreferencesGroup()
        footer_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL)
        footer_box.set_halign(Gtk.Align.CENTER)
        footer_box.set_margin_top(6)
        footer_box.set_margin_bottom(6)
        self.create_button = Gtk.Button(label=t("Create virtual machine"))
        self.create_button.add_css_class("suggested-action")
        self.create_button.add_css_class("pill")
        self.create_button.set_size_request(260, -1)
        self.create_button.connect("clicked", self.create_vm)
        footer_box.append(self.create_button)
        footer.add(footer_box)
        page.add(footer)
        return page

    def _build_progress(self):
        page = Adw.PreferencesPage()
        group = Adw.PreferencesGroup(title=t("Progress"))

        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        box.set_margin_top(8)
        box.set_margin_bottom(8)
        box.set_margin_start(12)
        box.set_margin_end(12)
        head = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)
        self.progress_spinner = Gtk.Spinner()
        head.append(self.progress_spinner)
        self.progress_label = Gtk.Label(xalign=0, wrap=True)
        self.progress_label.set_hexpand(True)
        head.append(self.progress_label)
        box.append(head)

        self.progress_view = common.make_text_view()
        scroller = Gtk.ScrolledWindow()
        scroller.set_child(self.progress_view)
        scroller.set_min_content_height(220)
        scroller.add_css_class("card")
        self.progress_expander = Gtk.Expander(label=t("Details"))
        self.progress_expander.set_child(scroller)
        self.progress_expander.set_expanded(True)
        box.append(self.progress_expander)

        self.back_button = Gtk.Button(label=t("Back"))
        self.back_button.set_halign(Gtk.Align.CENTER)
        self.back_button.set_margin_top(8)
        self.back_button.connect("clicked", self._back)
        box.append(self.back_button)

        group.add(box)
        page.add(group)
        return page

    def _back(self, *_args):
        self.stack.set_visible_child_name("form")

    def _load_versions(self):
        def done(result):
            if isinstance(result, Exception):
                return
            versions, note = result
            if not versions:
                return
            self.versions = versions
            self.version_row.set_model(
                Gtk.StringList.new([version["name"] for version in versions])
            )
            self.version_row.set_selected(0)

        common.run_async(backend.versions, done)

    def _selected_version(self):
        index = self.version_row.get_selected()
        if 0 <= index < len(self.versions):
            return self.versions[index]
        return self.versions[0]

    def create_vm(self, *_args):
        version = self._selected_version()
        name = self.name_row.get_text().strip() or version["slug"]
        if not name:
            self.window.toast(t("Name is required."))
            return
        if not NAME_RE.match(name):
            self.window.toast(t("The name can only hold letters, digits, - _ and ."))
            return
        if any(vm.get("name") == name for vm in self.window.vms):
            self.window.toast(t("A VM with that name already exists."))
            return

        resolution = backend.RESOLUTIONS[max(0, self.resolution_row.get_selected())]
        command = backend.create_command(
            name=name,
            version=version["slug"],
            cpus=int(self.cpus_row.get_value()),
            memory_gb=int(self.memory_row.get_value()),
            disk_gb=int(self.disk_row.get_value()),
            resolution=resolution,
            borderless=self.mode_row.get_selected() == 1,
            audio=self.audio_row.get_active(),
            network=self.network_row.get_active(),
            offline=self.offline_row.get_active(),
            start=self.start_row.get_active(),
            graphics=self.graphics,
        )

        self.stack.set_visible_child_name("progress")
        self.progress_spinner.start()
        self.progress_label.set_text(t("Creating %s\u2026") % name)
        self.progress_label.set_tooltip_text(
            t("The installer is downloaded from Apple: this can take a while.")
        )
        self.back_button.set_visible(False)
        common.set_text(self.progress_view, "")

        def line(text):
            common.append_line(self.progress_view, text)

        def done(status, output):
            self.progress_spinner.stop()
            if status == 0:
                self.window.toast(t("VM created"))
                self.dialog.close()
                self.window.refresh_vms()
                return
            self.progress_label.set_text(t("reims-ctl failed"))
            self.window.toast(t("reims-ctl failed"))
            if not output.strip():
                common.append_line(self.progress_view, "reims-ctl exited with %s" % status)
            self.back_button.set_visible(True)

        common.run_stream(command, line, done)


class VmSettingsDialog:
    """Edits the settings `reims-ctl set` understands for one VM."""

    def __init__(self, window, name, directory):
        self.window = window
        self.name = name
        host = backend.host_defaults()
        config = backend.read_vm_config(directory)

        cpus = config.get("cpus") or host["cpus"]
        memory = config.get("memory_gb") or host["memory_gb"]
        resolution = config.get("resolution") or "1920x1080"
        audio = config.get("audio")
        audio = True if audio is None else bool(audio)
        network = config.get("network")
        network = True if network is None else bool(network)

        page = Adw.PreferencesPage()

        resources = Adw.PreferencesGroup(title=t("Resources"))
        self.cpus_row = NewVmDialog._spin_row(
            t("CPU cores"), "%d" % host["host_cpus"], int(cpus), 1, 32, 1
        )
        resources.add(self.cpus_row)
        self.memory_row = NewVmDialog._spin_row(
            t("Memory"),
            t("in GB; this host has %d GB") % host["host_memory_gb"],
            int(memory),
            1,
            max(4, host["host_memory_gb"]),
            1,
        )
        resources.add(self.memory_row)
        page.add(resources)

        resolutions = list(backend.RESOLUTIONS)
        if resolution not in resolutions:
            resolutions.insert(0, resolution)
        svga = (config.get("graphics") or backend.graphics_default()) == "vmware-svga"
        display = Adw.PreferencesGroup(title=t("Display"))
        self.resolution_row = NewVmDialog._combo_row(
            t("Resolution"), _resolution_subtitle(), resolutions
        )
        self.resolution_row.set_selected(resolutions.index(resolution))
        self.resolution_row.set_sensitive(not svga)
        display.add(self.resolution_row)
        self.mode_row = NewVmDialog._combo_row(
            t("Window mode"),
            _mode_subtitle(),
            [t("Normal window"), t("Borderless fullscreen")],
        )
        self.mode_row.set_selected(1 if config.get("borderless") else 0)
        display.add(self.mode_row)
        page.add(display)

        devices = Adw.PreferencesGroup(title=t("Devices"))
        self.audio_row = Adw.SwitchRow(
            title=t("Audio"), subtitle=t("Sound and microphone in the guest")
        )
        self.audio_row.set_active(audio)
        devices.add(self.audio_row)
        self.network_row = Adw.SwitchRow(
            title=t("Network"), subtitle=t("user-mode networking (NAT)")
        )
        self.network_row.set_active(network)
        devices.add(self.network_row)
        page.add(devices)

        page.add(
            Adw.PreferencesGroup(description=t("Saved. They apply at the next start."))
        )

        self._resolutions = resolutions

        header = Adw.HeaderBar()
        header.set_show_end_title_buttons(False)
        title = Gtk.Label(label=t("Settings of %s") % name)
        title.add_css_class("title")
        header.set_title_widget(title)
        cancel = Gtk.Button(label=t("Cancel"))
        cancel.connect("clicked", lambda *_: self.dialog.close())
        header.pack_start(cancel)
        save = Gtk.Button(label=t("Save"))
        save.add_css_class("suggested-action")
        save.connect("clicked", lambda *_: self.save())
        header.pack_end(save)

        toolbar = Adw.ToolbarView()
        toolbar.add_top_bar(header)
        toolbar.set_content(page)

        self.dialog = Adw.Dialog()
        self.dialog.set_content_width(640)
        self.dialog.set_content_height(680)
        self.dialog.set_child(toolbar)
        self.dialog.present(window)

    def save(self):
        resolution = self._resolutions[max(0, self.resolution_row.get_selected())]
        command = backend.set_command(
            name=self.name,
            cpus=int(self.cpus_row.get_value()),
            memory_gb=int(self.memory_row.get_value()),
            resolution=resolution,
            borderless=self.mode_row.get_selected() == 1,
            audio=self.audio_row.get_active(),
            network=self.network_row.get_active(),
        )

        def done(status, output):
            if status == 0:
                self.window.toast(t("Saved. They apply at the next start."))
                self.dialog.close()
                self.window.refresh_vms()
            else:
                self.window.toast(
                    output.strip().splitlines()[-1]
                    if output.strip()
                    else t("reims-ctl failed")
                )

        common.run_stream(command, lambda line: None, done)


def main():
    GLib.set_prgname("pulsar-macvm")
    GLib.set_application_name(t("MacOS"))
    try:
        Gtk.Window.set_default_icon_name("pulsar-macvm")
    except Exception:  # noqa: BLE001
        pass
    app = MacVmApplication()
    return app.run(sys.argv)


if __name__ == "__main__":
    sys.exit(main())
