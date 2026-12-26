// AI usage widget for Pulsar WidgetKit (apiVersion 2; also runs on a host that only knows spec 1): session and weekly usage of
// the providers you use, as read by the CodexBar CLI.
//
// Data: `codexbar usage --provider <id> --source <src> --format json`, one
// process per provider, run asynchronously with a timeout. Which providers (and
// sources, and remaining/used display) comes from the CodexBar GNOME extension's
// settings when it is installed; otherwise Claude and Codex. Nothing is read
// from the keyring or the network by this file: that is the CLI's business.
// The host draws the background (Liquid Glass or the per-card blur); this file
// only gives an actor.

import Clutter from 'gi://Clutter';
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import St from 'gi://St';

const EXTENSION_UUID = 'codexbar@inled.es';
const CLI_CANDIDATES = [
    '/home/linuxbrew/.linuxbrew/bin/codexbar',
    `${GLib.get_home_dir()}/.local/bin/codexbar`,
    '/usr/local/bin/codexbar',
    '/usr/bin/codexbar',
];
const FALLBACK_PROVIDERS = [{id: 'claude', source: 'auto'}, {id: 'codex', source: 'auto'}];
const SOURCES = ['auto', 'web', 'cli', 'oauth', 'api'];
const DEFAULT_FETCH_MINUTES = 2;
const TIMEOUT_SECONDS = 60;
const ROW_HEIGHT = 56;
const PADDING = 12;
const NAMES = {claude: 'Claude', codex: 'Codex', antigravity: 'Antigravity', gemini: 'Gemini', cursor: 'Cursor',
    copilot: 'Copilot', openai: 'OpenAI', opencode: 'OpenCode', zai: 'Z.ai', kimi: 'Kimi', openrouter: 'OpenRouter'};

function findCli() {
    return CLI_CANDIDATES.find(p => GLib.file_test(p, GLib.FileTest.IS_EXECUTABLE)) ?? null;
}

// The CodexBar extension's own choices, if it is installed. Failure is normal.
function extensionConfig() {
    try {
        const dir = GLib.build_filenamev([GLib.get_user_data_dir(), 'gnome-shell', 'extensions', EXTENSION_UUID, 'schemas']);
        if (!GLib.file_test(GLib.build_filenamev([dir, 'gschemas.compiled']), GLib.FileTest.EXISTS))
            return null;
        const source = Gio.SettingsSchemaSource.new_from_directory(dir, Gio.SettingsSchemaSource.get_default(), false);
        const schema = source.lookup('org.gnome.shell.extensions.codexbar', false);
        if (!schema)
            return null;
        const settings = new Gio.Settings({settings_schema: schema});
        const providers = [];
        for (const p of JSON.parse(settings.get_string('providers'))) {
            // Same shape the extension generates: "codexbar [usage] --provider X --source Y --format json".
            const m = /^\s*(?:\S*codexbar)(?:\s+usage)?\s+--provider\s+([a-z0-9-]+)\s+--source\s+([a-z]+)\s+--format\s+json\s*$/i
                .exec(p.command ?? '');
            if (m && SOURCES.includes(m[2]) && p.enabled !== false)
                providers.push({id: m[1], source: m[2]});
        }
        return {providers, mode: settings.get_string('display-mode')};
    } catch (e) {
        return null;
    }
}

function cssEscape(value) {
    return String(value).replace(/[^a-zA-Z0-9#(),.% -]/g, '');
}

function runCli(exe, provider, cancellable) {
    return new Promise(resolve => {
        let proc;
        try {
            const launcher = new Gio.SubprocessLauncher({flags: Gio.SubprocessFlags.STDOUT_PIPE | Gio.SubprocessFlags.STDERR_SILENCE});
            const path = ['/home/linuxbrew/.linuxbrew/bin', `${GLib.get_home_dir()}/.local/bin`, '/usr/local/bin', '/usr/bin', '/bin'].join(':');
            launcher.setenv('PATH', path, true);
            proc = launcher.spawnv([exe, 'usage', '--provider', provider.id, '--source', provider.source, '--format', 'json']);
        } catch (e) {
            resolve({error: `${e.message ?? e}`});
            return;
        }
        const killer = GLib.timeout_add_seconds(GLib.PRIORITY_DEFAULT, TIMEOUT_SECONDS, () => {
            proc.force_exit();
            return GLib.SOURCE_REMOVE;
        });
        proc.communicate_utf8_async(null, cancellable, (_p, res) => {
            GLib.source_remove(killer);
            try {
                const [, stdout] = proc.communicate_utf8_finish(res);
                // The CLI exits non-zero when a provider has no data but still prints its JSON.
                const parsed = JSON.parse(stdout);
                resolve({data: Array.isArray(parsed) ? parsed : [parsed]});
            } catch (e) {
                resolve({error: `${e.message ?? e}`});
            }
        });
    });
}

// What one provider's reply means: {windows: [{label, used, reset}], error}
function interpret(provider, reply) {
    if (reply.error)
        return {id: provider.id, error: reply.error};
    const item = reply.data.find(d => d.provider === provider.id) ?? reply.data[0];
    if (!item)
        return {id: provider.id, error: 'empty'};
    if (item.error) {
        const message = String(item.error.message ?? 'error');
        // A provider you never set up is not an error worth a row.
        return {id: provider.id, error: message, notConfigured: /fetch strategy|not configured|not logged|sign in|log in|credentials|no .*found/i.test(message)};
    }
    const labels = item.rateWindowLabels ?? {};
    const usage = item.usage ?? {};
    const windows = [];
    for (const key of ['primary', 'secondary']) {
        const w = usage[key];
        if (!w || typeof w.usedPercent !== 'number')
            continue;
        windows.push({
            key,
            label: labels[key] ?? null,
            used: Math.max(0, Math.min(100, w.usedPercent)),
            resetsAt: w.resetsAt ?? null,
            resetText: w.resetDescription ?? null,
        });
    }
    return windows.length ? {id: provider.id, windows} : {id: provider.id, error: 'nodata'};
}

const BAR_HEIGHT = 8;

// "#rrggbb" or "rgba(r, g, b, a)" -> [r, g, b, a] in 0..1; alpha overrides when given.
function parseColor(css, alpha) {
    let rgb = [1, 1, 1];
    let a = 1;
    const hex = /^#([0-9a-f]{6})$/i.exec(css);
    const fn = /^rgba?\(\s*([\d.]+)\s*,\s*([\d.]+)\s*,\s*([\d.]+)(?:\s*,\s*([\d.]+))?\s*\)$/i.exec(css);
    if (hex) {
        const n = parseInt(hex[1], 16);
        rgb = [(n >> 16) / 255, ((n >> 8) & 255) / 255, (n & 255) / 255];
    } else if (fn) {
        rgb = [fn[1] / 255, fn[2] / 255, fn[3] / 255];
        a = fn[4] !== undefined ? Number(fn[4]) : 1;
    }
    return [...rgb, alpha ?? a];
}

function usedColor(used) {
    return used >= 85 ? '#ff453a' : used >= 60 ? '#ff9f0a' : '#34c759';
}

export default {
    create(host) {
        const tr = (k, f) => host.tr(k, f);
        let fg = host.theme.foreground;
        let size = host.size;
        let exe = null;
        let config = null;
        let results = new Map();   // provider id -> interpreted reply
        let order = [];
        let lastFetch = 0;
        let inflight = false;
        let state = 'loading';     // loading | ready | no-cli | nodata | error
        let cancellable = null;
        let destroyed = false;

        const actor = new St.BoxLayout({orientation: Clutter.Orientation.VERTICAL, x_expand: true, y_expand: true, style: `padding: ${PADDING}px;`});

        function label(text, css, align) {
            const l = new St.Label({text, style: `color: ${fg}; ${css}`, x_align: align ?? Clutter.ActorAlign.START});
            l.clutter_text.ellipsize = 3;
            return l;
        }

        function message(title, hint) {
            actor.add_child(new St.Widget({y_expand: true}));
            const t = label(title, 'font-weight: 700; font-size: 13px; text-align: center;', Clutter.ActorAlign.CENTER);
            actor.add_child(t);
            if (hint) {
                const h = label(hint, 'font-size: 11px; text-align: center;', Clutter.ActorAlign.CENTER);
                h.opacity = 150;
                h.clutter_text.line_wrap = true;
                h.clutter_text.ellipsize = 0;
                actor.add_child(h);
            }
            actor.add_child(new St.Widget({y_expand: true}));
        }

        function bar(used, remainingMode) {
            // Drawn at paint time, so the width is always the one the host really gave it.
            const share = Math.max(0, Math.min(100, remainingMode ? 100 - used : used)) / 100;
            const area = new St.DrawingArea({x_expand: true, y_align: Clutter.ActorAlign.CENTER, height: BAR_HEIGHT});
            const track = parseColor(fg, 0.18);
            const fill = parseColor(usedColor(used), 1);
            area.connect('repaint', () => {
                const cr = area.get_context();
                const [w, h] = area.get_surface_size();
                const pill = (x, width) => {
                    const r = h / 2;
                    cr.newSubPath();
                    cr.arc(x + width - r, r, r, -Math.PI / 2, Math.PI / 2);
                    cr.arc(x + r, r, r, Math.PI / 2, 3 * Math.PI / 2);
                    cr.closePath();
                };
                cr.setSourceRGBA(...track);
                pill(0, w);
                cr.fill();
                if (share > 0) {
                    cr.setSourceRGBA(...fill);
                    pill(0, Math.max(h, w * share));
                    cr.fill();
                }
                cr.$dispose();
            });
            return area;
        }

        function resetLabel(w) {
            if (w.resetsAt) {
                const t = GLib.DateTime.new_from_iso8601(w.resetsAt, null);
                if (t) {
                    const secs = Math.round(t.to_unix() - GLib.get_real_time() / 1e6);
                    if (secs <= 60)
                        return tr('now');
                    const m = Math.floor(secs / 60) % 60;
                    const h = Math.floor(secs / 3600) % 24;
                    const d = Math.floor(secs / 86400);
                    const rel = d > 0 ? tr('in_d').replace('%d', d).replace('%d', h)
                        : h > 0 ? tr('in_h').replace('%d', h).replace('%d', m)
                            : tr('in_m').replace('%d', m);
                    return rel;
                }
            }
            return w.resetText ? w.resetText.replace(/^resets\s*/i, '') : '';
        }

        function windowName(w) {
            if (w.label)
                return w.label;
            return w.key === 'primary' ? tr('session') : tr('weekly');
        }

        function row(provider, result) {
            const remainingMode = (config?.mode ?? 'remaining') === 'remaining';
            const box = new St.BoxLayout({orientation: Clutter.Orientation.VERTICAL, x_expand: true, style: 'spacing: 4px;'});
            const head = new St.BoxLayout({x_expand: true});
            head.add_child(label(NAMES[provider.id] ?? provider.id.charAt(0).toUpperCase() + provider.id.slice(1),
                'font-weight: 700; font-size: 14px;'));
            const first = result.windows?.[0];
            const resetText = first ? resetLabel(first) : '';
            const reset = label(resetText, 'font-size: 11px;', Clutter.ActorAlign.END);
            reset.opacity = 140;
            reset.x_expand = true;
            head.add_child(reset);
            box.add_child(head);

            if (result.error) {
                const e = label(result.error === 'nodata' ? tr('no_data') : tr('error'), 'font-size: 11px;');
                e.opacity = 150;
                box.add_child(e);
                return box;
            }
            for (const w of result.windows) {
                const line = new St.BoxLayout({x_expand: true, style: 'spacing: 6px;'});
                const name = label(windowName(w), 'font-size: 11px;');
                name.opacity = 150;
                name.set_width(Math.min(70, Math.round(size[0] * 0.28)));
                const pct = Math.round(remainingMode ? 100 - w.used : w.used);
                const value = label(`${pct}%`, 'font-size: 12px; font-weight: 700;', Clutter.ActorAlign.END);
                value.set_width(38);
                line.add_child(name);
                line.add_child(bar(w.used, remainingMode));
                line.add_child(value);
                box.add_child(line);
            }
            return box;
        }

        function render() {
            if (destroyed)
                return;
            actor.destroy_all_children();
            if (state === 'no-cli') {
                message(tr('not_installed'), tr('not_installed_hint'));
            } else if (state === 'loading') {
                message(tr('loading'));
            } else if (state === 'nodata') {
                message(tr('no_data'), tr('no_data_hint'));
            } else if (state === 'error') {
                message(tr('error'));
            } else {
                const rows = Math.max(1, Math.floor((size[1] - 2 * PADDING) / ROW_HEIGHT));
                let shown = 0;
                actor.add_child(new St.Widget({y_expand: true}));
                for (const provider of order) {
                    const result = results.get(provider.id);
                    if (!result || shown >= rows)
                        continue;
                    if (shown > 0)
                        actor.add_child(new St.Widget({height: 8}));
                    actor.add_child(row(provider, result));
                    shown++;
                }
                actor.add_child(new St.Widget({y_expand: true}));
            }
        }

        async function fetchAll() {
            if (inflight || destroyed)
                return;
            exe = findCli();
            if (!exe) {
                state = 'no-cli';
                render();
                return;
            }
            inflight = true;
            lastFetch = GLib.get_monotonic_time() / 1e6;
            cancellable = new Gio.Cancellable();
            config = extensionConfig();
            order = config?.providers?.length ? config.providers : FALLBACK_PROVIDERS;
            try {
                const replies = await Promise.all(order.map(p => runCli(exe, p, cancellable)));
                if (destroyed)
                    return;
                results = new Map(order.map((p, i) => [p.id, interpret(p, replies[i])]));
                const all = [...results.values()];
                state = all.some(r => r.windows) ? 'ready'
                    : all.every(r => r.error === 'nodata' || r.notConfigured) ? 'nodata' : 'error';
                // Providers the CLI has nothing for are not worth a row of their own.
                if (state === 'ready')
                    order = order.filter(p => results.get(p.id)?.windows || !results.get(p.id)?.notConfigured);
            } catch (e) {
                console.error(`[codexbar widget] ${e}`);
                state = 'error';
            } finally {
                inflight = false;
            }
            render();
        }

        host.onTheme(theme => {
            fg = theme.foreground;
            render();
        });
        host.onResize(newSize => {
            if (newSize[0] === size[0] && newSize[1] === size[1])
                return;
            size = newSize;
            render();
        });
        render();
        fetchAll();

        return {
            actor,
            // The host calls this every `refreshInterval` seconds; the CLI is only run every `refreshMinutes` minutes.
            refresh() {
                // host.settings is null on a WidgetKit 1 host: the default then applies.
                const minutes = host.settings?.get('refreshMinutes') ?? DEFAULT_FETCH_MINUTES;
                if (GLib.get_monotonic_time() / 1e6 - lastFetch >= minutes * 60)
                    fetchAll();
            },
            destroy() {
                destroyed = true;
                cancellable?.cancel();
            },
        };
    },
};
