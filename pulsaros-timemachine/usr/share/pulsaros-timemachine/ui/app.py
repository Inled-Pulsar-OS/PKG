#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Pulsar OS Time Machine: see, create, protect, restore and delete the system
snapshots that `pulsaros-snapshot` takes (btrfs). Nothing is copied anywhere:
a snapshot is instant and only costs the space of what changed afterwards."""

import datetime
import json
import os
import re
import shutil
import subprocess
import threading

import gi

gi.require_version('Gtk', '4.0')
gi.require_version('Adw', '1')
from gi.repository import Adw, GLib, Gtk  # noqa: E402

# PULSAR_TM_SNAP lets a test run swap pkexec for another way of becoming root.
SNAP = os.environ.get('PULSAR_TM_SNAP', 'pkexec /usr/bin/pulsaros-snapshot').split()
APP_ID = 'org.pulsaros.TimeMachine'
MIGRATED = '/var/lib/pulsaros-timemachine/migrated-v2'

REASONS = {
    'pacman': 'Before a system update',
    'apt': 'Before a system update',
    'manual': 'Created by hand',
    'promote': 'Before a restore',
}


ES = {'Create snapshot now': 'Crear snapshot ahora', 'Back to how the system was before an update. Your files in /home are never touched.': 'Vuelve a cómo estaba el sistema antes de una actualización. Tus archivos de /home no se tocan nunca.', 'Space': 'Espacio', 'System disk': 'Disco del sistema', 'Automatic snapshots before updates': 'Snapshots automáticos antes de actualizar', 'Limits': 'Límites', 'Snapshots': 'Snapshots', '{free} free of {total}': '{free} libres de {total}', 'Could not read the snapshots': 'No se pudieron leer los snapshots', 'No permission': 'Sin permisos', 'No snapshots yet': 'Aún no hay snapshots', 'One is created automatically before the next update.': 'Se crea uno automáticamente antes de la próxima actualización.', 'In use': 'En uso', 'Keep (never deleted automatically)': 'Conservar (no se borra solo)', 'Restore': 'Restaurar', 'Delete': 'Eliminar', 'Before a system update': 'Antes de actualizar el sistema', 'Created by hand': 'Creado a mano', 'Before a restore': 'Estado anterior a una restauración', 'Snapshot': 'Snapshot', 'Snapshot created': 'Snapshot creado', 'Snapshot deleted': 'Snapshot eliminado', 'Restarting…': 'Reiniciando…', 'Could not: {err}': 'No se pudo: {err}', 'error': 'error', 'Cancel': 'Cancelar', 'Delete this snapshot?': '¿Eliminar este snapshot?', 'The snapshot of {date} is deleted and the space it used is freed. This cannot be undone.': 'Se borra el snapshot del {date} y se libera el espacio que ocupaba. No se puede deshacer.', 'Restore this snapshot?': '¿Restaurar este snapshot?', 'The system goes back to how it was on {date} and the computer restarts. The current state is kept as a snapshot, and your files in /home do not change.': 'El sistema volverá a cómo estaba el {date} y se reiniciará el equipo. El estado actual se guarda como snapshot, y tus archivos de /home no cambian.', 'Restore and restart': 'Restaurar y reiniciar', 'Time Machine has changed': 'Time Machine ha cambiado', 'It no longer makes restic backups: they took too long and used too much. Now it manages the system snapshots, which are instant and take almost no space. From here you can see them, create one, keep it, restore it or delete it.\n\nThe previous scheduled backup has been turned off. The copies you already had on your external disk, NAS or cloud have not been touched: you can still open them with restic.': 'Ya no hace copias de seguridad con restic: tardaban mucho y consumían demasiado. Ahora gestiona los snapshots del sistema, que son instantáneos y casi no ocupan espacio. Desde aquí puedes verlos, crear uno, conservarlo, restaurarlo o eliminarlo.\n\nSe ha desactivado la copia programada anterior. Las copias que ya tenías en tu disco externo, NAS o nube no se han tocado: puedes seguir abriéndolas con restic.', 'Got it': 'Entendido', 'Keeps the last {keep}, at most {days} days old, and leaves at least {gb} GB free': 'Se conservan los últimos {keep}, de como mucho {days} días, y se dejan libres al menos {gb} GB'}


def _lang():
    for name in GLib.get_language_names():
        if name.startswith('es'):
            return 'es'
        if name.startswith('en') or name == 'C':
            return 'en'
    return 'en'


LANG = _lang()


def _(text):
    """English is the language of the code (and the fallback); Spanish is the table above."""
    return ES.get(text, text) if LANG == 'es' else text


NOTICE = ("It no longer makes restic backups: they took too long and used too much. Now it manages the system snapshots, "
          "which are instant and take almost no space. From here you can see them, create one, keep it, restore it or delete it."
          "\n\nThe previous scheduled backup has been turned off. The copies you already had on your external disk, NAS or "
          "cloud have not been touched: you can still open them with restic.")


def run(args, timeout=600):
    """Runs pulsaros-snapshot as root; returns (ok, stdout, stderr)."""
    try:
        p = subprocess.run(SNAP + args, capture_output=True, text=True, timeout=timeout)
        return p.returncode == 0, p.stdout, p.stderr.strip()
    except Exception as e:  # noqa: BLE001
        return False, '', str(e)


def when(iso):
    try:
        d = datetime.datetime.fromisoformat(iso)
        return d.strftime('%d/%m/%Y  %H:%M')
    except Exception:  # noqa: BLE001
        return iso


def gb(n):
    return f'{n / 2**30:.0f} GB'


class Window(Adw.ApplicationWindow):
    def __init__(self, app):
        super().__init__(application=app, title='Time Machine', default_width=720, default_height=720)
        self.busy = False

        self.toasts = Adw.ToastOverlay()
        view = Adw.ToolbarView()
        header = Adw.HeaderBar()
        self.create_btn = Gtk.Button(label=_('Create snapshot now'))
        self.create_btn.add_css_class('suggested-action')
        self.create_btn.connect('clicked', lambda *_: self.create())
        header.pack_start(self.create_btn)
        view.add_top_bar(header)

        page = Adw.PreferencesPage()
        view.set_content(page)
        self.toasts.set_child(view)
        self.set_content(self.toasts)

        hero = Adw.PreferencesGroup()
        hero_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6)
        icon = Gtk.Image.new_from_icon_name('pulsaros-timemachine')
        icon.set_pixel_size(96)
        hero_box.append(icon)
        title = Gtk.Label(label='Time Machine')
        title.add_css_class('title-1')
        hero_box.append(title)
        sub = Gtk.Label(label=_('Back to how the system was before an update. Your files in /home are never touched.'))
        sub.set_wrap(True)
        sub.set_justify(Gtk.Justification.CENTER)
        sub.add_css_class('dim-label')
        hero_box.append(sub)
        hero.add(hero_box)
        page.add(hero)

        disk = Adw.PreferencesGroup(title=_('Space'))
        self.disk_row = Adw.ActionRow(title=_('System disk'))
        self.disk_bar = Gtk.LevelBar(min_value=0, max_value=1, valign=Gtk.Align.CENTER, width_request=200)
        self.disk_row.add_suffix(self.disk_bar)
        disk.add(self.disk_row)
        self.auto_row = Adw.SwitchRow(title=_('Automatic snapshots before updates'))
        self.auto_handler = self.auto_row.connect('notify::active', self.on_auto)
        disk.add(self.auto_row)
        self.policy_row = Adw.ActionRow(title=_('Limits'))
        self.policy_row.add_css_class('property')
        disk.add(self.policy_row)
        page.add(disk)

        self.group = Adw.PreferencesGroup(title='Snapshots')
        page.add(self.group)
        self.rows = []

        self.refresh()
        GLib.idle_add(self.maybe_notice)

    def maybe_notice(self):
        """Said once, to whoever had the old (restic) Time Machine: it is not the
        same program any more. The package leaves a marker when it upgrades."""
        seen = os.path.expanduser('~/.config/pulsaros-timemachine/seen-v2')
        if not os.path.exists(MIGRATED) or os.path.exists(seen):
            return False
        d = Adw.MessageDialog(
            transient_for=self, heading=_('Time Machine has changed'),
            body=_(NOTICE))
        d.add_response('ok', _('Got it'))
        d.set_default_response('ok')

        def done(*_):
            try:
                os.makedirs(os.path.dirname(seen), exist_ok=True)
                open(seen, 'w').close()
            except OSError:
                pass
        d.connect('response', done)
        d.present()
        return False

    # ---- data -----------------------------------------------------------
    def refresh(self):
        self.set_busy(True)
        threading.Thread(target=self._load, daemon=True).start()

    def _load(self):
        ok, out, err = run(['list', '--json'])
        snaps = json.loads(out) if ok and out.strip() else None
        ok2, status, _ = run(['status'])
        GLib.idle_add(self._show, snaps, err, status if ok2 else '')

    def _show(self, snaps, err, status):
        self.set_busy(False)
        du = shutil.disk_usage('/')
        self.disk_row.set_subtitle(_('{free} free of {total}').format(free=gb(du.free), total=gb(du.total)))
        self.disk_bar.set_value(1 - du.free / du.total)
        for line in status.splitlines():
            if line.startswith('automatic snapshots:'):
                on = line.split(':', 1)[1].split()[0] == 'yes'
                self.auto_row.handler_block(self.auto_handler)
                self.auto_row.set_active(on)
                self.auto_row.handler_unblock(self.auto_handler)
                m = re.search(r'keep (\d+), max (\d+) days, min (\d+) GB', line)
                if m:
                    self.policy_row.set_subtitle(_(
                        'Keeps the last {keep}, at most {days} days old, and leaves at least {gb} GB free'
                    ).format(keep=m.group(1), days=m.group(2), gb=m.group(3)))
        for r in self.rows:
            self.group.remove(r)
        self.rows = []
        if snaps is None:
            row = Adw.ActionRow(title=_('Could not read the snapshots'), subtitle=err or _('No permission'))
            self.group.add(row)
            self.rows.append(row)
            return
        if not snaps:
            row = Adw.ActionRow(
                title=_('No snapshots yet'),
                subtitle=_('One is created automatically before the next update.'))
            self.group.add(row)
            self.rows.append(row)
            return
        for s in snaps:
            self.rows.append(self.make_row(s))

    def make_row(self, s):
        row = Adw.ActionRow(title=when(s['date']), subtitle=_(REASONS.get(s['reason'], s['reason'] or 'Snapshot')))
        img = Gtk.Image.new_from_icon_name('pulsaros-timemachine')
        img.set_pixel_size(40)
        row.add_prefix(img)
        if s.get('booted'):
            tag = Gtk.Label(label=_('In use'))
            tag.add_css_class('accent')
            row.add_suffix(tag)
        pin = Gtk.ToggleButton(icon_name='view-pin-symbolic', valign=Gtk.Align.CENTER, active=bool(s['pinned']))
        pin.add_css_class('flat')
        pin.set_tooltip_text(_('Keep (never deleted automatically)'))
        pin.connect('toggled', lambda b, i=s['id']: self.action(['pin' if b.get_active() else 'unpin', i]))
        row.add_suffix(pin)
        restore = Gtk.Button(label=_('Restore'), valign=Gtk.Align.CENTER, sensitive=not s.get('booted'))
        restore.connect('clicked', lambda *_: self.confirm_restore(s))
        row.add_suffix(restore)
        delete = Gtk.Button(icon_name='user-trash-symbolic', valign=Gtk.Align.CENTER, sensitive=not s.get('booted'))
        delete.add_css_class('flat')
        delete.add_css_class('destructive-action')
        delete.set_tooltip_text(_('Delete'))
        delete.connect('clicked', lambda *_: self.confirm_delete(s))
        row.add_suffix(delete)
        self.group.add(row)
        return row

    # ---- actions --------------------------------------------------------
    def set_busy(self, busy):
        self.busy = busy
        self.create_btn.set_sensitive(not busy)

    def toast(self, text):
        self.toasts.add_toast(Adw.Toast(title=text))

    def action(self, args, done=None, ok_text=None):
        self.set_busy(True)

        def work():
            ok, _out, err = run(args)
            GLib.idle_add(finish, ok, err)

        def finish(ok, err):
            if ok:
                if ok_text:
                    self.toast(ok_text)
                if done:
                    done()
            else:
                self.toast(_('Could not: {err}').format(err=err or _('error')))
            self.refresh()

        threading.Thread(target=work, daemon=True).start()

    def create(self):
        self.action(['create', 'manual'], ok_text=_('Snapshot created'))

    def on_auto(self, row, _p):
        self.action(['enable' if row.get_active() else 'disable'])

    def ask(self, heading, body, label, destructive, cb):
        d = Adw.MessageDialog(transient_for=self, heading=heading, body=body)
        d.add_response('cancel', _('Cancel'))
        d.add_response('ok', label)
        d.set_response_appearance(
            'ok', Adw.ResponseAppearance.DESTRUCTIVE if destructive else Adw.ResponseAppearance.SUGGESTED)
        d.connect('response', lambda _d, r: cb() if r == 'ok' else None)
        d.present()

    def confirm_delete(self, s):
        self.ask(_('Delete this snapshot?'),
                 _('The snapshot of {date} is deleted and the space it used is freed. This cannot be undone.').format(date=when(s['date'])),
                 _('Delete'), True, lambda: self.action(['delete', s['id']], ok_text=_('Snapshot deleted')))

    def confirm_restore(self, s):
        self.ask(_('Restore this snapshot?'),
                 _('The system goes back to how it was on {date} and the computer restarts. The current state is kept as a snapshot, and your files in /home do not change.').format(date=when(s['date'])),
                 _('Restore and restart'), False,
                 lambda: self.action(['promote', s['id'], '--reboot'], ok_text=_('Restarting…')))


class App(Adw.Application):
    def __init__(self):
        super().__init__(application_id=APP_ID)

    def do_activate(self):
        win = self.props.active_window or Window(self)
        win.present()


def main():
    return App().run(None)
