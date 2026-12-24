import Clutter from 'gi://Clutter';
import {newVideoContent, setVideoFrame} from './liveVideoContent.js';
import Meta from 'gi://Meta';
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import Gst from 'gi://Gst';
import GstApp from 'gi://GstApp';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';

export class DesktopLiveWallpaperManager {
    constructor(extension) {
        this._extension = extension;
        this._videoPipeline = null;
        this._videoSink = null;
        this._videoTimerId = 0;
        this._busWatchId = 0;
        this._actors = [];
        this._paused = false;
        this._videoContent = null;
        this._currentFile = null;

        this._setupConfigMonitor();
        this._updateWallpaper();
    }

    _setupConfigMonitor() {
        try {
            let homeDir = GLib.get_home_dir();
            let configDir = Gio.File.new_for_path(GLib.build_filenamev([homeDir, '.config', 'pulsaros']));
            if (!configDir.query_exists(null)) {
                configDir.make_directory_with_parents(null);
            }
            this._monitor = configDir.monitor_directory(Gio.FileMonitorFlags.NONE, null);
            this._monitorId = this._monitor.connect('changed', (mon, file, other, eventType) => {
                let name = file.get_basename();
                if (name === 'live-wallpaper.json') {
                    this._updateWallpaper();
                }
            });
        } catch (e) {
            console.error("[DesktopLiveWallpaper] Failed to setup config monitor:", e);
        }
    }

    _getConfig() {
        try {
            let homeDir = GLib.get_home_dir();
            let cfgFile = Gio.File.new_for_path(GLib.build_filenamev([homeDir, '.config', 'pulsaros', 'live-wallpaper.json']));
            if (cfgFile.query_exists(null)) {
                let [ok, contents] = cfgFile.load_contents(null);
                if (ok) {
                    return JSON.parse(new TextDecoder().decode(contents));
                }
            }
        } catch (e) {}
        return null;
    }

    _isVideoFile(path) {
        if (!path) return false;
        let clean = path.toLowerCase();
        return clean.endsWith('.mp4') || clean.endsWith('.webm') || clean.endsWith('.mkv') || clean.endsWith('.mov') || clean.endsWith('.avi');
    }

    _updateWallpaper() {
        let cfg = this._getConfig();
        if (cfg && cfg.enabled && cfg.file && (cfg.type === 'video' || this._isVideoFile(cfg.file))) {
            let localPath = cfg.file.startsWith('file://') ? decodeURIComponent(cfg.file.substring(7)) : cfg.file;
            if (GLib.file_test(localPath, GLib.FileTest.EXISTS)) {
                if (this._currentFile !== localPath) {
                    this._startVideo(localPath);
                }
                return;
            }
        }
        this._stopVideo();
    }

    // One actor per monitor, sitting right above the static background and below everything else that lives in
    // the background group (desktop widgets, desktop icons): the widgets stay visible over the video.
    _placeActors() {
        let group = Main.layoutManager._backgroundGroup;
        if (!group || !this._actors)
            return;
        let managers = Main.layoutManager._bgManagers || [];
        let top = null;
        for (let child of group.get_children()) {
            if (managers.some(m => m.backgroundActor === child))
                top = child;
        }
        for (let actor of this._actors) {
            if (actor.get_parent() !== group)
                group.add_child(actor);
            if (top)
                group.set_child_above_sibling(actor, top);
            else
                group.set_child_at_index(actor, 0);
            top = actor;
        }
    }

    _buildActors() {
        for (let a of this._actors || [])
            a.destroy();
        this._actors = [];
        for (let [i, mon] of (Main.layoutManager.monitors || []).entries()) {
            let actor = new Clutter.Actor({
                name: `pulsaros-desktop-live-wallpaper-${i}`,
                x: mon.x, y: mon.y, width: mon.width, height: mon.height,
                reactive: false,
            });
            if (this._videoContent)
                actor.set_content(this._videoContent);
            this._actors.push(actor);
        }
        this._placeActors();
    }

    // A maximized or fullscreen window hides the desktop: stop decoding while it does.
    _desktopCovered() {
        let ws = global.workspace_manager.get_active_workspace();
        let primary = global.display.get_primary_monitor();
        return ws.list_windows().some(w =>
            !w.minimized && w.get_monitor() === primary &&
            w.get_window_type() === Meta.WindowType.NORMAL &&
            (w.is_fullscreen() || (w.maximized_horizontally && w.maximized_vertically)));
    }

    _startVideo(videoPath) {
        this._stopVideo();
        this._currentFile = videoPath;
        try {
            Gst.init(null);
            let videoUri = Gio.File.new_for_path(videoPath).get_uri();
            this._videoContent = null;
            this._buildActors();
            this._monitorsId = Main.layoutManager.connect('monitors-changed', () => this._buildActors());

            // Cover-crop to the primary monitor and cap the size: each frame is copied through JS, so a 4K
            // video is scaled down here instead of in the shell.
            let mon = Main.layoutManager.primaryMonitor || {width: 1920, height: 1080};
            let w = Math.min(1920, mon.width);
            let h = Math.max(2, Math.round(w * mon.height / mon.width / 2) * 2);
            let videoSinkBin = Gst.parse_bin_from_description(
                `aspectratiocrop aspect-ratio=${mon.width}/${mon.height} ! videoconvert ! videoscale ! videorate ! ` +
                `video/x-raw,format=RGBA,width=${w},height=${h},framerate=30/1 ! ` +
                'appsink name=sink emit-signals=false max-buffers=2 drop=true sync=true',
                true
            );
            this._videoPipeline = Gst.ElementFactory.make('playbin', 'desktop-live-wallpaper');
            this._videoPipeline.set_property('uri', videoUri);
            this._videoPipeline.set_property('video-sink', videoSinkBin);
            this._videoPipeline.set_property('audio-sink', Gst.ElementFactory.make('fakesink', 'desktop-audiosink'));
            this._videoSink = videoSinkBin.get_by_name('sink');

            let bus = this._videoPipeline.get_bus();
            bus.add_signal_watch();
            this._busWatchId = bus.connect('message::eos', () => {
                if (this._videoPipeline)
                    this._videoPipeline.seek_simple(Gst.Format.TIME, Gst.SeekFlags.FLUSH | Gst.SeekFlags.KEY_UNIT, 0);
            });

            this._paused = false;
            this._videoPipeline.set_state(Gst.State.PLAYING);

            this._coverTimerId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 1500, () => {
                if (!this._videoPipeline)
                    return GLib.SOURCE_REMOVE;
                let covered = this._desktopCovered();
                if (covered !== this._paused) {
                    this._paused = covered;
                    this._videoPipeline.set_state(covered ? Gst.State.PAUSED : Gst.State.PLAYING);
                }
                return GLib.SOURCE_CONTINUE;
            });

            this._videoTimerId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 33, () => {
                if (!this._videoSink || this._paused)
                    return GLib.SOURCE_CONTINUE;
                try {
                    let sample = this._videoSink.try_pull_sample(0);
                    if (sample) {
                        let s = sample.get_caps().get_structure(0);
                        let [, width] = s.get_int('width');
                        let [, height] = s.get_int('height');
                        let buffer = sample.get_buffer();
                        let [okMap, mapInfo] = buffer.map(Gst.MapFlags.READ);
                        if (okMap) {
                            let bytes = GLib.Bytes.new(mapInfo.data);
                            buffer.unmap(mapInfo);
                            if (!this._videoContent) {
                                this._videoContent = newVideoContent(width, height);
                                for (let a of this._actors)
                                    a.set_content(this._videoContent);
                            }
                            setVideoFrame(this._videoContent, bytes, width, height);
                        }
                    }
                } catch (pullErr) {}
                return GLib.SOURCE_CONTINUE;
            });
        } catch (e) {
            console.error("[DesktopLiveWallpaper] Failed to start live wallpaper:", e);
            this._stopVideo();
        }
    }

    _stopVideo() {
        this._currentFile = null;
        for (let id of ['_videoTimerId', '_coverTimerId']) {
            if (this[id]) {
                GLib.source_remove(this[id]);
                this[id] = 0;
            }
        }
        if (this._monitorsId) {
            Main.layoutManager.disconnect(this._monitorsId);
            this._monitorsId = 0;
        }
        if (this._busWatchId && this._videoPipeline) {
            this._videoPipeline.get_bus().disconnect(this._busWatchId);
            this._busWatchId = 0;
        }
        if (this._videoPipeline) {
            this._videoPipeline.set_state(Gst.State.NULL);
            this._videoPipeline = null;
        }
        this._videoSink = null;
        this._videoContent = null;
        for (let a of this._actors || [])
            a.destroy();
        this._actors = [];
    }

    destroy() {
        this._stopVideo();
        if (this._monitorId && this._monitor) {
            this._monitor.disconnect(this._monitorId);
            this._monitorId = 0;
        }
    }
}

const IGNORED_APPS = [
    'welcome.py',
    'recovery.py',
    'welcome',
    'recovery',
    'pulsaros-welcome',
    'pulsaros-recovery',
    'org.pulsaros.welcome',
    'org.pulsaros.recovery',
    'calamares',
    'io.calamares.calamares',
    'gnome-control-center',
    'org.gnome.Settings',
    'spotlight-gtk',
    'io.github.jeffshee.Hidamari',
    'hidamari',
    'pulsaros-live-wallpaper',
    'ding',
    'org.rastersoft.ding',
    'ding.js',
    'desktop-icons',
    'gcr-prompter',
    'polkit-gnome-authentication-agent-1'
];
