/* Control Center controls as independent top-bar icons.
 *
 * The ids are the Control Center's own (sound, display, mic, dark, night,
 * focus); which ones are in the bar is the `bar-controls` list of the
 * liquidglass-widgets settings, the same place the widget placement lives. A
 * control is an icon plus a popup that holds the very same control the panel
 * has, so pinning one needs no change to the control itself.
 *
 * Each entry of CONTROLS says how to build the popup (`build(ctx)` fills the
 * menu and returns {sync(), dispose()}) and which icon to show now
 * (`icon()`); `sync()` is called when the state may have changed. */
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import St from 'gi://St';
import Clutter from 'gi://Clutter';

import {gettext as _} from 'resource:///org/gnome/shell/extensions/extension.js';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import * as PopupMenu from 'resource:///org/gnome/shell/ui/popupMenu.js';
import * as Slider from 'resource:///org/gnome/shell/ui/slider.js';
import * as Volume from 'resource:///org/gnome/shell/ui/status/volume.js';

export const SCHEMA = 'org.gnome.shell.extensions.liquidglass-widgets';
export const KEY = 'bar-controls';

export function openSettings() {
    try {
        const src = Gio.SettingsSchemaSource.get_default();
        const schema = src?.lookup(SCHEMA, true);
        if (schema?.has_key(KEY))
            return new Gio.Settings({settings_schema: schema});
    } catch (e) {
        console.warn(`[pulsar-bar] controls: no settings: ${e}`);
    }
    return null;
}

function gsettings(schema) {
    try {
        const src = Gio.SettingsSchemaSource.get_default();
        return src?.lookup(schema, true) ? new Gio.Settings({schema_id: schema}) : null;
    } catch (e) {
        return null;
    }
}

/* A slider row inside a popup, with the icon at its left. */
function sliderRow(iconName, onChange) {
    const item = new PopupMenu.PopupBaseMenuItem({activate: false});
    const icon = new St.Icon({icon_name: iconName, style_class: 'popup-menu-icon'});
    const slider = new Slider.Slider(0);
    slider.x_expand = true;
    slider.set_width(190);
    slider.connect('notify::value', () => onChange(slider.value));
    if (iconName.startsWith('audio-volume'))
        slider.connect('drag-end', () => {
            try {
                global.display.get_sound_player().play_from_theme(
                    'audio-volume-change', 'Volume changed', null);
            } catch (e) {}
        });
    item.add_child(icon);
    item.add_child(slider);
    return {item, icon, slider};
}

function mixerStream(kind) {
    const mixer = Volume.getMixerControl();
    return kind === 'input' ? mixer.get_default_source() : mixer.get_default_sink();
}

function audioControl(kind) {
    const input = kind === 'input';
    return {
        title: input ? _('Microphone') : _('Sound'),
        icon() {
            const s = mixerStream(kind);
            if (input)
                return (s?.is_muted || (s && s.volume <= 0)) ? 'microphone-disabled-symbolic' : 'microphone-sensitivity-high-symbolic';
            const v = s && !s.is_muted ? s.volume / Volume.getMixerControl().get_vol_max_norm() : 0;
            return v <= 0 ? 'audio-volume-muted-symbolic'
                : v < 0.34 ? 'audio-volume-low-symbolic'
                    : v < 0.67 ? 'audio-volume-medium-symbolic' : 'audio-volume-high-symbolic';
        },
        build(ctx) {
            const mixer = Volume.getMixerControl();
            let syncing = false;
            const row = sliderRow(input ? 'microphone-sensitivity-high-symbolic' : 'audio-volume-high-symbolic', v => {
                if (syncing)
                    return;
                const s = mixerStream(kind);
                if (!s)
                    return;
                s.volume = v * mixer.get_vol_max_norm();
                s.push_volume();
                if (s.is_muted && v > 0)
                    s.change_is_muted(false);
                ctx.refreshIcon();
            });
            ctx.menu.addMenuItem(row.item);
            const mute = new PopupMenu.PopupSwitchMenuItem(_('Mute'), false);
            mute.connect('toggled', (_i, state) => {
                if (syncing)
                    return;
                mixerStream(kind)?.change_is_muted(state);
                ctx.refreshIcon();
            });
            ctx.menu.addMenuItem(mute);
            const sync = () => {
                const s = mixerStream(kind);
                if (!s)
                    return;
                syncing = true;
                row.slider.value = Math.min(1, s.volume / mixer.get_vol_max_norm());
                mute.setToggleState(!!s.is_muted);
                syncing = false;
            };
            const ids = [
                mixer.connect(input ? 'default-source-changed' : 'default-sink-changed', () => {
                    sync();
                    ctx.refreshIcon();
                }),
                mixer.connect('stream-changed', () => {
                    sync();
                    ctx.refreshIcon();
                }),
            ];
            sync();
            return {sync, dispose: () => ids.forEach(i => mixer.disconnect(i))};
        },
    };
}

function displayControl() {
    const BUS = 'org.gnome.SettingsDaemon.Power';
    const PATH = '/org/gnome/SettingsDaemon/Power';
    const IFACE = 'org.gnome.SettingsDaemon.Power.Screen';
    return {
        title: _('Display'),
        icon: () => 'display-brightness-symbolic',
        build(ctx) {
            let proxy = null;
            let syncing = false;
            const row = sliderRow('display-brightness-symbolic', v => {
                if (syncing || !proxy)
                    return;
                proxy.call('org.freedesktop.DBus.Properties.Set',
                    new GLib.Variant('(ssv)', [IFACE, 'Brightness', new GLib.Variant('i', Math.round(v * 100))]),
                    Gio.DBusCallFlags.NONE, -1, null, null);
            });
            ctx.menu.addMenuItem(row.item);
            const sync = () => {
                const v = proxy?.get_cached_property('Brightness')?.unpack();
                if (typeof v !== 'number' || v < 0)
                    return;
                syncing = true;
                row.slider.value = v / 100;
                syncing = false;
            };
            let sigId = 0;
            Gio.DBusProxy.new_for_bus(Gio.BusType.SESSION, Gio.DBusProxyFlags.NONE, null,
                BUS, PATH, IFACE, null, (_o, res) => {
                    try {
                        proxy = Gio.DBusProxy.new_for_bus_finish(res);
                        sigId = proxy.connect('g-properties-changed', sync);
                        sync();
                    } catch (e) {
                        console.warn(`[pulsar-bar] brightness: ${e}`);
                    }
                });
            return {
                sync,
                dispose: () => {
                    try {
                        if (proxy && sigId)
                            proxy.disconnect(sigId);
                    } catch (e) {}
                    proxy = null;
                },
            };
        },
    };
}

/* A switch bound to one boolean-ish setting. */
function switchControl({title, icon, schema, key, invert = false, derive = null, write = null}) {
    return {
        title,
        icon: () => icon(),
        build(ctx) {
            const gs = gsettings(schema);
            const item = new PopupMenu.PopupSwitchMenuItem(title, false);
            let syncing = false;
            const read = () => {
                if (!gs)
                    return false;
                const v = derive ? derive(gs) : gs.get_boolean(key);
                return invert ? !v : v;
            };
            item.connect('toggled', (_i, state) => {
                if (syncing || !gs)
                    return;
                if (write)
                    write(gs, state);
                else
                    gs.set_boolean(key, invert ? !state : state);
                ctx.refreshIcon();
            });
            ctx.menu.addMenuItem(item);
            const sync = () => {
                syncing = true;
                item.setToggleState(read());
                syncing = false;
            };
            const id = gs?.connect(`changed::${key}`, () => {
                sync();
                ctx.refreshIcon();
            });
            sync();
            return {sync, dispose: () => { if (gs && id) gs.disconnect(id); }};
        },
        state() {
            const gs = gsettings(schema);
            if (!gs)
                return false;
            const v = derive ? derive(gs) : gs.get_boolean(key);
            return invert ? !v : v;
        },
    };
}

export const CONTROLS = {
    sound: audioControl('output'),
    mic: audioControl('input'),
    display: displayControl(),
    dark: switchControl({
        title: _('Dark Mode'),
        schema: 'org.gnome.desktop.interface',
        key: 'color-scheme',
        derive: gs => gs.get_string('color-scheme') === 'prefer-dark',
        write: (gs, on) => gs.set_string('color-scheme', on ? 'prefer-dark' : 'default'),
        icon: () => 'weather-clear-night-symbolic',
    }),
    night: switchControl({
        title: _('Night Light'),
        schema: 'org.gnome.settings-daemon.plugins.color',
        key: 'night-light-enabled',
        icon: () => 'night-light-symbolic',
    }),
    focus: switchControl({
        title: _('Focus'),
        schema: 'org.gnome.desktop.notifications',
        key: 'show-banners',
        invert: true,
        icon: () => 'notifications-disabled-symbolic',
    }),
};

export const CONTROL_IDS = Object.keys(CONTROLS);

const CC_UUID = 'macos-control-centre-lg@pulsar.local';

/* The input/output button at the end of the sound and microphone sliders opens a
 * detail view. From a pinned popup there is no Control Center panel on screen, so
 * `onTrail` is told: the popup shows that same view (the Control Center's own
 * sound page, built into the popup) and comes back to the slider with its back
 * row. */
function wireTrail(holder, onTrail) {
    const walk = actor => {
        if (actor.has_style_class_name?.('mac-airplay') && !actor._pulsarTrail) {
            actor._pulsarTrail = true;
            actor.connect('clicked', () => onTrail());
        }
        for (const c of actor.get_children?.() ?? [])
            walk(c);
    };
    walk(holder);
}

/* The popup of a pinned control is the Control Center's own control, lent for
 * as long as the popup is open: same look, same behaviour, nothing rebuilt. The
 * Control Center is looked up when the popup opens (it may load after the bar);
 * if it is not there, the simple popup of CONTROLS is shown instead. That simple
 * popup also keeps the bar icon in step with the control's state. */
export function buildPopup(ctx, id) {
    const def = CONTROLS[id];

    const fallback = new PopupMenu.PopupMenuSection();
    ctx.menu.addMenuItem(fallback);
    const part = def.build({menu: fallback, refreshIcon: ctx.refreshIcon});

    const holder = new St.Bin({style_class: 'pulsar-hosted-control'});
    const item = new PopupMenu.PopupBaseMenuItem({reactive: false, can_focus: false});
    item.add_style_class_name('pulsar-hosted-item');
    item.add_child(holder);
    item.visible = false;
    ctx.menu.addMenuItem(item);

    /* The sound page of the Control Center, shown inside this popup in place of
     * the slider. */
    const soundItem = new PopupMenu.PopupBaseMenuItem({reactive: false, can_focus: false, activate: false});
    soundItem.add_style_class_name('pulsar-hosted-item');
    soundItem.visible = false;
    ctx.menu.addMenuItem(soundItem);
    let soundBox = null;

    let pan = null;
    let lent = false;
    const frame = (kind, page) => {
        /* The control is the glass: the popup's frame shrinks to its exact shape
         * (see .pulsar-hosted-menu) instead of framing it. A page is the sheet of
         * the Control Center: same corners, no padding of the popup's own. */
        for (const k of ['slider', 'toggle', 'circle', 'media'])
            ctx.menu.box.remove_style_class_name(`pulsar-hosted-${k}`);
        const on = Boolean(kind) || page;
        if (kind && !page)
            ctx.menu.box.add_style_class_name(`pulsar-hosted-menu pulsar-hosted-${kind}`);
        else
            ctx.menu.box.remove_style_class_name('pulsar-hosted-menu');
        if (page)
            ctx.menu.box.add_style_class_name('mac-hosted-page');
        else
            ctx.menu.box.remove_style_class_name('mac-hosted-page');
        /* Inline: no theme rule can put the frame's padding back. */
        ctx.menu._pulsarGlassExpand = on ? 0 : undefined;
        ctx.menu._pulsarNoMorph = on;
        ctx.menu._pulsarGlassRadius = on ? (page ? 32.5 : ({slider: 32.5, toggle: 36, circle: 35}[kind] ?? 30)) : undefined;
        ctx.menu.box.set_style(on ? 'padding: 0; margin: 0; width: auto; min-width: 0;' : null);
        ctx.menu.actor.set_style(on ? 'min-width: 0; width: auto;' : null);
    };
    let ctlKind = false;
    const hideSound = () => {
        if (soundBox) {
            try { soundBox.destroy(); } catch (e) {}
            soundBox = null;
        }
        soundItem.visible = false;
    };
    const showControl = () => {
        hideSound();
        frame(ctlKind, false);
        item.visible = lent;
        fallback.actor.visible = !lent;
    };
    const showSound = () => {
        if (!pan?.buildHostedPage || soundBox)
            return Boolean(soundBox);
        const box = new St.BoxLayout({orientation: Clutter.Orientation.VERTICAL,
            style_class: 'mac-cc-detail', x_expand: true});
        try {
            if (Main.panel.statusArea.quickSettings?.menu?.box?.has_style_class_name?.('mac-light'))
                box.add_style_class_name('mac-light');
        } catch (e) {}
        let ok = false;
        try {
            soundItem.add_child(box);
            ok = pan.buildHostedPage('sound', box, {close: () => ctx.menu.close(), back: () => showControl()});
        } catch (e) {
            console.warn(`[pulsar-bar] sound page: ${e}`);
        }
        if (!ok) {
            try { box.destroy(); } catch (e) {}
            return false;
        }
        soundBox = box;
        item.visible = false;
        fallback.actor.visible = false;
        frame(ctlKind, true);
        soundItem.visible = true;
        return true;
    };
    const give = () => {
        try {
            pan = Main.extensionManager.lookup(CC_UUID)?.stateObj?._pan ?? null;
        } catch (e) {
            pan = null;
        }
        const kind = pan?.takeControl?.(id, holder);
        lent = Boolean(kind);
        ctlKind = lent ? kind : false;
        if (lent)
            wireTrail(holder, () => {
                if (showSound())
                    return;
                // An older Control Center without the hosted sound page: open it.
                ctx.menu.close();
                cancelBack();
                back();
                const qs = Main.panel.statusArea.quickSettings;
                GLib.timeout_add(GLib.PRIORITY_DEFAULT, 120, () => {
                    try { qs?.menu?.open(); } catch (e) {}
                    return GLib.SOURCE_REMOVE;
                });
            });
        hideSound();
        frame(ctlKind, false);
        item.set_style(lent ? 'padding: 0; margin: 0; min-height: 0; spacing: 0;' : null);
        item.visible = lent;
        fallback.actor.visible = !lent;
        if (!lent)
            part?.sync?.();
    };
    const back = () => {
        hideSound();
        if (!lent)
            return;
        lent = false;
        try {
            holder.set_child(null);
        } catch (e) {}
        try {
            pan.returnControl(id);
        } catch (e) {}
        /* A popup with no visible item does not open at all (PopupMenu.isEmpty):
         * after the sound page every item was hidden, so the pill never opened
         * again. The (now empty, zero-size) item is shown again; give() decides
         * what is visible when the popup next opens. */
        item.visible = true;
    };
    /* The control goes back to the Control Center only after the popup has
     * finished closing: taken out at once, the popup was empty while its glass
     * was still folding into the button, and the glass stayed there as a bubble. */
    let backTimer = 0;
    const cancelBack = () => {
        if (backTimer) {
            GLib.source_remove(backTimer);
            backTimer = 0;
        }
    };
    const openId = ctx.menu.connect('open-state-changed', (_m, open) => {
        cancelBack();
        if (open) {
            if (!lent)
                give();
            else if (soundBox)
                showControl();
            return;
        }
        backTimer = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 600, () => {
            backTimer = 0;
            back();
            return GLib.SOURCE_REMOVE;
        });
    });

    return {
        sync: () => part?.sync?.(),
        dispose: () => {
            cancelBack();
            back();
            try {
                ctx.menu.disconnect(openId);
            } catch (e) {}
            part?.dispose?.();
        },
    };
}
