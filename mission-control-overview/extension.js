import Shell from 'gi://Shell';
import Clutter from 'gi://Clutter';
import St from 'gi://St';
import Meta from 'gi://Meta';
import Gio from 'gi://Gio';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import * as Background from 'resource:///org/gnome/shell/ui/background.js';
import * as Workspace from 'resource:///org/gnome/shell/ui/workspace.js';
import { UnlockDialog } from 'resource:///org/gnome/shell/ui/unlockDialog.js';
import { Extension } from 'resource:///org/gnome/shell/extensions/extension.js';

const BAR_HEIGHT = 150;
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

        // 8. Dynamic Workspaces cleanup: collapse empty workspaces in the middle, keep one trailing empty
        this._wsSwitchedId = global.workspace_manager.connect('active-workspace-changed', () => {
            this._cleanEmptyWorkspaces();
        });
        this._cleanEmptyWorkspaces();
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
        if (this._topSpacesGlass) {
            try {
                this._topSpacesGlass.cleanup?.();
                this._topSpacesGlass.destroy();
            } catch (e) {}
            this._topSpacesGlass = null;
        }
        if (this._addWorkspaceBtn) {
            try { this._addWorkspaceBtn.destroy(); } catch (e) {}
            this._addWorkspaceBtn = null;
        }

        try {
            const monitor = Main.layoutManager.primaryMonitor;
            if (!monitor) return;

            this._topSpacesBar = new St.Widget({
                name: 'mission-control-spaces-bar',
                style_class: 'mission-control-spaces-bar',
                x: monitor.x,
                y: monitor.y,
                width: monitor.width,
                height: BAR_HEIGHT,
                reactive: false,
            });

            // 1. Check Liquid Glass extension and attach native BackdropGlass if active
            let glassAttached = false;
            if (this._isLiquidGlass()) {
                try {
                    const ext = Main.extensionManager.lookup('liquid-glass@thinkingcoding1231.gmail.com');
                    if (ext && ext.dir) {
                        const path = ext.dir.get_path();
                        const mod = await import(`file://${path}/dist/rendering/backdropGlass.js`);
                        if (mod && mod.BackdropGlass) {
                            let settings = null;
                            try {
                                settings = new Gio.Settings({ schema_id: 'org.gnome.shell.extensions.liquid-glass@thinkingcoding1231.gmail.com' });
                            } catch (e) {
                                settings = new Gio.Settings({ schema_id: 'org.gnome.shell.extensions.liquid-glass' });
                            }
                            const glass = new mod.BackdropGlass({
                                extensionPath: path,
                                settings: settings,
                                logger: ext._logger ?? console,
                                owner: 'mission-control-spaces-bar',
                            });
                            glass.reactive = false;
                            glass.setPadding(20);
                            glass.setIsDock(false);
                            glass.setMultiRegionMode(false);
                            glass.setShadowMaxRadius(40);
                            glass.set_position(monitor.x, monitor.y);
                            glass.set_size(monitor.width, BAR_HEIGHT);
                            glass.setResolution(monitor.width, BAR_HEIGHT);
                            glass.setGlassGeometry(0, 0, monitor.width, BAR_HEIGHT);

                            try {
                                glass.setTintColor(...hexToColorArray(settings.get_string('top-bar-tint-color')));
                                glass.setTintStrength(settings.get_double('top-bar-tint-strength'));
                                glass.setBlurRadius(settings.get_int('top-bar-blur-radius'));
                                glass.setCornerRadius(0);
                                glass.setBrightness(settings.get_double('top-bar-brightness'));
                                glass.setContrast(settings.get_double('top-bar-contrast'));
                                glass.setSaturation(settings.get_double('top-bar-saturation'));
                            } catch (e) {}

                            this._topSpacesGlass = glass;
                            Main.layoutManager.overviewGroup.insert_child_above(
                                this._topSpacesGlass,
                                this._overviewBgGroup ?? null
                            );
                            this._topSpacesGlass.visible = Main.overview.visible;
                            this._topSpacesBar.add_style_class_name('liquid-glass-mode');
                            glassAttached = true;
                        }
                    }
                } catch (err) {
                    console.warn('[MissionControl] Could not initialize BackdropGlass:', err);
                }
            }

            // 2. Fallback / Blur My Shell mode (Shell.BlurEffect)
            if (!glassAttached) {
                if (Shell.BlurEffect) {
                    try {
                        const blur = new Shell.BlurEffect({
                            brightness: 0.92,
                            sigma: 36,
                            mode: Shell.BlurMode.BACKGROUND,
                        });
                        this._topSpacesBar.add_effect_with_name('mission-control-blur', blur);
                        this._blurEffects.push({ actor: this._topSpacesBar, effect: blur });
                    } catch (e) {}
                }
            }

            // Insert bar into overviewGroup above wallpaper and glass
            Main.layoutManager.overviewGroup.insert_child_above(
                this._topSpacesBar,
                this._topSpacesGlass ?? this._overviewBgGroup ?? null
            );

            this._topSpacesBar.visible = Main.overview.visible;

            // 3. Apple Mission Control Add Workspace (+) Button on the far left
            this._setupAddWorkspaceButton(monitor);
        } catch (e) {
            console.error('[MissionControl] Error creating top spaces bar:', e);
        }
    }

    _setupAddWorkspaceButton(monitor) {
        if (this._addWorkspaceBtn) {
            try { this._addWorkspaceBtn.destroy(); } catch (e) {}
            this._addWorkspaceBtn = null;
        }

        try {
            const btnSize = 38;
            const btnY = monitor.y + Math.round((BAR_HEIGHT - btnSize) / 2);
            const btnX = monitor.x + monitor.width - 60;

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

            this._addWorkspaceBtn.connect('clicked', () => {
                try {
                    const time = global.get_current_time();
                    const wsMgr = global.workspace_manager;
                    const newWs = wsMgr.append_new_workspace(false, time);
                    if (newWs) {
                        newWs.activate(time);
                    }
                } catch (err) {
                    console.error('[MissionControl] Error adding workspace:', err);
                }
            });

            // Insert above topSpacesBar so it receives pointer events cleanly
            Main.layoutManager.overviewGroup.insert_child_above(
                this._addWorkspaceBtn,
                this._topSpacesBar
            );

            this._addWorkspaceBtn.visible = Main.overview.visible;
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

    _updateTopBarGeometry() {
        const monitor = Main.layoutManager.primaryMonitor;
        if (!monitor) return;
        if (this._topSpacesBar) {
            this._topSpacesBar.set_position(monitor.x, monitor.y);
            this._topSpacesBar.set_size(monitor.width, BAR_HEIGHT);
        }
        if (this._topSpacesGlass) {
            this._topSpacesGlass.set_position(monitor.x, monitor.y);
            this._topSpacesGlass.set_size(monitor.width, BAR_HEIGHT);
            this._topSpacesGlass.setResolution(monitor.width, BAR_HEIGHT);
            this._topSpacesGlass.setGlassGeometry(0, 0, monitor.width, BAR_HEIGHT);
            this._topSpacesGlass.syncSources?.();
        }
        if (this._addWorkspaceBtn) {
            const btnSize = 38;
            const btnY = monitor.y + Math.round((BAR_HEIGHT - btnSize) / 2);
            const btnX = monitor.x + monitor.width - 60;
            this._addWorkspaceBtn.set_position(btnX, btnY);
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
        this._cleanEmptyWorkspaces();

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
            this._addWorkspaceBtn.visible = true;
            this._addWorkspaceBtn.opacity = 0;
            this._addWorkspaceBtn.ease({
                opacity: 255,
                duration: 200,
                mode: Clutter.AnimationMode.EASE_OUT_QUAD,
            });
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

    _cleanEmptyWorkspaces() {
        try {
            if (!Meta.prefs_get_dynamic_workspaces())
                return;

            const wsMgr = global.workspace_manager;
            const n = wsMgr.n_workspaces;
            if (n <= 1)
                return;

            const time = global.get_current_time();
            const activeWs = wsMgr.get_active_workspace();

            // Find index of the last workspace with user windows
            let lastWithWindows = -1;
            for (let i = n - 1; i >= 0; i--) {
                const ws = wsMgr.get_workspace_by_index(i);
                const wins = ws.list_windows().filter(w => !w.is_on_all_workspaces() && !w.skip_taskbar);
                if (wins.length > 0) {
                    lastWithWindows = i;
                    break;
                }
            }

            // If no workspace has any windows, keep only workspace 0
            if (lastWithWindows === -1) {
                for (let i = n - 1; i >= 1; i--) {
                    const ws = wsMgr.get_workspace_by_index(i);
                    if (ws !== activeWs) {
                        wsMgr.remove_workspace(ws, time);
                    }
                }
                return;
            }

            // Remove any empty workspace in the middle (index < lastWithWindows)
            // and any extra empty workspaces at the end (index > lastWithWindows + 1)
            for (let i = n - 1; i >= 0; i--) {
                const ws = wsMgr.get_workspace_by_index(i);
                if (ws === activeWs)
                    continue;

                const wins = ws.list_windows().filter(w => !w.is_on_all_workspaces() && !w.skip_taskbar);
                if (wins.length === 0) {
                    if (i < lastWithWindows) {
                        wsMgr.remove_workspace(ws, time);
                        lastWithWindows--;
                    } else if (i > lastWithWindows + 1) {
                        wsMgr.remove_workspace(ws, time);
                    }
                }
            }

            // Ensure there is exactly ONE empty workspace at the end
            const newN = wsMgr.n_workspaces;
            const lastWs = wsMgr.get_workspace_by_index(newN - 1);
            const lastWins = lastWs.list_windows().filter(w => !w.is_on_all_workspaces() && !w.skip_taskbar);
            if (lastWins.length > 0) {
                wsMgr.append_new_workspace(false, time);
            }
        } catch (e) {
            console.error('[MissionControl] Error cleaning empty workspaces:', e);
        }
    }

    disable() {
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

        // Unpatch layout manager
        this._unpatchControlsLayout();

        if (this._origWorkspaceBgInit) {
            Workspace.WorkspaceBackground.prototype._init = this._origWorkspaceBgInit;
            this._origWorkspaceBgInit = null;
        }
        if (this._origWorkspaceBgUpdateRadius) {
            Workspace.WorkspaceBackground.prototype._updateBorderRadius = this._origWorkspaceBgUpdateRadius;
            this._origWorkspaceBgUpdateRadius = null;
        }

        // Restore swipe gesture snap points
        this._unpatchTouchpadGesture();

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
        if (this._topSpacesGlass) {
            try {
                this._topSpacesGlass.cleanup?.();
                this._topSpacesGlass.destroy();
            } catch (e) {}
            this._topSpacesGlass = null;
        }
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
                if (this._origMaxThumbnailScale !== undefined) {
                    controls._thumbnailsBox._maxThumbnailScale = this._origMaxThumbnailScale;
                    this._origMaxThumbnailScale = undefined;
                }
                if (this._origUpdateShouldShow) {
                    controls._thumbnailsBox._updateShouldShow = this._origUpdateShouldShow;
                    this._origUpdateShouldShow = null;
                }
            }
        } catch (e) {}

        for (const item of this._blurEffects) {
            try { item.actor.remove_effect(item.effect); } catch (e) {}
        }
        this._blurEffects = [];
    }
}
