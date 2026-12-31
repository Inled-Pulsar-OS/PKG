import Shell from 'gi://Shell';
import Clutter from 'gi://Clutter';
import St from 'gi://St';
import Meta from 'gi://Meta';
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import * as Background from 'resource:///org/gnome/shell/ui/background.js';
import * as Workspace from 'resource:///org/gnome/shell/ui/workspace.js';
import * as WorkspaceThumbnail from 'resource:///org/gnome/shell/ui/workspaceThumbnail.js';
import * as DND from 'resource:///org/gnome/shell/ui/dnd.js';
import { UnlockDialog } from 'resource:///org/gnome/shell/ui/unlockDialog.js';
import { Extension, gettext as _ } from 'resource:///org/gnome/shell/extensions/extension.js';

const BAR_HEIGHT = 172;
const THUMB_HEIGHT = 96;
const THUMB_PAD_TOP = 27;

function hexToColorArray(hex) {
    if (!hex || hex[0] !== '#') return [1, 1, 1];
    const r = parseInt(hex.slice(1, 3), 16) / 255;
    const g = parseInt(hex.slice(3, 5), 16) / 255;
    const b = parseInt(hex.slice(5, 7), 16) / 255;
    return [r, g, b];
}

export default class MissionControlOverviewExtension extends Extension {
    enable() {
        this._blurEffects = [];
        this._bgManagers = [];
        this._topSpacesGlass = null;
        this._addWorkspaceBtn = null;
        this._origUpdateShouldShow = null;
        this._origMaxThumbnailScale = undefined;
        this._origGestureBegin = null;
        this._childAddedId = 0;

        // 1. Full-screen wallpaper background manager (forces Mutter to clear framebuffer and redraw wallpaper)
        this._setupOverviewWallpaper();

        // 2. Spaces Bar across the top of the primary monitor (Liquid Glass vs Blur My Shell mode) + Add Workspace (+) Button
        this._setupTopSpacesBar();

        // 3. Patch ControlsManagerLayout so search is hidden, thumbnails are cleanly inside the top bar,
        // and open windows are spread out below the top bar
        this._patchControlsLayout();

        // 4. Disable App Grid swipe gesture in Overview (blocks swiping up into app drawer)
        this._patchTouchpadGesture();

        // 5. Hide Search Entry completely
        this._hideSearch();

        // 5. Setup Workspaces Shelf scaling and visibility
        this._setupSpacesShelf();

        // 5b. Make thumbnail activation always switch workspace and exit overview
        this._patchThumbnailActivate();

        // 6. Hide workspace card backgrounds so wallpaper is seamless
        this._setupOverviewBackground();

        // 7. Connect to overview showing/hiding to control Top Bar (Main.panel) visibility & bar geometry
        this._showingId = Main.overview.connect('showing', () => {
            this._onOverviewShowing();
        });

        this._hidingId = Main.overview.connect('hiding', () => {
            this._onOverviewHiding();
        });

        this._monitorsChangedId = Main.layoutManager.connect('monitors-changed', () => {
            this._updateTopBarGeometry();
            this._setupOverviewWallpaper();
            this._setupSpacesShelf();
        });

        // 8. Workspaces change notification
        // GNOME Shell's ThumbnailsBox handles the signals itself. Only do a
        // coalesced, delayed sanity sync so we don't rebuild thumbnails while a
        // fullscreen-space transition/animation is still in flight.
        const deferRefresh = () => {
            if (this._syncTimerId)
                GLib.source_remove(this._syncTimerId);
            this._syncTimerId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 800, () => {
                this._syncTimerId = 0;
                if (Main.overview.visible)
                    this._forceThumbnailResync();
                this._refreshThumbnailNames();
                return GLib.SOURCE_REMOVE;
            });
        };
        this._wsSwitchedId = global.workspace_manager.connect('active-workspace-changed', () => deferRefresh());
        this._wsAddedId = global.workspace_manager.connect('workspace-added', () => deferRefresh());
        this._wsRemovedId = global.workspace_manager.connect('workspace-removed', (_mgr, index) => {
            // Workspace names are stored by position: when one goes, drop its name so the ones after it move up
            // and a new workspace in its place does not inherit it.
            try {
                const wm = new Gio.Settings({ schema_id: 'org.gnome.desktop.wm.preferences' });
                const names = [...wm.get_strv('workspace-names')];
                if (index >= 0 && index < names.length) {
                    names.splice(index, 1);
                    while (names.length && !names[names.length - 1])
                        names.pop();
                    wm.set_strv('workspace-names', names);
                }
            } catch (e) {
                console.error('[MissionControl] Could not update workspace names:', e);
            }
            deferRefresh();
        });
    }

    _setupOverviewWallpaper() {
        for (const mgr of this._bgManagers) {
            try { mgr.destroy(); } catch (e) {}
        }
        this._bgManagers = [];
        if (this._overviewBgGroup) {
            try { this._overviewBgGroup.destroy(); } catch (e) {}
            this._overviewBgGroup = null;
        }

        try {
            this._overviewBgGroup = new Meta.BackgroundGroup();
            this._overviewBgGroup.set_position(0, 0);
            this._overviewBgGroup.set_size(global.stage.width, global.stage.height);
            this._overviewBgGroup.reactive = false;
            this._overviewBgGroup.add_constraint(new Clutter.BindConstraint({
                source: global.stage,
                coordinate: Clutter.BindCoordinate.ALL,
            }));

            Main.layoutManager.overviewGroup.insert_child_at_index(this._overviewBgGroup, 0);

            for (const monitor of Main.layoutManager.monitors) {
                const bgMgr = new Background.BackgroundManager({
                    container: this._overviewBgGroup,
                    monitorIndex: monitor.index,
                    controlPosition: true,
                    useContentSize: true,
                    vignette: false,
                });

                const forceProps = () => {
                    if (bgMgr.backgroundActor) {
                        bgMgr.backgroundActor.set_position(monitor.x, monitor.y);
                        bgMgr.backgroundActor.set_size(monitor.width, monitor.height);
                        if (bgMgr.backgroundActor.content) {
                            bgMgr.backgroundActor.content.brightness = 1.0;
                            bgMgr.backgroundActor.content.vignette = false;
                        }
                    }
                };

                forceProps();
                bgMgr.connect('loaded', forceProps);
                bgMgr.connect('changed', forceProps);

                this._bgManagers.push(bgMgr);
            }

            if (!this._childAddedId) {
                this._childAddedId = Main.layoutManager.overviewGroup.connect('child-added', (_, child) => {
                    if (this._overviewBgGroup && child !== this._overviewBgGroup) {
                        Main.layoutManager.overviewGroup.set_child_at_index(this._overviewBgGroup, 0);
                    }
                });
            }
        } catch (e) {
            console.error('[MissionControl] Error setting up overview wallpaper:', e);
        }
    }

    _isLiquidGlass() {
        try {
            const ext = Main.extensionManager.lookup('liquid-glass@thinkingcoding1231.gmail.com');
            return ext && ext.state === 1;
        } catch (e) {
            return false;
        }
    }

    async _setupTopSpacesBar() {
        if (this._topSpacesBar) {
            try { this._topSpacesBar.destroy(); } catch (e) {}
            this._topSpacesBar = null;
        }
        this._detachBarGlass();
        if (this._addWorkspaceBtn) {
            try { this._addWorkspaceBtn.destroy(); } catch (e) {}
            this._addWorkspaceBtn = null;
        }

        try {
            const monitor = Main.layoutManager.primaryMonitor;
            if (!monitor) return;

            const barMargin = 10;
            this._topSpacesBar = new St.Widget({
                name: 'mission-control-spaces-bar',
                style_class: 'mission-control-spaces-bar',
                x: monitor.x + barMargin,
                y: monitor.y + barMargin,
                width: monitor.width - barMargin * 2,
                height: BAR_HEIGHT - barMargin,
                reactive: false,
            });

            // Native Frosted Glass Blur behind Spaces Bar (Shell.BlurEffect)
            if (Shell.BlurEffect) {
                try {
                    const blur = new Shell.BlurEffect({
                        brightness: 0.88,
                        radius: 45,
                        mode: Shell.BlurMode.BACKGROUND,
                    });
                    this._topSpacesBar.add_effect_with_name('mission-control-blur', blur);
                    this._blurEffects.push({ actor: this._topSpacesBar, effect: blur });
                } catch (e) {
                    console.error('[MissionControl] Error attaching BlurEffect to spaces bar:', e);
                }
            }

            // Insert bar into overviewGroup above wallpaper
            Main.layoutManager.overviewGroup.insert_child_above(
                this._topSpacesBar,
                this._overviewBgGroup ?? null
            );

            this._topSpacesBar.visible = Main.overview.visible;

            this._attachBarGlass(monitor);

            // Overview Add Workspace (+) Button
            this._setupAddWorkspaceButton(monitor);
        } catch (e) {
            console.error('[MissionControl] Error creating top spaces bar:', e);
        }
    }

    // The shell's own Liquid Glass (the Liquid Glass extension's BackdropGlass) behind the spaces bar, when that
    // extension is on; the Shell.BlurEffect on the bar stays as the fallback.
    async _attachBarGlass(monitor) {
        const token = this._glassToken = (this._glassToken ?? 0) + 1;
        if (!this._isLiquidGlass())
            return;
        try {
            const ext = Main.extensionManager.lookup('liquid-glass@thinkingcoding1231.gmail.com');
            const settings = ext.stateObj?.getSettings?.();
            if (!settings)
                return;
            const base = `file://${ext.path}/dist`;
            const {BackdropGlass} = await import(`${base}/rendering/backdropGlass.js`);
            const {placeScreenGlass, GLASS_SHADOW_MAX_RADIUS} = await import(`${base}/actors/glassBounds.js`);
            if (token !== this._glassToken || !this._topSpacesBar)
                return;
            const glass = new BackdropGlass({
                extensionPath: ext.path, settings, logger: console, owner: 'mission-control',
            });
            glass.set_pivot_point(0, 0);
            glass.set_no_layout?.(true);
            const PAD = 20;
            glass.setPadding(PAD);
            // Same look as the other glass surfaces (menus, dialogs): the user's glass settings, not fixed numbers.
            let tint = [1, 1, 1], tintStrength = 0.12, blur = 16;
            try { tint = hexToColorArray(settings.get_string('panel-menu-tint-color') || '#ffffff'); } catch (e) {}
            try { tintStrength = settings.get_double('panel-menu-tint-strength') || 0.12; } catch (e) {}
            try { blur = settings.get_int('panel-menu-blur-radius') || 16; } catch (e) {}
            glass.setTintColor(...tint);
            glass.setTintStrength(tintStrength);
            glass.setIsDock(false);
            glass.setBlurRadius(blur);
            glass.setBrightness(1.0);
            glass.setContrast(1.05);
            glass.setSaturation(1.4);
            Main.layoutManager.overviewGroup.insert_child_below(glass, this._topSpacesBar);
            // The glass is the surface: drop the bar's own fill and blur.
            this._topSpacesBar.add_style_class_name('mc-glass');
            this._topSpacesBar.remove_effect_by_name('mission-control-blur');
            this._blurEffects = this._blurEffects.filter(b => b.actor !== this._topSpacesBar);
            this._glassKey = '';
            const sync = () => {
                const bar = this._topSpacesBar;
                if (!bar || !glass.get_parent())
                    return;
                const m = Main.layoutManager.primaryMonitor;
                const w = Math.round(bar.width), h = Math.round(bar.height);
                if (!Main.overview.visible || !bar.visible || w <= 1 || h <= 1) {
                    glass.hide();
                    return;
                }
                const lx = Math.round(bar.x - m.x), ly = Math.round(bar.y - m.y);
                const key = `${m.x},${m.y},${m.width},${m.height},${lx},${ly},${w},${h}`;
                if (key !== this._glassKey) {
                    this._glassKey = key;
                    placeScreenGlass(glass, m.x, m.y, m.width, m.height, {x: lx - PAD, y: ly - PAD, w: w + PAD * 2, h: h + PAD * 2});
                    glass.setShadowMaxRadius(GLASS_SHADOW_MAX_RADIUS);
                    glass.setResolution(m.width, m.height);
                    glass.setGlassGeometry(lx - PAD, ly - PAD, w + PAD * 2, h + PAD * 2);
                    glass.setCornerRadius(16);
                    glass.syncSources();
                }
                glass.opacity = bar.get_paint_opacity();
                if (!glass.visible)
                    glass.show();
            };
            glass.setLiveGeometryHook(sync);
            this._topSpacesGlass = glass;
            // Frame by frame: the bar fades in with the overview and the glass has to follow it.
            this._glassFrameId = global.stage.connect('before-update', () => {
                try { sync(); } catch (e) {}
            });
            sync();
        } catch (e) {
            console.error('[MissionControl] Liquid Glass for the spaces bar not available:', e);
        }
    }

    _detachBarGlass() {
        this._glassToken = (this._glassToken ?? 0) + 1;
        if (this._glassFrameId) {
            global.stage.disconnect(this._glassFrameId);
            this._glassFrameId = 0;
        }
        if (this._topSpacesGlass) {
            try {
                this._topSpacesGlass.cleanup?.();
                this._topSpacesGlass.destroy();
            } catch (e) {}
            this._topSpacesGlass = null;
        }
    }

    // The (+) button: a blank desktop card drops into the bar after the last thumbnail, then we go to it.
    _addWorkspaceAnimated() {
        if (this._addingWorkspace)
            return;
        this._addingWorkspace = true;
        const go = () => {
            this._addingWorkspace = false;
            try {
                // GNOME keeps one empty workspace at the end (dynamic workspaces): go to it. Without one (static
                // workspaces, or the last one has windows) make a new one.
                const time = global.get_current_time();
                const wsMgr = global.workspace_manager;
                let target = wsMgr.get_workspace_by_index(wsMgr.n_workspaces - 1);
                if (target.list_windows().some(w => !w.is_on_all_workspaces()))
                    target = wsMgr.append_new_workspace(false, time);
                target?.activate(time);
                Main.overview.hide();
            } catch (err) {
                console.error('[MissionControl] Error going to the empty workspace:', err);
            }
        };
        let card = null;
        try {
            const box = Main.overview._overview?._controls?._thumbnailsBox;
            const thumbs = (box?._thumbnails ?? []).filter(t => t.visible);
            const last = thumbs[thumbs.length - 1];
            const m = Main.layoutManager.primaryMonitor;
            let w = 170, h = 96, x = m.x + (m.width - w) / 2, y = m.y + 27;
            if (last) {
                [w, h] = last.get_transformed_size();
                const [lx, ly] = last.get_transformed_position();
                if (!Number.isNaN(lx)) {
                    x = lx + w + 14;
                    y = ly;
                }
            }
            card = new St.Widget({
                style_class: 'mission-control-new-space',
                x, y: y - h - 30, width: Math.round(w), height: Math.round(h),
                opacity: 0, reactive: false,
            });
            const label = new St.Label({text: _('Desktop %d').format(global.workspace_manager.n_workspaces), style_class: 'mission-control-workspace-name'});
            card.add_child(label);
            label.set_position(0, Math.round(h + 4));
            this._addWorkspaceBtn.get_parent().add_child(card);
            card.ease({
                y, opacity: 255, duration: 240, mode: Clutter.AnimationMode.EASE_OUT_CUBIC,
                onComplete: () => {
                    // Gone in the same frame the switch starts: GNOME shows the new space's own thumbnail in
                    // this very spot, so a lingering card would look like it repeating.
                    card.destroy();
                    go();
                },
            });
        } catch (e) {
            console.error('[MissionControl] add animation failed:', e);
            try { card?.destroy(); } catch (e2) {}
            go();
        }
    }

    // (+) makes no sense on an empty workspace (you are already on the one it would go to).
    _addBtnWanted() {
        try {
            const ws = global.workspace_manager.get_active_workspace();
            return ws.list_windows().some(w => !w.is_on_all_workspaces() && w.get_window_type() === Meta.WindowType.NORMAL);
        } catch (e) {
            return true;
        }
    }

    _syncAddBtn() {
        const btn = this._addWorkspaceBtn;
        if (!btn)
            return;
        const want = Main.overview.visible && this._addBtnWanted();
        if (want === !!this._addBtnShown)
            return;
        this._addBtnShown = want;
        btn.remove_all_transitions();
        btn.reactive = want;
        if (want) {
            btn.visible = true;
            btn.ease({opacity: 255, duration: 180, mode: Clutter.AnimationMode.EASE_OUT_QUAD});
        } else {
            btn.ease({
                opacity: 0, duration: 150, mode: Clutter.AnimationMode.EASE_OUT_QUAD,
                onComplete: () => { if (this._addWorkspaceBtn && !this._addBtnShown) this._addWorkspaceBtn.visible = false; },
            });
        }
    }

    _startAddBtnWatch() {
        this._stopAddBtnWatch();
        this._addBtnTimer = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 250, () => {
            this._syncAddBtn();
            return GLib.SOURCE_CONTINUE;
        });
    }

    _stopAddBtnWatch() {
        if (this._addBtnTimer) {
            GLib.source_remove(this._addBtnTimer);
            this._addBtnTimer = 0;
        }
    }

    _setupAddWorkspaceButton(monitor) {
        if (this._addWorkspaceBtn) {
            try { this._addWorkspaceBtn.destroy(); } catch (e) {}
            this._addWorkspaceBtn = null;
        }

        try {
            const btnSize = 36;
            const barMargin = 10;
            const btnY = monitor.y + barMargin + Math.round((BAR_HEIGHT - barMargin - btnSize) / 2);
            const btnX = monitor.x + monitor.width - barMargin - 56;

            this._addWorkspaceBtn = new St.Button({
                name: 'mission-control-add-workspace-btn',
                style_class: 'mission-control-add-workspace-btn',
                can_focus: true,
                reactive: true,
                track_hover: true,
                x: btnX,
                y: btnY,
                width: btnSize,
                height: btnSize,
            });

            const icon = new St.Icon({
                icon_name: 'list-add-symbolic',
                style_class: 'mission-control-add-icon',
                icon_size: 18,
            });
            this._addWorkspaceBtn.set_child(icon);

            this._addWorkspaceBtn.connect('clicked', () => this._addWorkspaceAnimated());

            // The overview's controls only allocate the children they know (GNOME's layout manager), so an extra
            // child there never got a size and was never drawn: the button lives in the overview group, on top,
            // positioned by hand like the bar.
            Main.layoutManager.overviewGroup.add_child(this._addWorkspaceBtn);
            this._addWorkspaceBtn.visible = false;
            this._addWorkspaceBtn.opacity = 0;
            this._addBtnShown = false;
        } catch (e) {
            console.error('[MissionControl] Error creating add workspace button:', e);
        }
    }

    _patchTouchpadGesture() {
        try {
            const controls = Main.overview._overview?._controls;
            if (controls && !this._origGestureBegin) {
                this._origGestureBegin = controls.gestureBegin;
                controls.gestureBegin = function(tracker) {
                    const baseDistance = global.screen_height;
                    const progress = this._stateAdjustment.value;
                    // Restrict swipe snap points to HIDDEN (0) and WINDOW_PICKER (1).
                    // APP_GRID (2) is deliberately omitted, preventing entering the app drawer via gesture.
                    const points = [0, 1];
                    const transition = this._stateAdjustment.get_transition('value');
                    const cancelProgress = transition
                        ? transition.get_interval().peek_final_value()
                        : Math.round(progress);
                    this._stateAdjustment.remove_transition('value');

                    tracker.confirmSwipe(baseDistance, points, progress, cancelProgress);
                    this.prepareToEnterOverview();
                    this._stateAdjustment.gestureInProgress = true;
                };
            }
        } catch (e) {
            console.error('[MissionControl] Error patching gestureBegin:', e);
        }
    }

    _unpatchTouchpadGesture() {
        try {
            const controls = Main.overview._overview?._controls;
            if (controls && this._origGestureBegin) {
                controls.gestureBegin = this._origGestureBegin;
                this._origGestureBegin = null;
            }
        } catch (e) {}
    }

    _patchThumbnailActivate() {
        try {
            const proto = WorkspaceThumbnail.WorkspaceThumbnail.prototype;
            if (this._origThumbnailActivate) return;
            this._origThumbnailActivate = proto.activate;
            const ThumbnailState = WorkspaceThumbnail.ThumbnailState;
            proto.activate = function(time) {
                if (ThumbnailState && this.state > ThumbnailState.NORMAL)
                    return;
                if (this.metaWorkspace && !this.metaWorkspace.active)
                    this.metaWorkspace.activate(time);
                Main.overview.hide();
            };
        } catch (e) {
            console.error('[MissionControl] Error patching thumbnail activate:', e);
        }
    }

    _unpatchThumbnailActivate() {
        try {
            if (this._origThumbnailActivate) {
                WorkspaceThumbnail.WorkspaceThumbnail.prototype.activate = this._origThumbnailActivate;
                this._origThumbnailActivate = null;
            }
        } catch (e) {}
    }

    _updateTopBarGeometry() {
        const monitor = Main.layoutManager.primaryMonitor;
        if (!monitor) return;
        const barMargin = 10;
        if (this._topSpacesBar) {
            this._topSpacesBar.set_position(monitor.x + barMargin, monitor.y + barMargin);
            this._topSpacesBar.set_size(monitor.width - barMargin * 2, BAR_HEIGHT - barMargin);
        }
        if (this._addWorkspaceBtn) {
            const btnSize = 36;
            const barMargin = 10;
            const btnX = monitor.x + monitor.width - barMargin - 56;
            const btnY = monitor.y + barMargin + Math.round((BAR_HEIGHT - barMargin - btnSize) / 2);
            this._addWorkspaceBtn.set_position(btnX, btnY);
            this._addWorkspaceBtn.set_size(btnSize, btnSize);
        }
    }

    _patchControlsLayout() {
        try {
            const controls = Main.overview._overview?._controls;
            if (!controls || !controls.layout_manager) return;

            const layoutManager = controls.layout_manager;
            const proto = Object.getPrototypeOf(layoutManager);
            if (proto._mcOriginalAllocate) return;

            const origAllocate = proto.vfunc_allocate;
            proto._mcOriginalAllocate = origAllocate;

            proto.vfunc_allocate = function(container, box) {
                if (!Main.overview.visible && !Main.overview.isDummy) {
                    return origAllocate.call(this, container, box);
                }

                const childBox = new Clutter.ActorBox();
                const [width, height] = box.get_size();
                const spacing = Math.round(height * 0.05);

                // 1. Search entry - collapsed
                if (this._searchEntry) {
                    childBox.set_origin(0, 0);
                    childBox.set_size(width, 0);
                    this._searchEntry.allocate(childBox);
                }

                // 2. Dash (Dock)
                let dashHeight = 0;
                if (this._dash) {
                    const maxDashHeight = Math.round(height * 0.12);
                    this._dash.setMaxSize(width, maxDashHeight);
                    let [, dH] = this._dash.get_preferred_height(width);
                    dashHeight = Math.min(dH, maxDashHeight);
                    childBox.set_origin(0, height - dashHeight);
                    childBox.set_size(width, dashHeight);
                    this._dash.allocate(childBox);
                }

                // 3. Workspace Thumbnails (Spaces Bar)
                if (this._workspacesThumbnails && this._workspacesThumbnails.visible) {
                    childBox.set_origin(0, THUMB_PAD_TOP);
                    childBox.set_size(width, THUMB_HEIGHT);
                    this._workspacesThumbnails.allocate(childBox);
                }

                // 4. Workspaces Display (windows spread out below the Spaces bar)
                if (this._workspacesDisplay) {
                    const wsBox = new Clutter.ActorBox();
                    const wsY = BAR_HEIGHT + 10;
                    const wsH = Math.max(0, height - wsY - dashHeight - spacing);
                    wsBox.set_origin(0, wsY);
                    wsBox.set_size(width, wsH);
                    this._workspacesDisplay.allocate(wsBox);
                }

                // 5. App Display (if showing)
                if (this._appDisplay && this._appDisplay.visible) {
                    const appBox = new Clutter.ActorBox();
                    const appY = BAR_HEIGHT + 10;
                    const appH = Math.max(0, height - appY - dashHeight - spacing);
                    appBox.set_origin(0, appY);
                    appBox.set_size(width, appH);
                    this._appDisplay.allocate(appBox);
                }
            };
        } catch (e) {
            console.error('[MissionControl] Error patching controls layout:', e);
        }
    }

    _unpatchControlsLayout() {
        try {
            const controls = Main.overview._overview?._controls;
            if (!controls || !controls.layout_manager) return;

            const proto = Object.getPrototypeOf(controls.layout_manager);
            if (proto._mcOriginalAllocate) {
                proto.vfunc_allocate = proto._mcOriginalAllocate;
                delete proto._mcOriginalAllocate;
            }
        } catch (e) {
            console.error('[MissionControl] Error unpatching controls layout:', e);
        }
    }

    _onOverviewShowing() {
        // Hide top panel
        Main.panel.ease({
            opacity: 0,
            duration: 150,
            mode: Clutter.AnimationMode.EASE_OUT_QUAD,
            onComplete: () => {
                Main.panel.visible = false;
            },
        });

        // Show full-width Spaces Bar
        if (this._topSpacesBar) {
            this._updateTopBarGeometry();
            this._topSpacesBar.visible = true;
            this._topSpacesBar.opacity = 0;
            this._topSpacesBar.ease({
                opacity: 255,
                duration: 200,
                mode: Clutter.AnimationMode.EASE_OUT_QUAD,
            });
        }

        if (this._topSpacesGlass) {
            this._topSpacesGlass.visible = true;
            this._topSpacesGlass.syncSources?.();
        }

        if (this._addWorkspaceBtn) {
            this._addBtnShown = false;
            this._addWorkspaceBtn.opacity = 0;
            this._syncAddBtn();
            this._startAddBtnWatch();
        }

        this._hideSearch();
        this._setupSpacesShelf();
        this._setupOverviewBackground();
    }

    _onOverviewHiding() {
        // Restore top panel
        Main.panel.visible = true;
        Main.panel.ease({
            opacity: 255,
            duration: 150,
            mode: Clutter.AnimationMode.EASE_OUT_QUAD,
        });

        // Hide full-width Spaces Bar
        if (this._topSpacesBar) {
            this._topSpacesBar.ease({
                opacity: 0,
                duration: 150,
                mode: Clutter.AnimationMode.EASE_OUT_QUAD,
                onComplete: () => {
                    if (this._topSpacesBar) this._topSpacesBar.visible = false;
                },
            });
        }

        if (this._topSpacesGlass) {
            this._topSpacesGlass.visible = false;
        }

        this._stopAddBtnWatch();
        this._addBtnShown = false;
        if (this._addWorkspaceBtn) {
            this._addWorkspaceBtn.ease({
                opacity: 0,
                duration: 150,
                mode: Clutter.AnimationMode.EASE_OUT_QUAD,
                onComplete: () => {
                    if (this._addWorkspaceBtn) this._addWorkspaceBtn.visible = false;
                },
            });
        }
    }

    _hideSearch() {
        try {
            const controls = Main.overview._overview?._controls;
            if (controls) {
                if (controls._searchEntryBin) {
                    controls._searchEntryBin.visible = false;
                    controls._searchEntryBin.opacity = 0;
                    controls._searchEntryBin.height = 0;
                }
                if (controls._searchEntry) {
                    controls._searchEntry.visible = false;
                    controls._searchEntry.opacity = 0;
                    controls._searchEntry.height = 0;
                }
                if (controls._searchController) {
                    controls._searchController.visible = false;
                }
            }

            const searchEntry = Main.overview.searchEntry;
            if (searchEntry) {
                searchEntry.visible = false;
                searchEntry.opacity = 0;
                searchEntry.height = 0;
                const parent = searchEntry.get_parent?.();
                if (parent) {
                    parent.visible = false;
                    parent.opacity = 0;
                    parent.height = 0;
                }
            }
        } catch (e) {
            console.error('[MissionControl] Error hiding search entry:', e);
        }
    }

    _setupSpacesShelf() {
        try {
            const controls = Main.overview._overview?._controls;
            if (!controls) return;

            const thumbnailsBox = controls._thumbnailsBox;
            if (thumbnailsBox) {
                if (thumbnailsBox._maxThumbnailScale !== 0.088) {
                    if (this._origMaxThumbnailScale === undefined) {
                        this._origMaxThumbnailScale = thumbnailsBox._maxThumbnailScale;
                    }
                    thumbnailsBox._maxThumbnailScale = 0.088;
                }

                if (!this._origUpdateShouldShow && thumbnailsBox._updateShouldShow) {
                    this._origUpdateShouldShow = thumbnailsBox._updateShouldShow;
                    thumbnailsBox._updateShouldShow = function() {
                        this._shouldShow = true;
                        this.notify('should-show');
                    };
                }
                thumbnailsBox._updateShouldShow?.();

                // GNOME Shell 45+ gives _activateThumbnailAtPoint() actor-local coords
                // already, so do NOT transform_stage_point() here (that shifts the
                // index and activates the wrong workspace).

                // GNOME always keeps one empty workspace at the end when
                // dynamic-workspaces=true. In Overview that is just noise,
                // so drop its thumbnail after GNOME creates it.
                if (!this._origAddThumbnails && thumbnailsBox.addThumbnails) {
                    this._origAddThumbnails = thumbnailsBox.addThumbnails;
                    const self = this;
                    thumbnailsBox.addThumbnails = function(start, count) {
                        const result = self._origAddThumbnails.call(this, start, count);
                        const wm = global.workspace_manager;
                        for (let i = this._thumbnails.length - 1; i >= 0; i--) {
                            const t = this._thumbnails[i];
                            if (self._isHiddenTrailingWorkspace(t.metaWorkspace,
                                    t.metaWorkspace?.index?.() ?? i, wm)) {
                                this._thumbnails.splice(i, 1);
                                t.destroy();
                            }
                        }
                        this.queue_relayout();
                        return result;
                    };
                }

                // Let our coalesced delayed resync handle workspace changes;
                // GNOME's immediate handler races with fullscreen-space transitions.
                if (!this._origWorkspacesChanged && thumbnailsBox._workspacesChanged) {
                    this._origWorkspacesChanged = thumbnailsBox._workspacesChanged;
                    thumbnailsBox._workspacesChanged = function() {
                        // Handled by MissionControlOverviewExtension._forceThumbnailResync().
                    };
                }

                // Patch _addThumbnail to auto-enhance new thumbnails
                if (!this._origAddThumbnail && thumbnailsBox._addThumbnail) {
                    this._origAddThumbnail = thumbnailsBox._addThumbnail;
                    const self = this;
                    thumbnailsBox._addThumbnail = function(thumbnail) {
                        self._origAddThumbnail.call(this, thumbnail);
                        self._enhanceThumbnail(thumbnail);
                    };
                }

                this._patchThumbnailDnd(thumbnailsBox);

                // Enhance any existing thumbnails
                if (thumbnailsBox._thumbnails) {
                    for (const t of thumbnailsBox._thumbnails) {
                        this._enhanceThumbnail(t);
                    }
                }

                this._refreshThumbnailNames();
                thumbnailsBox.show();
                thumbnailsBox.visible = true;
                thumbnailsBox.opacity = 255;
                thumbnailsBox.expandFraction = 1.0;
                thumbnailsBox.queue_relayout();
            }
        } catch (e) {
            console.error('[MissionControl] Error configuring spaces shelf:', e);
        }
    }

    // ── Drag and drop on the desktop thumbnails ───────────────────────────────
    // A window dropped on a thumbnail moves to that desktop (the shell does it; here the target is highlighted so
    // it is clear where it will go) and a thumbnail can be grabbed and dropped between two others to reorder.

    _patchThumbnailDnd(box) {
        if (box._mcDndPatched)
            return;
        box._mcDndPatched = true;
        const self = this;
        const proto = Object.getPrototypeOf(box);
        const overOrig = proto.handleDragOver, acceptOrig = proto.acceptDrop;

        box.handleDragOver = function(source, actor, x, y, time) {
            if (source?._mcThumb)
                return self._thumbReorderOver(this, source, x);
            const r = overOrig.call(this, source, actor, x, y, time);
            const hit = (r !== DND.DragMotionResult.CONTINUE && this._dropWorkspace >= 0)
                ? this._thumbnails[this._dropWorkspace] : null;
            self._markDropTarget(this, hit);
            return r;
        };
        box.acceptDrop = function(source, actor, x, y, time) {
            if (source?._mcThumb)
                return self._thumbReorderDrop(this, source, x);
            self._markDropTarget(this, null);
            return acceptOrig.call(this, source, actor, x, y, time);
        };

        const clear = () => { this._markDropTarget(box, null); this._hideReorderMarker(); };
        this._dndSignals = ['item-drag-end', 'item-drag-cancelled', 'window-drag-end', 'window-drag-cancelled']
            .map(sg => Main.overview.connect(sg, clear));
    }

    _unpatchThumbnailDnd() {
        for (const id of this._dndSignals ?? [])
            Main.overview.disconnect(id);
        this._dndSignals = [];
        const box = Main.overview._overview?._controls?._thumbnailsBox;
        if (box?._mcDndPatched) {
            delete box.handleDragOver;
            delete box.acceptDrop;
            box._mcDndPatched = false;
            this._markDropTarget(box, null);
        }
        this._hideReorderMarker();
        if (this._reorderMarker) {
            try { this._reorderMarker.destroy(); } catch (e) {}
            this._reorderMarker = null;
        }
    }

    _markDropTarget(box, target) {
        for (const t of box._thumbnails ?? []) {
            if (t === target) t.add_style_class_name('mc-drop-target');
            else t.remove_style_class_name('mc-drop-target');
        }
    }

    // Index (0..n) of the gap the pointer is over, between the thumbnails.
    _thumbGap(box, x) {
        let idx = 0;
        const sorted = [...box._thumbnails].sort((a, b) => a.x - b.x);
        for (const t of sorted)
            if (t.x + t.width / 2 < x) idx++;
        return idx;
    }

    _thumbReorderOver(box, source, x) {
        const idx = this._thumbGap(box, x);
        this._reorderIdx = idx;
        this._showReorderMarker(box, idx);
        return DND.DragMotionResult.MOVE_DROP;
    }

    _thumbReorderDrop(box, source, x) {
        const idx = this._thumbGap(box, x);
        this._hideReorderMarker();
        const ws = source.metaWorkspace;
        const wsm = global.workspace_manager;
        if (!ws)
            return false;
        const cur = ws.index();
        let dest = idx > cur ? idx - 1 : idx;
        dest = Math.max(0, Math.min(dest, wsm.n_workspaces - 1));
        if (dest === cur)
            return true;
        try {
            // The desktop names are kept by position: move the name along with its desktop.
            const wm = new Gio.Settings({ schema_id: 'org.gnome.desktop.wm.preferences' });
            const names = [...wm.get_strv('workspace-names')];
            while (names.length < wsm.n_workspaces) names.push('');
            const [nm] = names.splice(cur, 1);
            names.splice(dest, 0, nm);
            while (names.length && !names[names.length - 1]) names.pop();
            wm.set_strv('workspace-names', names);
        } catch (e) {
            console.error('[MissionControl] Could not move the desktop name:', e);
        }
        wsm.reorder_workspace(ws, dest);
        this._refreshThumbnailNames();
        return true;
    }

    _showReorderMarker(box, idx) {
        const bar = this._topSpacesBar;
        if (!bar || !box._thumbnails.length)
            return;
        if (!this._reorderMarker) {
            this._reorderMarker = new St.Widget({ style_class: 'mc-reorder-marker', reactive: false });
            bar.add_child(this._reorderMarker);
        }
        const sorted = [...box._thumbnails].sort((a, b) => a.x - b.x);
        const ref = sorted[Math.min(idx, sorted.length - 1)];
        const localX = idx === 0 ? sorted[0].x - 6 : sorted[idx - 1].x + sorted[idx - 1].width + 4;
        const [bx, by] = box.get_transformed_position();
        const [tx, ty] = ref.get_transformed_position();
        const [px, py] = bar.get_transformed_position();
        const marker = this._reorderMarker;
        if (marker.get_parent() !== bar)
            bar.add_child(marker);
        marker.set_size(3, Math.round(ref.height));
        marker.set_position(Math.round(bx + localX - px), Math.round(ty - py));
        marker.show();
    }

    _hideReorderMarker() {
        this._reorderMarker?.hide();
    }

    _refreshThumbnailNames() {
        try {
            const thumbnailsBox = Main.overview._overview?._controls?._thumbnailsBox;
            if (!thumbnailsBox?._thumbnails) return;
            for (const t of thumbnailsBox._thumbnails)
                t._mcRefreshName?.();
        } catch (e) {}
    }

    _isHiddenTrailingWorkspace(ws, index, wm) {
        try {
            if (!ws || wm.n_workspaces <= 1)
                return false;
            if (index !== wm.n_workspaces - 1)
                return false;
            if (ws.active)
                return false;
            return ws.list_windows()
                .filter(w => !w.is_on_all_workspaces())
                .length === 0;
        } catch (e) {
            return false;
        }
    }

    _forceThumbnailResync() {
        try {
            const thumbnailsBox = Main.overview._overview?._controls?._thumbnailsBox;
            if (!thumbnailsBox?._thumbnails) return;

            const wm = global.workspace_manager;
            const expected = [];
            for (let i = 0; i < wm.n_workspaces; i++) {
                const ws = wm.get_workspace_by_index(i);
                if (!this._isHiddenTrailingWorkspace(ws, i, wm))
                    expected.push(ws);
            }

            const mismatch =
                thumbnailsBox._thumbnails.length !== expected.length ||
                thumbnailsBox._thumbnails.some(
                    (t, i) => t.metaWorkspace !== expected[i]);

            if (!mismatch)
                return;

            thumbnailsBox._destroyThumbnails();
            thumbnailsBox._createThumbnails();
            this._setupSpacesShelf();
        } catch (e) {
            console.error('[MissionControl] Error resyncing thumbnails:', e);
        }
    }

    _enhanceThumbnail(thumbnail) {
        if (!thumbnail || thumbnail._mcEnhanced) return;
        thumbnail._mcEnhanced = true;

        thumbnail.reactive = true;
        thumbnail.can_focus = true;
        thumbnail.track_hover = true;

        // Grab a desktop and drop it between two others to reorder.
        try {
            thumbnail._mcThumb = true;
            thumbnail.getDragActor = () => {
                const [w, h] = thumbnail.get_transformed_size();
                const clone = new Clutter.Clone({ source: thumbnail, width: w, height: h, opacity: 210 });
                return clone;
            };
            thumbnail.getDragActorSource = () => thumbnail;
            const drag = DND.makeDraggable(thumbnail, { restoreOnSuccess: false });
            thumbnail._mcDraggable = drag;
            drag.connect('drag-begin', () => { thumbnail.opacity = 110; });
            const back = () => { thumbnail.opacity = 255; };
            drag.connect('drag-end', back);
            drag.connect('drag-cancelled', back);
            // The window miniatures inside have their own drag; a grab on a desktop must not start theirs.
            const noClonDrag = () => {
                for (const w of thumbnail._windows ?? []) {
                    const clone = w?.windowClone ?? w;
                    const g = clone?._draggable?.startGesture;
                    if (g && !clone._mcNoDrag) {
                        clone._mcNoDrag = true;
                        try { clone.remove_action(g); } catch (e) {}
                    }
                }
            };
            noClonDrag();
            const origAdd = thumbnail._addWindowClone?.bind(thumbnail);
            if (origAdd) {
                thumbnail._addWindowClone = (...a) => { const r = origAdd(...a); noClonDrag(); return r; };
            }
        } catch (e) {
            console.error('[MissionControl] Error making the thumbnail draggable:', e);
        }

        // 0. Miniature wallpaper inside thumbnail (makes it look like a true desktop capture/snapshot)
        // Skip if another mod (e.g. pulsaros-ui-tweaks restore-thumbnails-background) already added one.
        try {
            if (!thumbnail._bgManager && !thumbnail._mcWallpaper && thumbnail._contents) {
                const bgMgr = new Background.BackgroundManager({
                    monitorIndex: thumbnail.monitorIndex,
                    container: thumbnail._contents,
                    vignette: false,
                });
                thumbnail._mcWallpaper = bgMgr;

                // Shell 50+: force relayout when wallpaper loads/swaps, otherwise thumbnails can stay blank.
                const syncBg = () => {
                    if (bgMgr.backgroundActor && thumbnail._contents)
                        thumbnail._contents.set_child_at_index(bgMgr.backgroundActor, 0);
                    thumbnail._contents?.queue_relayout();
                };
                thumbnail._mcWallpaperLoadedId = bgMgr.connect('loaded', syncBg);
                thumbnail._mcWallpaperChangedId = bgMgr.connect('changed', syncBg);
                syncBg();

                thumbnail.connect('destroy', () => {
                    if (thumbnail._mcWallpaper) {
                        try {
                            if (thumbnail._mcWallpaperLoadedId) {
                                thumbnail._mcWallpaper.disconnect(thumbnail._mcWallpaperLoadedId);
                                thumbnail._mcWallpaperLoadedId = 0;
                            }
                            if (thumbnail._mcWallpaperChangedId) {
                                thumbnail._mcWallpaper.disconnect(thumbnail._mcWallpaperChangedId);
                                thumbnail._mcWallpaperChangedId = 0;
                            }
                            thumbnail._mcWallpaper.destroy();
                        } catch (e) {}
                        thumbnail._mcWallpaper = null;
                    }
                });
            }
        } catch (e) {
            console.error('[MissionControl] Error adding thumbnail wallpaper:', e);
        }

        // Window clones are managed by GNOME Shell's WorkspaceThumbnail.
        // Avoid injecting private _addWindowClone calls, which can desync thumbnails.

        // 2. Hover Close Button (x)
        const closeBtn = new St.Button({
            style_class: 'mission-control-thumbnail-close-btn',
            can_focus: true,
            reactive: true,
            track_hover: true,
            visible: false,
            x: 6,
            y: 6,
            width: 20,
            height: 20,
        });
        const closeIcon = new St.Icon({
            icon_name: 'window-close-symbolic',
            icon_size: 11,
        });
        closeBtn.set_child(closeIcon);

        closeBtn.connect('clicked', () => {
            try {
                const wsMgr = global.workspace_manager;
                if (wsMgr.n_workspaces <= 1) return Clutter.EVENT_STOP;
                const time = global.get_current_time();
                const currentWs = thumbnail.metaWorkspace;
                // Close open windows on this workspace
                const wins = currentWs.list_windows().filter(w => !w.is_on_all_workspaces());
                for (const win of wins) {
                    win.delete(time);
                }
                wsMgr.remove_workspace(currentWs, time);
            } catch (err) {
                console.error('[MissionControl] Error closing workspace:', err);
            }
            return Clutter.EVENT_STOP;
        });

        thumbnail.add_child(closeBtn);

        thumbnail.connect('notify::hover', () => {
            const wsMgr = global.workspace_manager;
            const canClose = wsMgr.n_workspaces > 1;
            closeBtn.visible = thumbnail.hover && canClose;
        });

        // 3. Workspace Name Badge (Editable)
        const nameBin = new St.Bin({
            x_align: Clutter.ActorAlign.CENTER,
            y_align: Clutter.ActorAlign.END,
            x_expand: true,
            y_expand: true,
            reactive: false,
        });

        const wmSettings = new Gio.Settings({ schema_id: 'org.gnome.desktop.wm.preferences' });
        const getWsIdx = () => thumbnail.metaWorkspace?.index?.() ?? 0;
        const getWsName = () => {
            const wsIdx = getWsIdx();
            const names = wmSettings.get_strv('workspace-names');
            return (names && names[wsIdx] && names[wsIdx].trim()) ? names[wsIdx] : _('Desktop %d').format(wsIdx + 1);
        };

        const nameLabel = new St.Label({
            text: getWsName(),
            style_class: 'mission-control-workspace-name',
            reactive: true,
        });
        nameBin.set_child(nameLabel);
        nameBin.x_expand = false;
        nameBin.y_expand = false;
        thumbnail.add_child(nameBin);

        // Under the thumbnail, centred on it. The thumbnail is a plain widget (children keep the position they
        // are given), so place the name by hand whenever either size changes, and let it draw outside.
        // Set when the thumbnail dies: the delayed placements below fire after
        // the overview closes and would touch disposed actors (and flood the log).
        let thumbGone = false;
        thumbnail.connect('destroy', () => { thumbGone = true; });
        nameBin.connect('destroy', () => { thumbGone = true; });
        const placeName = () => {
            if (thumbGone)
                return;
            try {
                const tw = thumbnail.width, th = thumbnail.height;
                const [nw] = nameBin.get_size();
                // The thumbnail is laid out at the workspace's size first and scaled down afterwards; only a
                // settled size (a thumbnail is a few hundred px wide at most) is worth placing against.
                if (tw <= 1 || tw > 600)
                    return;
                nameBin.set_position(Math.round((tw - nw) / 2), Math.round(th + 4));
                // The wallpaper picture is drawn at the monitor's height, a few px taller than the thumbnail
                // (which follows the work area); with the thumbnail's own clip off for the name, cut the picture
                // to the thumbnail so it sits exactly inside the highlight.
                const c = thumbnail._contents;
                if (c && c.width > 1 && c.height > 1) {
                    const k = c.get_transformed_size()[0] / c.width || 1;   // the contents are scaled down inside
                    // The contents are the whole desktop, shifted so the primary monitor lands at the
                    // thumbnail's origin: clip from there, not from (0, 0), or a monitor to the left
                    // of the primary leaves only a slice of it visible.
                    c.set_clip(-c.x, -c.y, tw / k, th / k);
                }
            } catch (e) {}
        };
        thumbnail.set_clip_to_allocation(false);
        for (const sig of ['notify::allocation', 'notify::width', 'notify::height', 'notify::mapped'])
            thumbnail.connect(sig, placeName);
        nameBin.connect('notify::allocation', placeName);
        for (const ms of [0, 120, 400, 900]) {
            GLib.timeout_add(GLib.PRIORITY_DEFAULT, ms, () => {
                if (!thumbGone)
                    placeName();
                return GLib.SOURCE_REMOVE;
            });
        }
        placeName();

        const refreshName = () => {
            if (thumbGone)
                return;
            try { nameLabel.text = getWsName(); } catch (e) {}
        };
        thumbnail._mcRefreshName = refreshName;

        // Click on name to edit inline
        const startEdit = () => {
            const wsIdx = getWsIdx();
            const entry = new St.Entry({
                text: getWsName(),
                style_class: 'mission-control-workspace-name-entry',
                can_focus: true,
            });
            nameBin.reactive = true;
            nameBin.set_child(entry);
            entry.grab_key_focus();

            let saved = false;
            const finishEdit = () => {
                if (saved) return;
                saved = true;
                const newName = entry.get_text().trim() || _('Desktop %d').format(wsIdx + 1);
                const currentNames = [...wmSettings.get_strv('workspace-names')];
                while (currentNames.length <= wsIdx) currentNames.push('');
                currentNames[wsIdx] = newName;
                wmSettings.set_strv('workspace-names', currentNames);
                nameLabel.text = newName;
                nameBin.set_child(nameLabel);
                nameBin.reactive = false;
            };

            entry.clutter_text.connect('activate', finishEdit);
            entry.clutter_text.connect('key-focus-out', finishEdit);
        };

        if (Clutter.ClickGesture) {
            const nameClick = new Clutter.ClickGesture();
            nameClick.connect('recognize', startEdit);
            nameLabel.add_action(nameClick);
        } else {
            nameLabel.connect('button-press-event', () => {
                startEdit();
                return Clutter.EVENT_STOP;
            });
        }
    }

    _cleanEmptyWorkspaces() {
        // Preserved empty: user controls workspaces via + and close buttons
    }

    _setupOverviewBackground() {
        try {
            if (!this._origWorkspaceBgInit) {
                this._origWorkspaceBgInit = Workspace.WorkspaceBackground.prototype._init;
                const origBgInit = this._origWorkspaceBgInit;
                Workspace.WorkspaceBackground.prototype._init = function(monitorIndex, stateAdjustment) {
                    origBgInit.call(this, monitorIndex, stateAdjustment);
                    this.opacity = 0;
                    this.visible = false;
                    if (this._bin) {
                        this._bin.opacity = 0;
                        this._bin.visible = false;
                    }
                    if (this._backgroundGroup) {
                        this._backgroundGroup.opacity = 0;
                        this._backgroundGroup.visible = false;
                    }
                    if (this._bgManager) {
                        try {
                            if (this._bgManager.backgroundActor) {
                                this._bgManager.backgroundActor.opacity = 0;
                                this._bgManager.backgroundActor.visible = false;
                            }
                            this._bgManager.destroy();
                        } catch (e) {}
                        this._bgManager = null;
                    }
                };

                this._origWorkspaceBgUpdateRadius = Workspace.WorkspaceBackground.prototype._updateBorderRadius;
                Workspace.WorkspaceBackground.prototype._updateBorderRadius = function() {
                    this.opacity = 0;
                    this.visible = false;
                    if (this._bin) {
                        this._bin.opacity = 0;
                        this._bin.visible = false;
                    }
                    if (this._bgManager?.backgroundActor) {
                        this._bgManager.backgroundActor.opacity = 0;
                        this._bgManager.backgroundActor.visible = false;
                    }
                };

                // Shell 51 also clips the background's corners from
                // _updateRoundedClipBounds(), which reads _bgManager.backgroundActor.
                // We destroy that manager on purpose (above), so the stock method
                // threw "this._bgManager is null" on every state change.
                const wbProto = Workspace.WorkspaceBackground.prototype;
                if (typeof wbProto._updateRoundedClipBounds === 'function') {
                    this._origWorkspaceBgClipBounds = wbProto._updateRoundedClipBounds;
                    const origClip = this._origWorkspaceBgClipBounds;
                    wbProto._updateRoundedClipBounds = function(...args) {
                        if (!this._bgManager?.backgroundActor)
                            return undefined;
                        return origClip.apply(this, args);
                    };
                }
            }

            const overviewControls = Main.overview._overview?._controls;
            if (overviewControls) {
                overviewControls.add_style_class_name('mission-control-view');

                const workspacesDisplay = overviewControls._workspacesDisplay;
                if (workspacesDisplay?._workspacesViews) {
                    for (const view of workspacesDisplay._workspacesViews) {
                        for (const ws of view._workspaces ?? []) {
                            if (ws._background) {
                                ws._background.opacity = 0;
                                ws._background.visible = false;
                                if (ws._background._bin) {
                                    ws._background._bin.opacity = 0;
                                    ws._background._bin.visible = false;
                                }
                                if (ws._background._backgroundGroup) {
                                    ws._background._backgroundGroup.opacity = 0;
                                    ws._background._backgroundGroup.visible = false;
                                }
                                if (ws._background._bgManager) {
                                    try {
                                        if (ws._background._bgManager.backgroundActor) {
                                            ws._background._bgManager.backgroundActor.opacity = 0;
                                            ws._background._bgManager.backgroundActor.visible = false;
                                        }
                                        ws._background._bgManager.destroy();
                                    } catch (e) {}
                                    ws._background._bgManager = null;
                                }
                            }
                        }
                    }
                }
            }
        } catch (e) {
            console.error('[MissionControl] Error setting overview background:', e);
        }
    }



    disable() {
        this._stopAddBtnWatch();
        if (this._syncTimerId) {
            GLib.source_remove(this._syncTimerId);
            this._syncTimerId = 0;
        }

        if (this._monitorsChangedId) {
            Main.layoutManager.disconnect(this._monitorsChangedId);
            this._monitorsChangedId = 0;
        }

        if (this._showingId) {
            Main.overview.disconnect(this._showingId);
            this._showingId = 0;
        }

        if (this._hidingId) {
            Main.overview.disconnect(this._hidingId);
            this._hidingId = 0;
        }

        if (this._childAddedId) {
            Main.layoutManager.overviewGroup.disconnect(this._childAddedId);
            this._childAddedId = 0;
        }

        if (this._wsSwitchedId) {
            global.workspace_manager.disconnect(this._wsSwitchedId);
            this._wsSwitchedId = 0;
        }
        if (this._wsAddedId) {
            global.workspace_manager.disconnect(this._wsAddedId);
            this._wsAddedId = 0;
        }
        if (this._wsRemovedId) {
            global.workspace_manager.disconnect(this._wsRemovedId);
            this._wsRemovedId = 0;
        }

        // Unpatch layout manager
        this._unpatchControlsLayout();
        this._unpatchThumbnailDnd();

        if (this._origWorkspaceBgInit) {
            Workspace.WorkspaceBackground.prototype._init = this._origWorkspaceBgInit;
            this._origWorkspaceBgInit = null;
        }
        if (this._origWorkspaceBgUpdateRadius) {
            Workspace.WorkspaceBackground.prototype._updateBorderRadius = this._origWorkspaceBgUpdateRadius;
            this._origWorkspaceBgUpdateRadius = null;
        }
        if (this._origWorkspaceBgClipBounds) {
            Workspace.WorkspaceBackground.prototype._updateRoundedClipBounds = this._origWorkspaceBgClipBounds;
            this._origWorkspaceBgClipBounds = null;
        }

        // Restore swipe gesture snap points
        this._unpatchTouchpadGesture();

        // Restore thumbnail activation behavior
        this._unpatchThumbnailActivate();

        // Restore top panel
        Main.panel.visible = true;
        Main.panel.opacity = 255;

        // Clean wallpaper
        for (const mgr of this._bgManagers) {
            try { mgr.destroy(); } catch (e) {}
        }
        this._bgManagers = [];
        if (this._overviewBgGroup) {
            try { this._overviewBgGroup.destroy(); } catch (e) {}
            this._overviewBgGroup = null;
        }

        // Clean top spaces bar & glass & add button
        if (this._topSpacesBar) {
            try { this._topSpacesBar.destroy(); } catch (e) {}
            this._topSpacesBar = null;
        }
        this._detachBarGlass();
        if (this._addWorkspaceBtn) {
            try { this._addWorkspaceBtn.destroy(); } catch (e) {}
            this._addWorkspaceBtn = null;
        }

        // Restore Search Entry
        try {
            const controls = Main.overview._overview?._controls;
            if (controls) {
                if (controls._searchEntryBin) {
                    controls._searchEntryBin.visible = true;
                    controls._searchEntryBin.opacity = 255;
                }
                if (controls._searchEntry) {
                    controls._searchEntry.visible = true;
                    controls._searchEntry.opacity = 255;
                }
                if (controls._searchController) {
                    controls._searchController.visible = true;
                }
            }
            const searchEntry = Main.overview.searchEntry;
            if (searchEntry) {
                searchEntry.visible = true;
                searchEntry.opacity = 255;
                const parent = searchEntry.get_parent?.();
                if (parent) {
                    parent.visible = true;
                    parent.opacity = 255;
                }
            }
        } catch (e) {}

        // Restore workspace shelf
        try {
            const controls = Main.overview._overview?._controls;
            if (controls?._thumbnailsBox) {
                const thumbnailsBox = controls._thumbnailsBox;
                if (this._origMaxThumbnailScale !== undefined) {
                    thumbnailsBox._maxThumbnailScale = this._origMaxThumbnailScale;
                    this._origMaxThumbnailScale = undefined;
                }
                if (this._origUpdateShouldShow) {
                    thumbnailsBox._updateShouldShow = this._origUpdateShouldShow;
                    this._origUpdateShouldShow = null;
                }
                if (this._origAddThumbnails) {
                    thumbnailsBox.addThumbnails = this._origAddThumbnails;
                    this._origAddThumbnails = null;
                }
                if (this._origWorkspacesChanged) {
                    thumbnailsBox._workspacesChanged = this._origWorkspacesChanged;
                    this._origWorkspacesChanged = null;
                }
                if (this._origAddThumbnail) {
                    thumbnailsBox._addThumbnail = this._origAddThumbnail;
                    this._origAddThumbnail = null;
                }

                if (thumbnailsBox._thumbnails) {
                    for (const t of thumbnailsBox._thumbnails) {
                        if (t._mcWallpaper) {
                            try {
                                if (t._mcWallpaperLoadedId) {
                                    t._mcWallpaper.disconnect(t._mcWallpaperLoadedId);
                                    t._mcWallpaperLoadedId = 0;
                                }
                                if (t._mcWallpaperChangedId) {
                                    t._mcWallpaper.disconnect(t._mcWallpaperChangedId);
                                    t._mcWallpaperChangedId = 0;
                                }
                                t._mcWallpaper.destroy();
                            } catch (e) {}
                            t._mcWallpaper = null;
                        }
                        t._mcEnhanced = false;
                    }
                }
            }
        } catch (e) {}

        for (const item of this._blurEffects) {
            try { item.actor.remove_effect(item.effect); } catch (e) {}
        }
        this._blurEffects = [];
    }
}
