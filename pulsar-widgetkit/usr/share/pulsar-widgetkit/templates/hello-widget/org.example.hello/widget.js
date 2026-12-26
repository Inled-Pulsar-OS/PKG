// Hello: the smallest useful Pulsar WidgetKit widget (apiVersion 2).
//
// The host (desktop or Notification Centre) draws the card, the glass and handles dragging. This file only
// builds an actor, keeps it up to date and cleans up after itself. Reference: docs/widgetkit/host-api.md.

import Clutter from 'gi://Clutter';
import GLib from 'gi://GLib';
import St from 'gi://St';

export default {
    create(host) {
        // Colours come from the host: they follow light/dark mode and the wallpaper. Never hard-code them.
        let theme = host.theme;
        // host.storage is private to this widget and survives restarts (not for user choices: those are settings).
        let launches = (host.storage.get('launches', 0)) + 1;
        host.storage.set('launches', launches);

        const box = new St.BoxLayout({
            orientation: Clutter.Orientation.VERTICAL,
            x_expand: true,
            y_expand: true,
            x_align: Clutter.ActorAlign.CENTER,
            y_align: Clutter.ActorAlign.CENTER,
            style: 'spacing: 4px;',
        });
        const greeting = new St.Label({x_align: Clutter.ActorAlign.CENTER});
        const clock = new St.Label({x_align: Clutter.ActorAlign.CENTER});
        const counter = new St.Label({x_align: Clutter.ActorAlign.CENTER});
        box.add_child(greeting);
        box.add_child(clock);
        box.add_child(counter);
        // Screen readers read the container as one thing.
        box.accessible_name = host.tr('name', 'Hello');

        const style = () => {
            // host.size is [width, height] in logical pixels; host.settings.get() returns the user's choice.
            const scale = host.settings.get('scale') / 100;
            const big = Math.round(Math.min(host.size[0], host.size[1]) / 4 * scale);
            const counterColor = host.settings.get('tint') === 'accent' ? theme.accent : theme.foreground;
            greeting.style = `color: ${theme.foreground}; font-size: ${Math.max(12, Math.round(big / 2))}px;`;
            clock.style = `color: ${theme.foreground}; font-size: ${Math.max(16, big)}px; font-weight: 700;`;
            counter.style = `color: ${counterColor}; font-size: ${Math.max(11, Math.round(11 * scale))}px;`;
        };

        const update = () => {
            // Text that needs translating goes through host.tr(key, fallback): it reads locale/<lang>.json.
            const format = host.settings.get('use24h') ? '%H:%M' : '%I:%M %p';
            clock.text = GLib.DateTime.new_now_local().format(format);
            greeting.text = host.settings.get('greeting') || host.tr('greeting', 'Hello');
            counter.text = host.tr('launches', 'Started %s times').replace('%s', String(launches));
        };

        host.onTheme(t => { theme = t; style(); });      // appearance or wallpaper changed
        host.onResize(() => style());                    // the host resized the card
        host.settings.onChange(() => { style(); update(); });   // the user edited a setting (Edit Widget…)
        style();
        update();

        return {
            actor: box,
            refresh: update,   // optional; the host calls it every `refreshInterval` seconds (30 here)
            destroy() {},      // optional; free anything you created that the host does not know about
        };
    },
};
