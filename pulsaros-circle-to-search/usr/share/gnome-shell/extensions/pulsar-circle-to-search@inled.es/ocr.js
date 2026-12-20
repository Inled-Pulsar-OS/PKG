import Clutter from 'gi://Clutter';
import Cairo from 'gi://cairo';
import Gio from 'gi://Gio';
import GdkPixbuf from 'gi://GdkPixbuf';
import GLib from 'gi://GLib';
import GObject from 'gi://GObject';
import Shell from 'gi://Shell';
import St from 'gi://St';

import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import {gettext as _} from 'resource:///org/gnome/shell/extensions/extension.js';

const DEFAULT_STYLE = {
    fill: [0.10, 0.11, 0.13, 0.34],
    border: [0.92, 0.94, 0.97, 0.34],
    shadowOpacity: 0.18,
    glow: [1.00, 1.00, 1.00, 0.07],
    radius: 6,
    padding: 3,
    borderWidth: 1.25,
};

const DEFAULT_OCR = {
    enabled: true,
    confidence: 10,
    maxEdge: 2400,
    languages: ['eng'],
    searchEngine: 'google',
    closeAfterCopy: false,
};
const TESSDATA_DIR = '/usr/share/tessdata';

const OCRHighlightOverlay = GObject.registerClass(
class OCRHighlightOverlay extends St.DrawingArea {
    _init() {
        super._init({
            reactive: false,
            visible: true,
        });

        this._boxes = [];
        this._selectionGeometry = null;
        this._style = DEFAULT_STYLE;
        this._angle = 0.0;
        this._animTimerId = 0;
    }

    setBoxes(boxes) {
        this._boxes = boxes;
        this.queue_repaint();
    }

    setSelectionGeometry(geom) {
        this._selectionGeometry = geom;
        if (geom && !this._animTimerId) {
            this._animTimerId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 20, () => {
                this._angle = (this._angle + 0.04) % (2 * Math.PI);
                this.queue_repaint();
                return GLib.SOURCE_CONTINUE;
            });
        } else if (!geom && this._animTimerId) {
            GLib.source_remove(this._animTimerId);
            this._animTimerId = 0;
        }
        this.queue_repaint();
    }

    destroy() {
        if (this._animTimerId) {
            GLib.source_remove(this._animTimerId);
            this._animTimerId = 0;
        }
        super.destroy();
    }

    setStyle(style) {
        this._style = style;
        this.queue_repaint();
    }

    vfunc_repaint() {
        const cr = this.get_context();

        cr.setOperator(Cairo.Operator.CLEAR);
        cr.paint();
        cr.setOperator(Cairo.Operator.OVER);

        // 1. Render Animated Chroma-Ring Wave Glow (Sayri Cajita Palette)
        if (this._selectionGeometry) {
            const sx = this._selectionGeometry.x;
            const sy = this._selectionGeometry.y;
            const sw = this._selectionGeometry.width;
            const sh = this._selectionGeometry.height;

            if (sw > 10 && sh > 10) {
                const r = 16;
                const waveCos = Math.cos(this._angle);
                const waveSin = Math.sin(this._angle);
                const centerX = sx + sw / 2;
                const centerY = sy + sh / 2;
                const radiusX = Math.max(sw / 1.4, 20);
                const radiusY = Math.max(sh / 1.4, 20);
                const waveFactor = 0.5 + 0.5 * Math.sin(this._angle * 2.0);

                // Outward localized wave bloom layer
                const bloomPat = new Cairo.LinearGradient(
                    centerX + waveCos * radiusX,
                    centerY + waveSin * radiusY,
                    centerX - waveCos * radiusX,
                    centerY - waveSin * radiusY
                );
                bloomPat.addColorStopRGBA(0.00, 0.486, 0.086, 0.431, 0.55 * waveFactor); // #7c166e Magenta
                bloomPat.addColorStopRGBA(0.40, 0.118, 0.455, 0.984, 0.65 * waveFactor); // #1e74fb Electric Blue
                bloomPat.addColorStopRGBA(0.75, 0.66, 0.33, 0.97, 0.55 * waveFactor);   // #a855f7 Purple
                bloomPat.addColorStopRGBA(1.00, 0.043, 0.082, 0.200, 0.20);              // #0b1533 Midnight Navy

                cr.setSource(bloomPat);
                _roundedRect(cr, sx - 6, sy - 6, sw + 12, sh + 12, r + 2);
                cr.setLineWidth(14 + 6 * waveFactor);
                cr.stroke();

                // Dynamic Rotating Core Border
                const corePat = new Cairo.LinearGradient(
                    centerX + waveCos * radiusX,
                    centerY + waveSin * radiusY,
                    centerX - waveCos * radiusX,
                    centerY - waveSin * radiusY
                );
                corePat.addColorStopRGBA(0.00, 0.486, 0.086, 0.431, 0.98); // #7c166e
                corePat.addColorStopRGBA(0.35, 0.118, 0.455, 0.984, 0.98); // #1e74fb
                corePat.addColorStopRGBA(0.70, 0.66, 0.33, 0.97, 0.98);   // #a855f7
                corePat.addColorStopRGBA(1.00, 0.22, 0.74, 0.97, 0.98);   // #38bdf8

                cr.setSource(corePat);
                _roundedRect(cr, sx, sy, sw, sh, r);
                cr.setLineWidth(2.6 + 0.8 * waveFactor);
                cr.stroke();
            }
        }

        // 2. Render OCR Highlighted Boxes over detected words
        const shadow = [0, 0, 0, this._style.shadowOpacity];
        for (const box of this._boxes) {
            const x = box.x - this._style.padding;
            const y = box.y - this._style.padding;
            const width = box.width + this._style.padding * 2;
            const height = box.height + this._style.padding * 2;
            const radius = Math.min(this._style.radius, width / 2, height / 2);

            cr.setSourceRGBA(...shadow);
            _roundedRect(cr, x, y + 2, width, height, radius + 1);
            cr.fill();

            cr.setSourceRGBA(...this._style.fill);
            _roundedRect(cr, x, y, width, height, radius);
            cr.fillPreserve();

            cr.setSourceRGBA(0.66, 0.33, 0.97, 0.75);
            cr.setLineWidth(this._style.borderWidth);
            cr.stroke();

            cr.setSourceRGBA(...this._style.glow);
            cr.setLineWidth(1);
            cr.moveTo(x + radius, y + 1.5);
            cr.lineTo(x + width - radius, y + 1.5);
            cr.stroke();
        }

        cr.$dispose();
    }
});

export class ScreenshotOCRController {
    constructor(settings = null, showMessage = null) {
        this._settings = settings;
        this._showMessage = showMessage;
        this._overlay = null;
        this._hitboxLayer = null;
        this._copyMenu = null;
        this._copyButton = null;
        this._searchButton = null;
        this._activeBoxText = '';
        this._selectionBoxes = [];
        this._runId = 0;
        this._subprocess = null;
        this._selectionKey = null;
        this._settingsChangedId = 0;
        this._style = DEFAULT_STYLE;
        this._ocrConfig = DEFAULT_OCR;

        if (this._settings) {
            this._reloadSettings();
            this._settingsChangedId = this._settings.connect('changed', () => {
                this._reloadSettings();

                if (this._overlay)
                    this._overlay.setStyle(this._style);

                if (!this._ocrConfig.enabled)
                    this.reset();
            });
        }
    }

    destroy() {
        if (this._settings && this._settingsChangedId) {
            this._settings.disconnect(this._settingsChangedId);
            this._settingsChangedId = 0;
        }

        this.reset();

        if (this._overlay) {
            try {
                this._overlay.destroy();
            } catch (_e) {
            }
            this._overlay = null;
        }

        if (this._hitboxLayer) {
            // The screenshot UI may already have disposed these actors when it
            // closed, so destroying them defensively must never throw here.
            for (const actor of [this._copyButton, this._searchButton, this._copyMenu, this._hitboxLayer]) {
                try {
                    actor?.destroy();
                } catch (_e) {
                }
            }
            this._copyButton = null;
            this._searchButton = null;
            this._copyMenu = null;
            this._hitboxLayer = null;
        }
    }

    reset() {
        this._runId++;
        this._cancelActiveSubprocess();
        this._selectionBoxes = [];
        this._selectionKey = null;

        if (this._overlay) {
            this._overlay.setBoxes([]);
            this._overlay.setSelectionGeometry(null);
        }

        this._rebuildHitboxes([], null);
        this._hideCopyMenu();
    }

    ensureAttached(ui) {
        if (this._overlay && this._hitboxLayer)
            return;

        if (!this._overlay) {
            this._overlay = new OCRHighlightOverlay();
            this._overlay.add_constraint(new Clutter.BindConstraint({
                source: global.stage,
                coordinate: Clutter.BindCoordinate.ALL,
            }));
            this._overlay.set_size(global.stage.width, global.stage.height);
            this._overlay.setStyle(this._style);

            ui.insert_child_above(this._overlay, ui._areaSelector);
        }

        if (!this._hitboxLayer) {
            this._hitboxLayer = new St.Widget({
                reactive: false,
                x_expand: true,
                y_expand: true,
            });
            this._hitboxLayer.add_constraint(new Clutter.BindConstraint({
                source: global.stage,
                coordinate: Clutter.BindCoordinate.ALL,
            }));

            this._copyMenu = new St.BoxLayout({
                orientation: Clutter.Orientation.HORIZONTAL,
                visible: false,
                reactive: true,
                style: `
                    background-color: rgba(22, 24, 30, 0.94);
                    border: 1px solid rgba(168, 85, 247, 0.4);
                    border-radius: 9999px;
                    padding: 4px 8px;
                    spacing: 6px;
                    color: #f3f4f6;
                `,
            });
            this._copyButton = new St.Button({
                label: `📋 ${_('Copy')}`,
                can_focus: true,
                y_align: Clutter.ActorAlign.CENTER,
                style: `
                    background-color: rgba(99, 102, 241, 0.35);
                    border: 1px solid rgba(168, 85, 247, 0.5);
                    border-radius: 9999px;
                    padding: 4px 12px;
                    font-weight: 600;
                    color: white;
                `,
            });
            this._copyButton.connect('clicked', () => {
                this._copyActiveBoxText();
                this._copyButton.label = `✓ ${_('Copied')}`;
                GLib.timeout_add(GLib.PRIORITY_DEFAULT, 800, () => {
                    if (this._copyButton) this._copyButton.label = `📋 ${_('Copy')}`;
                    return GLib.SOURCE_REMOVE;
                });
            });

            this._searchButton = new St.Button({
                label: `🔍 ${_('Search')}`,
                can_focus: true,
                y_align: Clutter.ActorAlign.CENTER,
                style: `
                    background-color: rgba(255, 255, 255, 0.1);
                    border-radius: 9999px;
                    padding: 4px 10px;
                    font-weight: 600;
                    color: white;
                `,
            });
            this._searchButton.connect('clicked', () => {
                this._searchActiveBoxText();
            });

            this._copyMenu.add_child(this._copyButton);
            this._copyMenu.add_child(this._searchButton);
            this._hitboxLayer.add_child(this._copyMenu);

            ui.insert_child_above(this._hitboxLayer, this._overlay);
        }
    }

    async start(ui) {
        this.ensureAttached(ui);
        await this._runSelectionPass(ui);
    }

    async refineSelection(ui) {
        await this._runSelectionPass(ui);
    }

    refreshSelection(ui) {
        if (!this._overlay || !ui || !ui._selectionButton?.checked) {
            if (this._overlay) {
                this._overlay.setBoxes([]);
                this._overlay.setSelectionGeometry(null);
            }
            this._rebuildHitboxes([], null);
            return;
        }

        const selection = this._getSelectionGeometry(ui);
        this._overlay.set_size(global.stage.width, global.stage.height);
        this._overlay.setSelectionGeometry(selection);

        const selectionKey = this._makeSelectionKey(selection);
        if (!selectionKey || selectionKey !== this._selectionKey) {
            this._overlay.setBoxes([]);
            this._rebuildHitboxes([], null);
            return;
        }

        this._overlay.setBoxes(this._selectionBoxes);
        this._rebuildHitboxes(this._selectionBoxes, selection);
    }

    async _runSelectionPass(ui) {
        if (!this._ocrConfig.enabled)
            return;

        if (!GLib.find_program_in_path('tesseract'))
            return;

        if (!ui?._selectionButton?.checked)
            return;

        const selection = this._getSelectionGeometry(ui);
        const selectionKey = this._makeSelectionKey(selection);
        if (!selectionKey)
            return;

        if (selectionKey === this._selectionKey && this._selectionBoxes.length > 0) {
            this.refreshSelection(ui);
            return;
        }

        this.reset();
        const runId = this._runId;

        let capture = null;

        try {
            capture = await this._captureSelectionScreenshot(ui);
            if (!capture || runId !== this._runId)
                return;

            const tsv = await this._runTesseract(capture.path);
            if (runId !== this._runId)
                return;

            this._selectionBoxes = this._parseTsv(
                tsv,
                capture.coordinateScale,
                capture.offsetX,
                capture.offsetY,
                this._ocrConfig.confidence
            );
            this._selectionKey = selectionKey;
            this.refreshSelection(ui);
        } catch (e) {
            if (runId === this._runId)
                log('Shotzy OCR failed: ' + e.message);
        } finally {
            if (capture?.path)
                this._deleteFile(capture.path);
        }
    }

    _getSelectionGeometry(ui) {
        if (!ui?._selectionButton?.checked)
            return null;

        const geometry = ui._getSelectedGeometry(false);
        if (!geometry || geometry[2] <= 0 || geometry[3] <= 0)
            return null;

        const [x, y, width, height] = geometry;
        return {x, y, width, height};
    }

    async _captureSelectionScreenshot(ui) {
        const scaledGeometry = ui._getSelectedGeometry(true);
        const unscaledGeometry = ui._getSelectedGeometry(false);

        if (!scaledGeometry || !unscaledGeometry || scaledGeometry[2] <= 0 || scaledGeometry[3] <= 0)
            return null;

        return this._captureTextureRegion(ui, {
            scaledGeometry,
            unscaledOrigin: {x: unscaledGeometry[0], y: unscaledGeometry[1]},
            maxLongEdge: this._ocrConfig.maxEdge,
        });
    }

    async _captureTextureRegion(ui, {scaledGeometry, unscaledOrigin, maxLongEdge}) {
        const content = ui._stageScreenshot?.get_content();

        if (!content)
            throw new Error('Missing screenshot content');

        const texture = content.get_texture();
        if (!texture)
            throw new Error('Missing screenshot texture');

        const stream = Gio.MemoryOutputStream.new_resizable();
        const [x, y, width, height] = scaledGeometry;

        const pixbuf = await Shell.Screenshot.composite_to_stream(
            texture,
            x, y, width, height,
            ui._scale,
            null, 0, 0, 1,
            stream
        );
        stream.close(null);

        const path = GLib.build_filenamev([
            GLib.get_tmp_dir(),
            `shotzy_ocr_${Date.now()}_${GLib.uuid_string_random()}.bmp`,
        ]);

        const sourceWidth = pixbuf.get_width();
        const sourceHeight = pixbuf.get_height();
        const longEdge = Math.max(sourceWidth, sourceHeight);
        const resizeScale = longEdge > maxLongEdge
            ? maxLongEdge / longEdge
            : 1;

        let savedPixbuf = pixbuf;
        if (resizeScale < 1) {
            const scaledWidth = Math.max(1, Math.round(sourceWidth * resizeScale));
            const scaledHeight = Math.max(1, Math.round(sourceHeight * resizeScale));
            savedPixbuf = pixbuf.scale_simple(
                scaledWidth,
                scaledHeight,
                GdkPixbuf.InterpType.BILINEAR
            );
        }

        // Save as BMP (uncompressed) instead of PNG. The encode runs on the
        // shell's main thread, and a PNG encoder burns ~200-400 ms there while
        // tesseract is already saturating the CPU - which is what makes the
        // screenshot UI feel frozen. A BMP write is a few milliseconds.
        // tesseract does not read 32-bit BMP reliably, so flatten alpha to RGB.
        if (savedPixbuf && savedPixbuf.get_has_alpha()) {
            const flat = GdkPixbuf.Pixbuf.new(
                GdkPixbuf.Colorspace.RGB, false, 8,
                savedPixbuf.get_width(), savedPixbuf.get_height()
            );
            flat.fill(0xffffffff);
            savedPixbuf.composite(
                flat, 0, 0, savedPixbuf.get_width(), savedPixbuf.get_height(),
                0, 0, 1, 1, GdkPixbuf.InterpType.NEAREST, 255
            );
            savedPixbuf = flat;
        }

        const saved = savedPixbuf
            && (savedPixbuf.savev(path, 'bmp', [], []) || savedPixbuf.savev(path, 'png', [], []));
        if (!saved)
            throw new Error('Failed to save OCR screenshot');

        return {
            path,
            coordinateScale: ui._scale * resizeScale,
            offsetX: unscaledOrigin.x,
            offsetY: unscaledOrigin.y,
            sourceWidth,
            sourceHeight,
            ocrWidth: savedPixbuf.get_width(),
            ocrHeight: savedPixbuf.get_height(),
            resizeScale,
        };
    }

    async _runTesseract(imagePath) {
        this._cancelActiveSubprocess();

        const language = _buildTesseractLanguageArgument(this._ocrConfig.languages);
        const argv = ['tesseract', imagePath, 'stdout', '-l', language, '--psm', '11', 'tsv'];

        // Tesseract is linked against OpenMP and, left alone, spawns one worker
        // per logical CPU. On this class of machine that oversubscription is
        // pathological: it is slower *and* burns several times the CPU while
        // gnome-shell keeps compositing the screenshot, which is what freezes
        // the session. Cap the workers and run the OCR at low priority so the
        // desktop always wins; an idle machine still feeds it all spare cycles.
        const cores = (typeof GLib.get_num_processors === 'function')
            ? GLib.get_num_processors()
            : 4;
        const workers = Math.max(1, Math.min(2, Math.floor(cores / 2)));

        const launcher = new Gio.SubprocessLauncher({
            flags: Gio.SubprocessFlags.STDOUT_PIPE | Gio.SubprocessFlags.STDERR_PIPE,
        });
        launcher.setenv('OMP_THREAD_LIMIT', String(workers), true);
        launcher.setenv('OMP_NUM_THREADS', String(workers), true);

        const fullArgv = GLib.find_program_in_path('nice')
            ? ['nice', '-n', '19', ...argv]
            : argv;

        const subprocess = launcher.spawnv(fullArgv);
        this._subprocess = subprocess;

        let stdout;
        let stderr;
        try {
            [, stdout, stderr] = await new Promise((resolve, reject) => {
                subprocess.communicate_utf8_async(null, null, (_proc, res) => {
                    try {
                        resolve(subprocess.communicate_utf8_finish(res));
                    } catch (e) {
                        reject(e);
                    }
                });
            });
        } finally {
            if (this._subprocess === subprocess)
                this._subprocess = null;
        }

        if (!subprocess.get_successful()) {
            const message = stderr?.trim() || `tesseract exited with ${subprocess.get_exit_status()}`;
            throw new Error(message);
        }

        return stdout ?? '';
    }

    _parseTsv(tsv, scale, offsetX = 0, offsetY = 0, minConfidence = this._ocrConfig.confidence) {
        const boxes = [];
        const lines = tsv.split('\n');

        for (let i = 1; i < lines.length; i++) {
            const line = lines[i].trimEnd();
            if (!line)
                continue;

            const columns = line.split('\t');
            if (columns.length < 12)
                continue;

            const level = Number.parseInt(columns[0], 10);
            const left = Number.parseInt(columns[6], 10);
            const top = Number.parseInt(columns[7], 10);
            const width = Number.parseInt(columns[8], 10);
            const height = Number.parseInt(columns[9], 10);
            const confidence = Number.parseFloat(columns[10]);
            const text = columns.slice(11).join('\t').trim();

            if (level !== 5 || !text || confidence < minConfidence)
                continue;

            boxes.push({
                x: offsetX + left / scale,
                y: offsetY + top / scale,
                width: width / scale,
                height: height / scale,
                text,
            });
        }

        return boxes;
    }

    _makeSelectionKey(selection) {
        if (!selection)
            return null;

        return [
            Math.round(selection.x),
            Math.round(selection.y),
            Math.round(selection.width),
            Math.round(selection.height),
        ].join(':');
    }

    _deleteFile(path) {
        try {
            GLib.unlink(path);
        } catch (e) {
            log(`Failed to delete OCR temp file ${path}: ${e.message}`);
        }
    }

    _rebuildHitboxes(boxes, selection = null) {
        if (!this._hitboxLayer)
            return;

        this._hideCopyMenu();

        if (boxes.length === 0 || !selection)
            return;

        let fullText = '';
        let lastBox = null;
        for (const box of boxes) {
            if (lastBox) {
                if (box.y - lastBox.y > lastBox.height * 0.5) {
                    fullText += '\n';
                } else {
                    fullText += ' ';
                }
            }
            fullText += box.text;
            lastBox = box;
        }
        this._activeBoxText = fullText;

        this._showCopyMenu(selection);
    }

    copySelectionText() {
        if (!this._activeBoxText) {
            if (this._showMessage)
                this._showMessage(_('No text detected in selection'));
            return false;
        }

        const clipboard = St.Clipboard.get_default();
        clipboard.set_text(St.ClipboardType.CLIPBOARD, this._activeBoxText);
        clipboard.set_text(St.ClipboardType.PRIMARY, this._activeBoxText);
        if (this._showMessage)
            this._showMessage(_('Text copied to clipboard'));
        return true;
    }

    _showCopyMenu(selection) {
        // Floating overlay menu disabled in favor of main panel button
        return;
    }

    _hideCopyMenu() {
        if (this._copyMenu)
            this._copyMenu.visible = false;
    }

    _copyActiveBoxText() {
        if (!this._activeBoxText)
            return;

        // Copy OCR text for immediate paste.
        const clipboard = St.Clipboard.get_default();
        clipboard.set_text(St.ClipboardType.CLIPBOARD, this._activeBoxText);
        clipboard.set_text(St.ClipboardType.PRIMARY, this._activeBoxText);
        this._hideCopyMenu();
        if (this._showMessage)
            this._showMessage(_('Copied OCR text'));
        else
            Main.notify('Shotzy OCR', _('Copied OCR text'));

        if (this._ocrConfig.closeAfterCopy)
            Main.screenshotUI?.close();
    }

    _searchActiveBoxText() {
        if (!this._activeBoxText)
            return;

        const query = encodeURIComponent(this._activeBoxText);
        let url;
        
        switch (this._ocrConfig.searchEngine) {
        case 'bing':
            url = `https://www.bing.com/search?q=${query}`;
            break;
        case 'duckduckgo':
            url = `https://duckduckgo.com/?q=${query}`;
            break;
        case 'kagi':
            url = `https://kagi.com/search?q=${query}`;
            break;
        case 'google':
        default:
            url = `https://www.google.com/search?q=${query}`;
            break;
        }
        
        try {
            Gio.app_info_launch_default_for_uri(url, null);
            this._hideCopyMenu();
            Main.screenshotUI?.close();
        } catch (e) {
            log(`[Shotzy OCR] Failed to open search URL: ${e.message}`);
        }
    }

    _cancelActiveSubprocess() {
        if (!this._subprocess)
            return;

        try {
            this._subprocess.force_exit();
        } catch (_e) {
        }

        this._subprocess = null;
    }

    _reloadSettings() {
        if (!this._settings) {
            this._style = DEFAULT_STYLE;
            this._ocrConfig = DEFAULT_OCR;
            return;
        }

        this._style = {
            fill: _parseColorSetting(this._settings.get_string('highlight-fill-color'), DEFAULT_STYLE.fill),
            border: _parseColorSetting(this._settings.get_string('highlight-border-color'), DEFAULT_STYLE.border),
            shadowOpacity: _clamp(this._settings.get_double('highlight-shadow-opacity'), 0, 0.75),
            glow: DEFAULT_STYLE.glow,
            radius: _clamp(this._settings.get_int('highlight-radius'), 0, 24),
            padding: _clamp(this._settings.get_int('highlight-padding'), 0, 24),
            borderWidth: _clamp(this._settings.get_double('highlight-border-width'), 0.5, 8),
        };

        this._ocrConfig = {
            enabled: this._settings.get_boolean('ocr-enabled'),
            confidence: _clamp(this._settings.get_int('selection-confidence'), 0, 99),
            maxEdge: _clamp(this._settings.get_int('selection-max-edge'), 800, 4096),
            languages: _normalizeLanguageSelection(this._settings.get_strv('ocr-languages')),
            searchEngine: this._settings.get_string('search-engine') || 'google',
            closeAfterCopy: this._settings.get_boolean('close-after-copy'),
        };
    }
}

function _roundedRect(cr, x, y, width, height, radius) {
    cr.newSubPath();
    cr.arc(x + width - radius, y + radius, radius, -Math.PI / 2, 0);
    cr.arc(x + width - radius, y + height - radius, radius, 0, Math.PI / 2);
    cr.arc(x + radius, y + height - radius, radius, Math.PI / 2, Math.PI);
    cr.arc(x + radius, y + radius, radius, Math.PI, Math.PI * 3 / 2);
    cr.closePath();
}

function _parseColorSetting(value, fallback) {
    const parts = value.split(',').map(Number.parseFloat);
    if (parts.length !== 4 || !parts.every(Number.isFinite))
        return fallback;

    return [
        _clamp(parts[0], 0, 1),
        _clamp(parts[1], 0, 1),
        _clamp(parts[2], 0, 1),
        _clamp(parts[3], 0, 1),
    ];
}

function _buildTesseractLanguageArgument(languages) {
    return _normalizeLanguageSelection(languages, _listInstalledTesseractLanguages()).join('+');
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
            if (/^[A-Za-z0-9_]+$/.test(code))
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
    const installed = installedLanguages?.length > 0 ? new Set(installedLanguages) : null;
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

    const fallback = DEFAULT_OCR.languages.find(language => !installed || installed.has(language));
    if (fallback)
        return [fallback];

    return installedLanguages?.length > 0 ? [installedLanguages[0]] : [...DEFAULT_OCR.languages];
}

function _clamp(value, min, max) {
    return Math.max(min, Math.min(max, value));
}
