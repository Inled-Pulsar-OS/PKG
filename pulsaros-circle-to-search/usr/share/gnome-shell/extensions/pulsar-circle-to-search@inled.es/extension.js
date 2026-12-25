import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import GObject from 'gi://GObject';
import St from 'gi://St';
import Shell from 'gi://Shell';
import Clutter from 'gi://Clutter';

import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import { Extension, gettext as _ } from 'resource:///org/gnome/shell/extensions/extension.js';
import { GestureEngine, GESTURE_CIRCLES, GESTURE_SHAKE } from './gestures.js';
import { CursorFinder } from './cursorFinder.js';

import { ScreenshotOCRController } from './ocr.js';
import { LensUploader } from './uploader.js';

const Tooltip = GObject.registerClass(
class Tooltip extends St.Label {
    _init(widget, text) {
        super._init({
            text,
            style_class: 'screenshot-ui-tooltip',
            visible: false,
        });

        this._widget = widget;

        // Auto-disconnect tooltip signals with connectObject.
        widget.connectObject('notify::hover', () => {
            if (widget.hover)
                this._show(widget);
            else
                this._hide();
        }, this);

        // Destroy tooltip when its owner disappears.
        widget.connectObject('destroy', () => this.destroy(), this);
    }

    _show(widget) {
        // Use transition delay, not timeout source.
        const extents = widget.get_transformed_extents();
        const x = Math.floor(extents.get_x() + (extents.get_width() - this.width) / 2);
        const y = extents.get_y() + extents.get_height() + 6;

        this.remove_all_transitions();
        this.set_position(x, y);
        this.opacity = 0;
        this.show();
        this.ease({
            opacity: 255,
            delay: 500,
            duration: 120,
            mode: Clutter.AnimationMode.EASE_OUT_QUAD,
        });
    }

    _hide() {
        this.remove_all_transitions();
        this.hide();
    }

    vfunc_destroy() {
        this._hide();
        this._widget = null;

        super.vfunc_destroy();
    }
});

export default class ShotzyExtension extends Extension {
    enable() {
        this._settings = this.getSettings();
        this._uploader = new LensUploader();
        this._ocrController = new ScreenshotOCRController(
            this._settings,
            text => this._showScreenshotMessage(text)
        );
        this._lensButtonClickedId = 0;
        this._sayriButtonClickedId = 0;
        this._qrButtonClickedId = 0;
        this._settingsChangedId = 0;
        this._uiOpenOriginal = null;
        this._areaSelectorUpdateOriginal = null;
        this._uiClosedId = 0;
        this._areaSelectorDragEndedId = 0;
        this._tooltips = [];
        this._overlayMessage = null;
        this._overlayMessageTimeoutId = 0;
        this._areaSelectorSetCursorTypeOriginal = null;
        this._capturedEventId = 0;
        this._engine = null;
        this._finder = null;
        this._buttonsDown = false;
        this._lastShakeUs = 0;

        this._setupGestures();
        this._hookScreenshotUI();
        this._injectLensButton();
        this._settingsChangedId = this._settings.connect('changed', (_settings, key) => {
            if (key === 'show-google-lens-button' || key === 'show-qr-button')
                this._syncActionButtons();
            else if (['shake-enabled', 'shake-sensitivity', 'draw-enabled', 'draw-circles'].includes(key))
                this._setupGestures();
        });
    }

    // Pointer gestures. They are driven by the stage's motion events, so nothing runs
    // (no timer, no polling) while the pointer rests. See gestures.js for the recognisers.
    //
    //   Shake to find : shake the pointer quickly, its cursor grows for a moment.
    //   Draw to Search: draw circles with the pointer several times in a row, the
    //                   screenshot / search overlay opens.
    _setupGestures() {
        this._teardownGestures();

        const settings = this._settings;
        if (!settings)
            return;

        const shakeOn = settings.get_boolean('shake-enabled');
        const drawOn = settings.get_boolean('draw-enabled');
        if (!shakeOn && !drawOn)
            return;

        // Sensitivity: 1 = hard to trigger, 10 = a light shake is enough.
        const sens = Math.min(10, Math.max(1, settings.get_int('shake-sensitivity')));
        let screenWidth = 1920;
        try {
            const geom = global.display.get_monitor_geometry(global.display.get_current_monitor());
            if (geom?.width)
                screenWidth = geom.width;
        } catch (e) {}

        this._engine = new GestureEngine({
            shake: {
                reversals: sens >= 8 ? 3 : sens >= 5 ? 4 : 5,
                windowMs: 600 + sens * 40,
                minStroke: Math.max(40, Math.round(screenWidth * (0.06 - 0.003 * sens))),
            },
            circle: {
                turns: Math.min(4, Math.max(2, settings.get_int('draw-circles'))),
            },
        });
        this._engine.shakeEnabled = shakeOn;
        this._engine.circleEnabled = drawOn;

        if (shakeOn) {
            this._finder = new CursorFinder(
                () => (GLib.get_monotonic_time() - this._lastShakeUs) < 380000);
        }

        const buttonMask = Clutter.ModifierType.BUTTON1_MASK | Clutter.ModifierType.BUTTON2_MASK |
            Clutter.ModifierType.BUTTON3_MASK;

        this._capturedEventId = global.stage.connect('captured-event', (_stage, event) => {
            if (event.type() !== Clutter.EventType.MOTION)
                return Clutter.EVENT_PROPAGATE;

            const engine = this._engine;
            if (!engine)
                return Clutter.EVENT_PROPAGATE;

            // Dragging, selecting or painting is never a gesture.
            if (event.get_state() & buttonMask) {
                if (!this._buttonsDown) {
                    this._buttonsDown = true;
                    engine.reset();
                    this._finder?.hide();
                }
                return Clutter.EVENT_PROPAGATE;
            }
            this._buttonsDown = false;

            const t = event.get_time();
            if (!engine.wants(t))
                return Clutter.EVENT_PROPAGATE;

            if (this._gesturesBlocked()) {
                engine.reset();
                return Clutter.EVENT_PROPAGATE;
            }

            const [x, y] = event.get_coords();
            if (this._finder?.visible)
                this._finder.follow(x, y);

            const gesture = engine.push(t, x, y);
            if (gesture === GESTURE_SHAKE) {
                this._lastShakeUs = GLib.get_monotonic_time();
                if (this._finder && !this._finder.showing)
                    this._finder.show(x, y, this._settings.get_double('shake-size'));
            } else if (gesture === GESTURE_CIRCLES) {
                this._openSearch();
            }
            return Clutter.EVENT_PROPAGATE;
        });
    }

    _teardownGestures() {
        if (this._capturedEventId) {
            try {
                global.stage.disconnect(this._capturedEventId);
            } catch (e) {}
            this._capturedEventId = 0;
        }
        this._finder?.destroy();
        this._finder = null;
        this._engine = null;
        this._buttonsDown = false;
    }

    _gesturesBlocked() {
        try {
            if (Main.screenshotUI?._isOpen || Main.overview?.visible || Main.sessionMode?.isLocked)
                return true;
            // Menus, dialogs and drags hold a modal grab.
            if (Main.modalCount > 0)
                return true;
        } catch (e) {}
        return false;
    }

    _openSearch() {
        try {
            if (this._settings.get_boolean('draw-ignore-fullscreen')) {
                const focus = global.display.focus_window;
                if (focus?.is_fullscreen())
                    return;
            }
            this._finder?.hide();
            if (Main.screenshotUI && !Main.screenshotUI._isOpen)
                Main.screenshotUI.open();
        } catch (e) {
            console.warn(`[Draw to Search] could not open the overlay: ${e.message}`);
        }
    }

    disable() {
        this._teardownGestures();

        const ui = Main.screenshotUI;
        
        if (ui) {
            if (this._uiClosedId) {
                ui.disconnect(this._uiClosedId);
                this._uiClosedId = 0;
            }
            if (ui._areaSelector && this._areaSelectorDragEndedId) {
                ui._areaSelector.disconnect(this._areaSelectorDragEndedId);
                this._areaSelectorDragEndedId = 0;
            }
            this._unhookScreenshotUI(ui);
        }

        if (this._lensWrapper) {
            if (ui && ui._panel) {
                ui._panel.remove_child(this._lensWrapper);
                
                if (ui._typeButtonContainer && ui._bottomRowContainer) {
                    if (this._lensInnerVBox) {
                        this._lensInnerVBox.remove_child(ui._typeButtonContainer);
                        this._lensInnerVBox.remove_child(ui._bottomRowContainer);
                    }
                    ui._panel.add_child(ui._typeButtonContainer);
                    ui._panel.add_child(ui._bottomRowContainer);
                }
            }
            this._lensInnerVBox?.destroy();
            this._lensInnerVBox = null;
            this._lensSideBox?.destroy();
            this._lensSideBox = null;
            this._lensWrapper.destroy();
            this._lensWrapper = null;
        }

        if (this._sayriButton) {
            if (this._sayriButtonClickedId) {
                this._sayriButton.disconnect(this._sayriButtonClickedId);
                this._sayriButtonClickedId = 0;
            }
            this._sayriButton.destroy();
            this._sayriButton = null;
        }

        if (this._lensButton) {
            if (this._lensButtonClickedId) {
                this._lensButton.disconnect(this._lensButtonClickedId);
                this._lensButtonClickedId = 0;
            }
            this._lensButton.destroy();
            this._lensButton = null;
        }

        if (this._copyTextButton) {
            if (this._copyTextButtonClickedId) {
                this._copyTextButton.disconnect(this._copyTextButtonClickedId);
                this._copyTextButtonClickedId = 0;
            }
            this._copyTextButton.destroy();
            this._copyTextButton = null;
        }

        if (this._qrButton) {
            if (this._qrButtonClickedId) {
                this._qrButton.disconnect(this._qrButtonClickedId);
                this._qrButtonClickedId = 0;
            }
            this._qrButton.destroy();
            this._qrButton = null;
        }

        if (this._tooltips) {
            this._tooltips.forEach(t => {
                try {
                    t.destroy();
                } catch (e) {}
            });
            this._tooltips = [];
        }

        this._destroyOverlayMessage();

        if (this._settings && this._settingsChangedId) {
            this._settings.disconnect(this._settingsChangedId);
            this._settingsChangedId = 0;
        }

        this._ocrController?.destroy();
        this._ocrController = null;
        this._settings = null;
        this._uploader = null;
    }

    _hookScreenshotUI() {
        const ui = Main.screenshotUI;
        if (!ui)
            return;

        this._ocrController.ensureAttached(ui);

        if (!this._uiOpenOriginal) {
            this._uiOpenOriginal = ui.open;
            ui.open = async (...args) => {
                const result = await this._uiOpenOriginal.apply(ui, args);

                // Ensure pointer inclusion is enabled by default so screenshot always captures cursor
                if (ui._showPointerButton && !ui._showPointerButton.checked) {
                    ui._showPointerButton.checked = true;
                }

                // The area selector may only be created on first open.
                this._patchAreaSelectorCursor(ui);

                this._ocrController.ensureAttached(ui);
                if (ui._selectionButton?.checked) {
                    this._ocrController.start(ui).catch(e => {
                        log(`Shotzy: OCR start failed: ${e.message}`);
                    });
                } else {
                    this._ocrController.reset();
                }

                return result;
            };
        }

        if (ui._areaSelector && !this._areaSelectorUpdateOriginal) {
            this._areaSelectorUpdateOriginal = ui._areaSelector._updateSelectionRect;
            ui._areaSelector._updateSelectionRect = (...args) => {
                const result = this._areaSelectorUpdateOriginal.apply(ui._areaSelector, args);
                this._ocrController.refreshSelection(ui);
                return result;
            };
        }

        if (!this._uiClosedId) {
            this._uiClosedId = ui.connect('closed', () => {
                this._ocrController.reset();
            });
        }

        if (ui._areaSelector && !this._areaSelectorDragEndedId) {
            this._areaSelectorDragEndedId = ui._areaSelector.connect('drag-ended', () => {
                this._ocrController.refineSelection(ui).catch(e => {
                    log(`Shotzy: OCR selection refine failed: ${e.message}`);
                });
            });
        }

        this._patchAreaSelectorCursor(ui);
    }

    _unhookScreenshotUI(ui) {
        if (this._areaSelectorSetCursorTypeOriginal) {
            if (ui._areaSelector) {
                try {
                    delete ui._areaSelector.set_cursor_type;
                } catch (_e) {
                    ui._areaSelector.set_cursor_type = this._areaSelectorSetCursorTypeOriginal;
                }
            }
            this._areaSelectorSetCursorTypeOriginal = null;
        }

        if (this._uiOpenOriginal) {
            ui.open = this._uiOpenOriginal;
            this._uiOpenOriginal = null;
        }
        if (ui._areaSelector && this._areaSelectorUpdateOriginal) {
            ui._areaSelector._updateSelectionRect = this._areaSelectorUpdateOriginal;
            this._areaSelectorUpdateOriginal = null;
        }
    }

    _patchAreaSelectorCursor(ui) {
        if (!ui)
            return;

        const areaSelector = ui._areaSelector;

        if (areaSelector) {
            if (this._areaSelectorSetCursorTypeOriginal === null) {
                try {
                    this._areaSelectorSetCursorTypeOriginal = areaSelector.set_cursor_type;
                } catch (_e) {
                    this._areaSelectorSetCursorTypeOriginal = null;
                }
            }

            try {
                areaSelector.set_cursor_type = (type) => {
                    // GNOME Shell 51 uses CROSSHAIR outside selection; use CELL instead.
                    if (type === Clutter.CursorType.CROSSHAIR)
                        type = Clutter.CursorType.CELL;
                    if (this._areaSelectorSetCursorTypeOriginal)
                        this._areaSelectorSetCursorTypeOriginal.call(areaSelector, type);
                    else
                        Clutter.Actor.prototype.set_cursor_type.call(areaSelector, type);
                };
            } catch (_e) {
                // Ignore if we can't patch.
            }
        }

        try {
            const proto = areaSelector ? Object.getPrototypeOf(areaSelector) : null;
            if (proto && !proto._gnome51CrosshairPatched) {
                const orig = proto.set_cursor_type || Clutter.Actor.prototype.set_cursor_type;
                proto.set_cursor_type = function(type) {
                    if (type === Clutter.CursorType.CROSSHAIR)
                        type = Clutter.CursorType.CELL;
                    return orig.call(this, type);
                };
                proto._gnome51CrosshairPatched = true;
            }
        } catch (_e) {}
    }

    _injectLensButton() {
        const ui = Main.screenshotUI;
        if (!ui || !ui._panel) return;

        if (!this._actionsRow) {
            this._actionsRow = new St.BoxLayout({
                style_class: 'screenshot-ui-actions-row',
                orientation: Clutter.Orientation.HORIZONTAL,
                x_align: Clutter.ActorAlign.CENTER,
                y_align: Clutter.ActorAlign.CENTER,
                style: `
                    margin-top: 14px;
                    spacing: 16px;
                    padding: 6px 14px;
                    background-color: rgba(255, 255, 255, 0.05);
                    border: 1px solid rgba(255, 255, 255, 0.08);
                    border-radius: 9999px;
                `,
            });
        }

        // 1. Sayri Button (Clean PNG, large size)
        if (!this._sayriButton) {
            let iconChild;
            const sayriPng = '/usr/share/icons/hicolor/48x48/apps/sayri-tray.png';
            if (GLib.file_test(sayriPng, GLib.FileTest.EXISTS)) {
                iconChild = new St.Icon({
                    gicon: Gio.FileIcon.new(Gio.File.new_for_path(sayriPng)),
                    icon_size: 28,
                });
            } else {
                iconChild = new St.Icon({
                    icon_name: 'starred-symbolic',
                    icon_size: 28,
                });
            }

            this._sayriButton = new St.Button({
                style_class: 'screenshot-ui-show-pointer-button',
                child: iconChild,
                can_focus: true,
                style: 'padding: 8px 16px; min-width: 48px; min-height: 48px;',
            });
            this._sayriButtonClickedId = this._sayriButton.connect('clicked', () => {
                this._handleSayriClick().catch(e => {
                    log(`Shotzy Sayri error: ${e.message}`);
                });
            });
            this._actionsRow.add_child(this._sayriButton);

            const sayriTooltip = new Tooltip(this._sayriButton, _('Ask Sayri'));
            ui.add_child(sayriTooltip);
            this._tooltips.push(sayriTooltip);
        }

        // 2. Google Search Button (Colorful Google logo, large size)
        if (!this._lensButton) {
            let googleIconChild;
            const googleSvg = '/usr/share/icons/hicolor/scalable/apps/goa-account-google.svg';
            if (GLib.file_test(googleSvg, GLib.FileTest.EXISTS)) {
                googleIconChild = new St.Icon({
                    gicon: Gio.FileIcon.new(Gio.File.new_for_path(googleSvg)),
                    icon_size: 28,
                });
            } else {
                googleIconChild = new St.Icon({
                    icon_name: 'system-search-symbolic',
                    icon_size: 28,
                });
            }

            this._lensButton = new St.Button({
                style_class: 'screenshot-ui-show-pointer-button',
                child: googleIconChild,
                can_focus: true,
                style: 'padding: 8px 16px; min-width: 48px; min-height: 48px;',
            });
            this._lensButtonClickedId = this._lensButton.connect('clicked', () => {
                this._handleLensClick().catch(e => {
                    log(`Shotzy Search error: ${e.message}`);
                });
            });
            this._actionsRow.add_child(this._lensButton);

            const lensTooltip = new Tooltip(this._lensButton, _('Search with Google'));
            ui.add_child(lensTooltip);
            this._tooltips.push(lensTooltip);
        }

        // 3. Copy OCR Text Button (Large size)
        if (!this._copyTextButton) {
            this._copyTextButton = new St.Button({
                style_class: 'screenshot-ui-show-pointer-button',
                child: new St.Icon({
                    icon_name: 'edit-copy-symbolic',
                    icon_size: 28,
                }),
                can_focus: true,
                style: 'padding: 8px 16px; min-width: 48px; min-height: 48px;',
            });
            this._copyTextButtonClickedId = this._copyTextButton.connect('clicked', () => {
                this._ocrController?.copySelectionText();
            });
            this._actionsRow.add_child(this._copyTextButton);

            const copyTooltip = new Tooltip(this._copyTextButton, _('Copy Text'));
            ui.add_child(copyTooltip);
            this._tooltips.push(copyTooltip);
        }

        if (this._actionsRow.get_parent() !== ui._panel) {
            ui._panel.add_child(this._actionsRow);
        }

        this._syncActionButtons();
    }

    _syncActionButtons() {
        const ui = Main.screenshotUI;
        if (!ui || !ui._panel)
            return;

        this._ensureButtonsAttached(ui);

        if (this._sayriButton) {
            this._sayriButton.visible = true;
            this._sayriButton.reactive = true;
            this._sayriButton.can_focus = true;
        }

        if (this._lensButton) {
            this._lensButton.visible = true;
            this._lensButton.reactive = true;
            this._lensButton.can_focus = true;
        }

        if (this._copyTextButton) {
            this._copyTextButton.visible = true;
            this._copyTextButton.reactive = true;
            this._copyTextButton.can_focus = true;
        }
    }

    _ensureButtonsAttached(ui) {
        if (this._actionsRow && this._actionsRow.get_parent() !== ui._panel) {
            ui._panel.add_child(this._actionsRow);
        }

        if (this._sayriButton && this._sayriButton.get_parent() !== this._actionsRow)
            this._actionsRow.add_child(this._sayriButton);

        if (this._lensButton && this._lensButton.get_parent() !== this._actionsRow)
            this._actionsRow.add_child(this._lensButton);

        if (this._copyTextButton && this._copyTextButton.get_parent() !== this._actionsRow)
            this._actionsRow.add_child(this._copyTextButton);
    }

    _ensureQrLayout(ui) {
        if (this._lensWrapper)
            return;

        this._lensWrapper = new Clutter.Actor({
            layout_manager: new Clutter.BoxLayout({
                orientation: Clutter.Orientation.HORIZONTAL,
            }),
        });

        this._lensInnerVBox = new Clutter.Actor({
            layout_manager: new Clutter.BoxLayout({
                orientation: Clutter.Orientation.VERTICAL,
            }),
        });

        this._lensSideBox = new St.BoxLayout({
            orientation: Clutter.Orientation.VERTICAL,
            y_align: Clutter.ActorAlign.CENTER,
        });
        this._lensSideBox.set_style('margin-left: 16px; padding-left: 16px; border-left: 1px solid rgba(255,255,255,0.2);');

        this._lensSideBox.add_child(this._qrButton);

        const typeContainer = ui._typeButtonContainer;
        const bottomContainer = ui._bottomRowContainer;

        if (typeContainer && bottomContainer) {
            ui._panel.remove_child(typeContainer);
            ui._panel.remove_child(bottomContainer);

            this._lensInnerVBox.add_child(typeContainer);
            this._lensInnerVBox.add_child(bottomContainer);

            this._lensWrapper.add_child(this._lensInnerVBox);
            this._lensWrapper.add_child(this._lensSideBox);

            ui._panel.add_child(this._lensWrapper);
        }
    }

    _restoreDefaultLayout(ui) {
        if (!this._lensWrapper)
            return;

        if (ui._panel) {
            ui._panel.remove_child(this._lensWrapper);

            const typeContainer = ui._typeButtonContainer;
            const bottomContainer = ui._bottomRowContainer;

            if (typeContainer && bottomContainer) {
                if (this._lensInnerVBox) {
                    if (typeContainer.get_parent() === this._lensInnerVBox)
                        this._lensInnerVBox.remove_child(typeContainer);
                    if (bottomContainer.get_parent() === this._lensInnerVBox)
                        this._lensInnerVBox.remove_child(bottomContainer);
                }

                ui._panel.add_child(typeContainer);
                ui._panel.add_child(bottomContainer);
            }
        }

        if (this._qrButton && this._lensSideBox && this._qrButton.get_parent() === this._lensSideBox)
            this._lensSideBox.remove_child(this._qrButton);

        this._lensInnerVBox?.destroy();
        this._lensInnerVBox = null;
        this._lensSideBox?.destroy();
        this._lensSideBox = null;
        this._lensWrapper?.destroy();
        this._lensWrapper = null;
    }

    async _handleSayriClick() {
        const ui = Main.screenshotUI;

        const geometry = ui._getSelectedGeometry(true);
        if (!geometry || geometry[2] <= 0 || geometry[3] <= 0) {
            return;
        }
        const [x, y, w, h] = geometry;

        const content = ui._stageScreenshot?.get_content();
        if (!content) return;
        const texture = content.get_texture();

        const stream = Gio.MemoryOutputStream.new_resizable();
        try {
            const pixbuf = await Shell.Screenshot.composite_to_stream(
                texture,
                x, y, w, h,
                ui._scale,
                null, 0, 0, 1,
                stream
            );
            stream.close(null);

            ui.close();

            const filename = GLib.build_filenamev([GLib.get_tmp_dir(), `sayri_circle_${Date.now()}.png`]);
            if (pixbuf.savev(filename, 'png', [], [])) {
                Main.notify('Sayri', _('Opening Sayri with selection...'));
                Gio.Subprocess.new(
                    ['python3', '-c', `
import socket, os
from pathlib import Path
candidate_sockets = [
    Path.home() / '.local/share/sayri/sayri.sock',
    Path(f'/run/user/{os.getuid()}/sayri.sock'),
]
for s in candidate_sockets:
    if s.is_socket():
        try:
            c = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            c.connect(str(s))
            c.sendall(b'attach ${filename}\\n')
            c.recv(1024)
            c.close()
            break
        except Exception:
            pass
`],
                    Gio.SubprocessFlags.NONE
                );
            }
        } catch (e) {
            log(`Shotzy Sayri error: ${e.message}`);
            ui.close();
        }
    }

    async _handleLensClick() {
        const ui = Main.screenshotUI;

        const geometry = ui._getSelectedGeometry(true);
        if (!geometry || geometry[2] <= 0 || geometry[3] <= 0) {
            return;
        }
        const [x, y, w, h] = geometry;

        const content = ui._stageScreenshot?.get_content();
        if (!content) return;
        const texture = content.get_texture();

        const stream = Gio.MemoryOutputStream.new_resizable();
        
        try {
            const pixbuf = await Shell.Screenshot.composite_to_stream(
                texture,
                x, y, w, h,
                ui._scale,
                null, 0, 0, 1,
                stream
            );
            stream.close(null);

            ui.close();

            const filename = GLib.build_filenamev([GLib.get_tmp_dir(), `shotzy_${Date.now()}.png`]);
            
            if (pixbuf.savev(filename, 'png', [], [])) {
                Main.notify('Shotzy', _('Uploading screenshot...'));
                this._uploader.upload(filename).catch(e => {
                    log(`Shotzy upload error: ${e.message}`);
                    Main.notify('Shotzy', _('Upload failed: %s').format(e.message));
                });
            } else {
                if (GLib.file_test(filename, GLib.FileTest.EXISTS))
                    GLib.unlink(filename);
                Main.notify('Shotzy', _('Failed to prepare screenshot for upload.'));
            }
        } catch (e) {
            log(`Shotzy capture error: ${e.message}`);
            ui.close();
        }
    }

    async _handleQRClick() {
        const ui = Main.screenshotUI;
        if (!ui?._selectionButton?.checked) {
            Main.notify('Shotzy QR', _('Switch to selection mode to scan QR.'));
            return;
        }

        if (!GLib.find_program_in_path('zbarimg')) {
            return;
        }

        const geometry = ui._getSelectedGeometry(true);
        if (!geometry || geometry[2] <= 0 || geometry[3] <= 0) {
            return;
        }
        const [x, y, w, h] = geometry;

        const content = ui._stageScreenshot?.get_content();
        if (!content) return;
        const texture = content.get_texture();

        const stream = Gio.MemoryOutputStream.new_resizable();
        const filename = GLib.build_filenamev([GLib.get_tmp_dir(), `shotzy_qr_${Date.now()}.png`]);

        try {
            const pixbuf = await Shell.Screenshot.composite_to_stream(
                texture,
                x, y, w, h,
                ui._scale,
                null, 0, 0, 1,
                stream
            );

            stream.close(null);

            if (pixbuf.savev(filename, 'png', [], [])) {
                const subprocess = Gio.Subprocess.new(
                    ['zbarimg', '--quiet', '--raw', filename],
                    Gio.SubprocessFlags.STDOUT_PIPE | Gio.SubprocessFlags.STDERR_PIPE
                );

                const [stdout, stderr] = await new Promise((resolve, reject) => {
                    subprocess.communicate_utf8_async(null, null, (proc, res) => {
                        try {
                            const [, out, err] = proc.communicate_utf8_finish(res);
                            resolve([out, err]);
                        } catch (e) {
                            reject(e);
                        }
                    });
                });

                GLib.unlink(filename);

                const result = stdout ? stdout.trim() : null;
                if (result) {
                    // Copy decoded QR content for reuse.
                    const clipboard = St.Clipboard.get_default();
                    clipboard.set_text(St.ClipboardType.CLIPBOARD, result);
                    Main.notify('Shotzy QR', _('Content copied to clipboard.'));
                    ui.close();
                } else {
                    this._showScreenshotMessage(_('No QR code found in selection.'));
                }
            } else {
                if (GLib.file_test(filename, GLib.FileTest.EXISTS))
                    GLib.unlink(filename);
                this._showScreenshotMessage(_('Failed to prepare selection for scanning.'));
            }
        } catch (e) {
            log(`Shotzy QR scan error: ${e.message}`);
            if (GLib.file_test(filename, GLib.FileTest.EXISTS))
                GLib.unlink(filename);
            this._showScreenshotMessage(`QR scan failed: ${e.message}`);
        }
    }

    _showScreenshotMessage(text) {
        const ui = Main.screenshotUI;
        if (!ui)
            return;

        if (!this._overlayMessage) {
            this._overlayMessage = new St.Label({
                visible: false,
                opacity: 0,
                reactive: false,
                style: `
                    background-color: rgba(28, 30, 34, 0.96);
                    color: white;
                    padding: 10px 14px;
                    border-radius: 999px;
                    border: 1px solid rgba(255, 255, 255, 0.12);
                    font-weight: 600;
                `,
            });
        }

        if (this._overlayMessage.get_parent() !== ui) {
            this._overlayMessage.get_parent()?.remove_child(this._overlayMessage);
            ui.add_child(this._overlayMessage);
        }

        if (this._overlayMessageTimeoutId) {
            GLib.source_remove(this._overlayMessageTimeoutId);
            this._overlayMessageTimeoutId = 0;
        }

        this._overlayMessage.remove_all_transitions();
        this._overlayMessage.set_text(text);
        this._overlayMessage.opacity = 0;
        this._overlayMessage.show();

        const [, naturalWidth] = this._overlayMessage.get_preferred_width(-1);
        const [, naturalHeight] = this._overlayMessage.get_preferred_height(naturalWidth);
        const extents = ui._panel?.get_transformed_extents();
        const x = Math.max(12, Math.round((global.stage.width - naturalWidth) / 2));
        const y = extents
            ? Math.max(12, Math.round(extents.get_y() - naturalHeight - 16))
            : 24;

        this._overlayMessage.set_position(x, y);
        this._overlayMessage.ease({
            opacity: 255,
            duration: 120,
            mode: Clutter.AnimationMode.EASE_OUT_QUAD,
        });

        this._overlayMessageTimeoutId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 1800, () => {
            this._overlayMessageTimeoutId = 0;

            if (!this._overlayMessage)
                return GLib.SOURCE_REMOVE;

            this._overlayMessage.ease({
                opacity: 0,
                duration: 120,
                mode: Clutter.AnimationMode.EASE_OUT_QUAD,
                onComplete: () => this._overlayMessage?.hide(),
            });

            return GLib.SOURCE_REMOVE;
        });
    }

    _destroyOverlayMessage() {
        if (this._overlayMessageTimeoutId) {
            GLib.source_remove(this._overlayMessageTimeoutId);
            this._overlayMessageTimeoutId = 0;
        }

        if (this._overlayMessage) {
            this._overlayMessage.destroy();
            this._overlayMessage = null;
        }
    }
}
