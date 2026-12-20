import Adw from 'gi://Adw';
import Gio from 'gi://Gio';
import Gtk from 'gi://Gtk';

import {ExtensionPreferences, gettext as _} from 'resource:///org/gnome/Shell/Extensions/js/extensions/prefs.js';

export default class PulsarIdleGuardPreferences extends ExtensionPreferences {
    fillPreferencesWindow(window) {
        const settings = this.getSettings();

        const page = new Adw.PreferencesPage({
            title: _('Idle Guard'),
            icon_name: 'preferences-system-power-symbolic',
        });

        const group = new Adw.PreferencesGroup({
            title: _('Keep the screen awake while it changes'),
            description: _('Pulsar OS suspends the machine when it is idle. This guard holds ' +
                'an idle + suspend inhibitor only while the display is actively ' +
                'changing (video, animation, remote desktop, games), then releases ' +
                'it so the machine can sleep again when the screen goes static.'),
        });
        page.add(group);

        const activeRow = new Adw.SwitchRow({
            title: _('Enable the activity guard'),
            subtitle: _('Turn off to restore plain GNOME idle behaviour'),
        });
        settings.bind('active', activeRow, 'active', Gio.SettingsBindFlags.DEFAULT);
        group.add(activeRow);

        const fpsRow = new Adw.SpinRow({
            title: _('Activity threshold'),
            subtitle: _('Painted frames per second that count as “the screen is changing”'),
            adjustment: new Gtk.Adjustment({
                lower: 1,
                upper: 30,
                step_increment: 1,
                page_increment: 5,
            }),
        });
        settings.bind('minimum-fps', fpsRow, 'value', Gio.SettingsBindFlags.DEFAULT);
        group.add(fpsRow);

        const graceRow = new Adw.SpinRow({
            title: _('Grace period'),
            subtitle: _('Seconds the guard keeps inhibiting after the last change'),
            adjustment: new Gtk.Adjustment({
                lower: 0,
                upper: 120,
                step_increment: 1,
                page_increment: 5,
            }),
        });
        settings.bind('grace-seconds', graceRow, 'value', Gio.SettingsBindFlags.DEFAULT);
        group.add(graceRow);

        const debugRow = new Adw.SwitchRow({
            title: _('Debug logging'),
            subtitle: _('Log the frame rate and inhibitor transitions to the journal'),
        });
        settings.bind('debug', debugRow, 'active', Gio.SettingsBindFlags.DEFAULT);
        group.add(debugRow);

        window.add(page);
    }
}
