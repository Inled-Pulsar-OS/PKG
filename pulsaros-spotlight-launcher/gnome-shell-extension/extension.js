/* Pulsar OS - Spotlight launcher: thin entry point.
 *
 * GNOME Shell caches extension.js for the whole session. Everything lives in
 * spotlight.js, imported with a cache-busting query on every enable, so a
 * change to the recenter/adoption logic only needs disable/enable rather than
 * a full logout.
 */
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';

import { Extension } from 'resource:///org/gnome/shell/extensions/extension.js';

export default class PulsarosSpotlightLoader extends Extension {
    async enable() {
        console.log(`[SpotlightLauncher] loader enable path=${this.path}`);
        let mod = null;
        try {
            const uri = Gio.File.new_for_path(
                GLib.build_filenamev([this.path, 'spotlight.js'])).get_uri();
            mod = await import(`${uri}?v=${Date.now()}`);
        } catch (e) {
            console.error(`[SpotlightLauncher] spotlight.js could not be loaded: ${e}`);
            return;
        }

        try {
            this._impl = mod.crea(this);
            this._impl.enable();
        } catch (e) {
            console.error(`[SpotlightLauncher] enable() failed: ${e}`);
            this._impl = null;
        }
    }

    disable() {
        try {
            this._impl?.disable();
        } catch (e) {
            console.error(`[SpotlightLauncher] disable() failed: ${e}`);
        }
        this._impl = null;
    }
}
