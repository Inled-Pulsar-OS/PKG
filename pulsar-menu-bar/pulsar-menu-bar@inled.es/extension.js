/* Pulsar OS - menu bar status icons: thin entry point.
 *
 * GNOME Shell caches this file for the whole session, so everything lives in
 * bar.js, imported with a cache-busting query on every enable: editing bar.js
 * only needs a disable/enable, never a logout.
 */
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';

import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';

/* Compact bar: height of the whole top bar and the gap between its buttons.
 * Same keys pulsaros-ui-tweaks uses (panel-size, panel-button-padding-size), so
 * a value set there is honoured, but this works with that extension off: the
 * bar must not depend on it. 0 = leave it to the theme. */
const TWEAKS_SCHEMA = 'org.gnome.shell.extensions.pulsaros-ui-tweaks';
const DEFAULT_BAR_HEIGHT = 28;
const DEFAULT_BUTTON_PADDING = 9;

function readTweak(key, fallback) {
    try {
        const src = Gio.SettingsSchemaSource.get_default();
        if (!src?.lookup(TWEAKS_SCHEMA, true))
            return fallback;
        const v = new Gio.Settings({schema_id: TWEAKS_SCHEMA}).get_int(key);
        return v > 0 ? v : fallback;
    } catch (e) {
        return fallback;
    }
}

export default class PulsarBarIconsExtension extends Extension {
    _compactBar() {
        try {
            const h = readTweak('panel-size', DEFAULT_BAR_HEIGHT);
            const pad = Math.max(0, readTweak('panel-button-padding-size', DEFAULT_BUTTON_PADDING + 1) - 1);
            Main.panel.set_height(h);
            Main.panel.add_style_class_name('pulsar-compact-bar');
            Main.panel.add_style_class_name(`pulsar-compact-pad-${Math.min(pad, 12)}`);
            this._compactPad = Math.min(pad, 12);
        } catch (e) {
            console.error(`pulsar-bar: compact bar failed: ${e}`);
        }
    }

    _restoreBar() {
        try {
            Main.panel.set_height(-1);
            Main.panel.remove_style_class_name('pulsar-compact-bar');
            if (this._compactPad !== undefined)
                Main.panel.remove_style_class_name(`pulsar-compact-pad-${this._compactPad}`);
        } catch (e) {}
    }

    async enable() {
        this._compactBar();
        let mod = null;
        try {
            const uri = Gio.File.new_for_path(
                GLib.build_filenamev([this.path, 'bar.js'])).get_uri();
            mod = await import(`${uri}?v=${Date.now()}`);
        } catch (e) {
            console.error(`pulsar-bar: bar.js could not be loaded: ${e}`);
            return;
        }

        try {
            this._bar = mod.crea(this);
            this._bar.enable();
        } catch (e) {
            console.error(`pulsar-bar: enable() failed: ${e}`);
            this._bar = null;
        }
    }

    disable() {
        this._restoreBar();
        try {
            this._bar?.disable();
        } catch (e) {
            console.error(`pulsar-bar: disable() failed: ${e}`);
        }
        this._bar = null;
    }
}
