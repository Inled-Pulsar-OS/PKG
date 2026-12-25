import Adw from 'gi://Adw';
import Gdk from 'gi://Gdk';
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import Gtk from 'gi://Gtk';

import {ExtensionPreferences, gettext as _} from 'resource:///org/gnome/Shell/Extensions/js/extensions/prefs.js';

// N_ only marks the text for translation; it is translated where it is shown.
const N_ = s => s;

const COLOR_KEYS = {
    'highlight-fill-color': N_('Fill color'),
    'highlight-border-color': N_('Border color'),
};

const DEFAULTS = {
    'highlight-fill-color': '0.10,0.11,0.13,0.34',
    'highlight-border-color': '0.92,0.94,0.97,0.34',
};

const TESSDATA_DIR = '/usr/share/tessdata';
const DEFAULT_OCR_LANGUAGES = ['eng'];
const HIDDEN_TESSERACT_LANGUAGES = new Set(['osd']);
export default class ShotzyPreferences extends ExtensionPreferences {
    fillPreferencesWindow(window) {
        const settings = this.getSettings();
        const dependencyState = this._getDependencyState();
        const tesseractLanguages = _listInstalledTesseractLanguages();

        window.set_default_size(720, 640);

        const stylePage = new Adw.PreferencesPage({
            title: _('Highlighting'),
            icon_name: 'preferences-desktop-theme-symbolic',
        });
        window.add(stylePage);

        const dependencyRow = this._createDependencyRow(dependencyState);
        if (dependencyRow) {
            const dependencyGroup = new Adw.PreferencesGroup();
            dependencyGroup.add(dependencyRow);
            stylePage.add(dependencyGroup);
        }

        const styleGroup = new Adw.PreferencesGroup({
            title: _('Appearance'),
            description: _('Controls for OCR highlight styling in the screenshot UI.'),
        });
        stylePage.add(styleGroup);

        for (const [key, title] of Object.entries(COLOR_KEYS))
            styleGroup.add(this._createColorRow(settings, key, _(title)));

        styleGroup.add(this._createSpinRow(settings, {
            key: 'highlight-padding',
            title: _('Box padding'),
            subtitle: _('Extra room around each detected text box.'),
            min: 0,
            max: 16,
            step: 1,
        }));
        styleGroup.add(this._createSpinRow(settings, {
            key: 'highlight-radius',
            title: _('Corner radius'),
            subtitle: _('Roundedness of the highlight shape.'),
            min: 0,
            max: 24,
            step: 1,
        }));
        styleGroup.add(this._createSpinRow(settings, {
            key: 'highlight-border-width',
            title: _('Border width'),
            subtitle: _('Outline thickness of each highlight box.'),
            min: 0.5,
            max: 4,
            step: 0.25,
            digits: 2,
            isDouble: true,
        }));
        styleGroup.add(this._createSpinRow(settings, {
            key: 'highlight-shadow-opacity',
            title: _('Shadow opacity'),
            subtitle: _('Depth under the highlight boxes.'),
            min: 0,
            max: 0.5,
            step: 0.01,
            digits: 2,
            isDouble: true,
        }));

        const ocrPage = new Adw.PreferencesPage({
            title: _('OCR'),
            icon_name: 'accessories-text-editor-symbolic',
        });
        window.add(ocrPage);

        const ocrGroup = new Adw.PreferencesGroup({
            title: _('Recognition'),
            description: _('Controls for the single selected-area OCR pass.'),
        });
        ocrPage.add(ocrGroup);

        const enabledRow = new Adw.SwitchRow({
            title: _('Enable OCR highlighting'),
            subtitle: _('Run OCR on the active screenshot selection and draw text highlights.'),
        });
        settings.bind('ocr-enabled', enabledRow, 'active', Gio.SettingsBindFlags.DEFAULT);
        ocrGroup.add(enabledRow);

        ocrGroup.add(this._createSpinRow(settings, {
            key: 'selection-confidence',
            title: _('OCR confidence'),
            subtitle: _('Lower values catch more text but increase false positives.'),
            min: 0,
            max: 95,
            step: 1,
        }));
        ocrGroup.add(this._createSpinRow(settings, {
            key: 'selection-max-edge',
            title: _('OCR max edge'),
            subtitle: _('Higher values improve selected-area accuracy but cost more CPU.'),
            min: 1000,
            max: 4000,
            step: 100,
        }));
        ocrGroup.add(this._createLanguageRow(settings, tesseractLanguages));

        const closeAfterCopyRow = new Adw.SwitchRow({
            title: _('Close after copying'),
            subtitle: _('Close the screenshot tool automatically once OCR text is copied.'),
        });
        settings.bind('close-after-copy', closeAfterCopyRow, 'active', Gio.SettingsBindFlags.DEFAULT);
        ocrGroup.add(closeAfterCopyRow);

        const searchPage = new Adw.PreferencesPage({
            title: _('Search'),
            icon_name: 'system-search-symbolic',
        });
        window.add(searchPage);

        const searchGroup = new Adw.PreferencesGroup({
            title: _('Search Settings'),
            description: _('Configure how search results are handled.'),
        });
        searchPage.add(searchGroup);

        const searchEngineRow = new Adw.ComboRow({
            title: _('Search Engine'),
            subtitle: _('Preferred engine for looking up OCR text.'),
            model: new Gtk.StringList({
                strings: ['Google', 'Bing', 'DuckDuckGo', 'Kagi'],
            }),
        });

        const engines = ['google', 'bing', 'duckduckgo', 'kagi'];
        const currentEngine = settings.get_string('search-engine');
        searchEngineRow.selected = Math.max(0, engines.indexOf(currentEngine));

        searchEngineRow.connect('notify::selected', () => {
            settings.set_string('search-engine', engines[searchEngineRow.selected]);
        });

        searchGroup.add(searchEngineRow);

        const actionsGroup = new Adw.PreferencesGroup({
            title: _('Screenshot Actions'),
            description: _('Choose which extra buttons appear in the screenshot UI.'),
        });
        searchPage.add(actionsGroup);

        const lensButtonRow = new Adw.SwitchRow({
            title: _('Show Google Lens button'),
            subtitle: _('Display the Google Lens upload button beside the screenshot controls.'),
        });
        settings.bind('show-google-lens-button', lensButtonRow, 'active', Gio.SettingsBindFlags.DEFAULT);
        actionsGroup.add(lensButtonRow);

        const qrButtonRow = new Adw.SwitchRow({
            title: _('Show QR code button'),
            subtitle: _('Display the QR scanning button in the screenshot controls.'),
        });
        settings.bind('show-qr-button', qrButtonRow, 'active', Gio.SettingsBindFlags.DEFAULT);
        actionsGroup.add(qrButtonRow);

        const shakePage = new Adw.PreferencesPage({
            title: _('Gestures'),
            icon_name: 'input-mouse-symbolic',
        });
        window.add(shakePage);

        const drawGroup = new Adw.PreferencesGroup({
            title: _('Draw to Search'),
            description: _('Draw circles with the pointer several times in a row to open the search overlay.'),
        });
        shakePage.add(drawGroup);

        const drawEnabledRow = new Adw.SwitchRow({
            title: _('Enable Draw to Search'),
            subtitle: _('Circles with the pointer open the overlay. A single circle or a shake does not.'),
        });
        settings.bind('draw-enabled', drawEnabledRow, 'active', Gio.SettingsBindFlags.DEFAULT);
        drawGroup.add(drawEnabledRow);

        drawGroup.add(this._createSpinRow(settings, {
            key: 'draw-circles',
            title: _('Circles needed'),
            subtitle: _('More circles in a row mean fewer accidental openings.'),
            min: 2,
            max: 4,
            step: 1,
        }));

        const drawFullscreenRow = new Adw.SwitchRow({
            title: _('Ignore in full screen'),
            subtitle: _('Do not open the overlay over a game or a video in full screen.'),
        });
        settings.bind('draw-ignore-fullscreen', drawFullscreenRow, 'active', Gio.SettingsBindFlags.DEFAULT);
        drawGroup.add(drawFullscreenRow);

        const shakeGroup = new Adw.PreferencesGroup({
            title: _('Shake to find'),
            description: _('Shake the pointer quickly and the cursor grows for a moment, so it is easy to find.'),
        });
        shakePage.add(shakeGroup);

        const shakeEnabledRow = new Adw.SwitchRow({
            title: _('Enable shake to find'),
            subtitle: _('The cursor grows while you shake the pointer.'),
        });
        settings.bind('shake-enabled', shakeEnabledRow, 'active', Gio.SettingsBindFlags.DEFAULT);
        shakeGroup.add(shakeEnabledRow);

        shakeGroup.add(this._createSpinRow(settings, {
            key: 'shake-sensitivity',
            title: _('Sensitivity'),
            subtitle: _('Higher values react to a smaller movement. 10 = light shake, 1 = must shake very hard.'),
            min: 1,
            max: 10,
            step: 1,
        }));

        shakeGroup.add(this._createSpinRow(settings, {
            key: 'shake-size',
            title: _('Cursor size'),
            subtitle: _('How many times bigger the cursor gets while you shake it.'),
            min: 1.5,
            max: 5,
            step: 0.5,
            digits: 1,
            isDouble: true,
        }));

        window._settings = settings;
    }

    _getDependencyState() {
        const dependencies = [
            {
                program: 'tesseract',
            },
            {
                program: 'zbarimg',
            },
        ].map(item => ({
            ...item,
            available: Boolean(GLib.find_program_in_path(item.program)),
        }));

        return {
            dependencies,
            missing: dependencies.filter(item => !item.available),
        };
    }

    _createDependencyRow({dependencies, missing}) {
        if (missing.length === 0)
            return null;

        const missingOcr = missing.some(item => item.program === 'tesseract');
        const missingQr = missing.some(item => item.program === 'zbarimg');
        let missingText = '';
        if (missingOcr && missingQr)
            missingText = _('Install to enable OCR highlighting and QR scanning.');
        else if (missingOcr)
            missingText = _('Install to enable OCR highlighting.');
        else if (missingQr)
            missingText = _('Install to enable QR scanning.');

        const tooltipLines = [
            _('Runtime Dependencies'),
            ...dependencies.map(item => `${item.program}: ${item.available ? _('Available') : _('Missing')}`),
        ];

        const row = new Adw.ActionRow({
            title: _('Optional tool missing: %s').format(missing.map(item => item.program).join(', ')),
            subtitle: missingText,
            tooltip_text: tooltipLines.join('\n'),
        });
        row.add_prefix(new Gtk.Image({
            icon_name: 'dialog-warning-symbolic',
            valign: Gtk.Align.CENTER,
        }));

        row.add_suffix(new Gtk.Image({
            icon_name: 'help-about-symbolic',
            tooltip_text: tooltipLines.join('\n'),
            valign: Gtk.Align.CENTER,
        }));

        return row;
    }

    _createLanguageRow(settings, installedLanguages) {
        if (installedLanguages.length === 0) {
            const row = new Adw.ActionRow({
                title: _('OCR languages'),
                subtitle: _('No Tesseract language data found in %s.').format(TESSDATA_DIR),
            });
            row.add_prefix(new Gtk.Image({
                icon_name: 'dialog-warning-symbolic',
                valign: Gtk.Align.CENTER,
            }));
            return row;
        }

        const row = new Adw.ExpanderRow({
            title: _('OCR languages'),
        });

        const switches = new Map();
        const updateRows = () => {
            const selected = new Set(_normalizeLanguageSelection(settings.get_strv('ocr-languages'), installedLanguages));

            for (const [code, switchRow] of switches)
                switchRow.active = selected.has(code);
        };

        for (const language of installedLanguages) {
            const switchRow = new Adw.SwitchRow({
                title: language,
            });
            switchRow.active = _normalizeLanguageSelection(
                settings.get_strv('ocr-languages'),
                installedLanguages
            ).includes(language);

            switchRow.connect('notify::active', () => {
                const selected = new Set(_normalizeLanguageSelection(settings.get_strv('ocr-languages'), installedLanguages));
                if (switchRow.active)
                    selected.add(language);
                else
                    selected.delete(language);

                settings.set_strv('ocr-languages', _normalizeLanguageSelection([...selected], installedLanguages));
            });

            switches.set(language, switchRow);
            row.add_row(switchRow);
        }

        settings.connect('changed::ocr-languages', updateRows);
        updateRows();
        return row;
    }

    _createColorRow(settings, key, title) {
        const row = new Adw.ActionRow({
            title,
            subtitle: _('Alpha is supported. Changes apply immediately.'),
        });

        const button = new Gtk.ColorButton({
            use_alpha: true,
            rgba: _rgbaFromSetting(settings.get_string(key), DEFAULTS[key]),
            valign: Gtk.Align.CENTER,
        });
        button.connect('notify::rgba', () => {
            settings.set_string(key, _rgbaToSetting(button.get_rgba()));
        });

        const reset = new Gtk.Button({
            icon_name: 'edit-undo-symbolic',
            tooltip_text: _('Reset to default'),
            valign: Gtk.Align.CENTER,
        });
        reset.connect('clicked', () => {
            settings.reset(key);
            button.set_rgba(_rgbaFromSetting(settings.get_string(key), DEFAULTS[key]));
        });

        row.add_suffix(reset);
        row.add_suffix(button);
        row.activatable_widget = button;
        return row;
    }

    _createSpinRow(settings, {
        key,
        title,
        subtitle,
        min,
        max,
        step,
        digits = 0,
        isDouble = false,
    }) {
        const row = new Adw.SpinRow({
            title,
            subtitle,
            adjustment: new Gtk.Adjustment({
                lower: min,
                upper: max,
                step_increment: step,
                page_increment: step,
            }),
            digits,
        });

        row.set_value(isDouble ? settings.get_double(key) : settings.get_int(key));
        row.connect('notify::value', () => {
            if (isDouble)
                settings.set_double(key, row.get_value());
            else
                settings.set_int(key, Math.round(row.get_value()));
        });

        return row;
    }
}

function _rgbaFromSetting(value, fallback) {
    const rgba = new Gdk.RGBA();
    const source = (value || fallback).split(',').map(Number.parseFloat);
    const [red, green, blue, alpha] = source.length === 4 && source.every(Number.isFinite)
        ? source
        : fallback.split(',').map(Number.parseFloat);

    rgba.red = red;
    rgba.green = green;
    rgba.blue = blue;
    rgba.alpha = alpha;
    return rgba;
}

function _rgbaToSetting(rgba) {
    return [
        rgba.red.toFixed(3),
        rgba.green.toFixed(3),
        rgba.blue.toFixed(3),
        rgba.alpha.toFixed(3),
    ].join(',');
}

function _listInstalledTesseractLanguages() {
    const directory = Gio.File.new_for_path(TESSDATA_DIR);
    const languages = [];
    let enumerator = null;

    try {
        enumerator = directory.enumerate_children(
            'standard::name,standard::type',
            Gio.FileQueryInfoFlags.NONE,
            null
        );

        let info;
        while ((info = enumerator.next_file(null)) !== null) {
            if (info.get_file_type() !== Gio.FileType.REGULAR)
                continue;

            const name = info.get_name();
            if (!name.endsWith('.traineddata'))
                continue;

            const code = name.slice(0, -'.traineddata'.length);
            if (/^[A-Za-z0-9_]+$/.test(code) && !HIDDEN_TESSERACT_LANGUAGES.has(code))
                languages.push(code);
        }
    } catch (_e) {
    } finally {
        try {
            enumerator?.close(null);
        } catch (_e) {
        }
    }

    return languages.sort();
}

function _normalizeLanguageSelection(languages, installedLanguages = null) {
    const installed = installedLanguages ? new Set(installedLanguages) : null;
    const normalized = [];
    const seen = new Set();

    if (!Array.isArray(languages))
        languages = [];

    for (const language of languages) {
        const code = String(language).trim();
        if (!code || !/^[A-Za-z0-9_]+$/.test(code) || seen.has(code))
            continue;

        if (installed && !installed.has(code))
            continue;

        normalized.push(code);
        seen.add(code);
    }

    if (normalized.length > 0)
        return normalized;

    const fallback = DEFAULT_OCR_LANGUAGES.find(language => !installed || installed.has(language));
    if (fallback)
        return [fallback];

    return installedLanguages?.length > 0 ? [installedLanguages[0]] : [...DEFAULT_OCR_LANGUAGES];
}
