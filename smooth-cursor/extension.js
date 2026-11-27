import St from "gi://St";
import Clutter from "gi://Clutter";
import GLib from "gi://GLib";
import Shell from "gi://Shell";
import Gio from "gi://Gio";
import Meta from "gi://Meta";

import { Extension } from "resource:///org/gnome/shell/extensions/extension.js";
import * as Main from "resource:///org/gnome/shell/ui/main.js";

import { Spring } from "./spring.js";

const DEFAULT_FALLBACK_SVG = "/usr/share/icons/MacTahoe-dark/cursors_scalable/default/default.svg";

export default class SmoothCursorExtension extends Extension {
  enable() {
    // 1. Auto-install invisible cursor theme if needed
    try {
      const iconDir = GLib.build_filenamev([GLib.get_user_data_dir(), "icons"]);
      const targetDir = GLib.build_filenamev([iconDir, "adwaita-invisible"]);

      const targetFile = Gio.File.new_for_path(targetDir);
      if (!targetFile.query_exists(null)) {
        GLib.mkdir_with_parents(iconDir, 0o755);
        const sourceDir = this.dir.get_child("adwaita-invisible").get_path();
        GLib.spawn_command_line_sync(`cp -r "${sourceDir}" "${iconDir}/"`);
      }
    } catch (e) {
      console.error("[SmoothCursor] Failed to install invisible cursor theme:", e);
    }

    this._settings = this.getSettings();
    this._settingsSignalIds = [];
    this._trackerSignals = [];

    this._interfaceSettings = new Gio.Settings({ schema_id: "org.gnome.desktop.interface" });
    this._originalCursorTheme = this._interfaceSettings.get_string("cursor-theme");

    if (this._originalCursorTheme !== "adwaita-invisible") {
      this._savedCursorTheme = this._originalCursorTheme;
      this._settings.set_string("saved-cursor-theme", this._savedCursorTheme);
    } else {
      this._savedCursorTheme = this._settings.get_string("saved-cursor-theme") || "MacTahoe-dark";
    }

    // Ensure adaptive mouse and touchpad profile is enabled by default
    try {
      const mouseSettings = new Gio.Settings({ schema_id: "org.gnome.desktop.peripherals.mouse" });
      if (mouseSettings.get_string("accel-profile") !== "adaptive") {
        mouseSettings.set_string("accel-profile", "adaptive");
      }
    } catch (e) {}

    const isEnabled = this._settings.get_boolean("enabled");
    if (isEnabled) {
      this._interfaceSettings.set_string("cursor-theme", "adwaita-invisible");
    }

    // Container actor
    this._cont = new Clutter.Actor({ reactive: false });

    // Cursor sprite actor
    this._cursorActor = new Clutter.Actor({ reactive: false });
    this._cont.add_child(this._cursorActor);

    // Fallback icon for initialization before first sprite arrives
    const currentSize = this._interfaceSettings.get_int("cursor-size") || 24;
    this._fallbackIcon = new St.Icon({
      icon_size: currentSize,
      fallback_icon_name: "pointer",
    });
    if (GLib.file_test(DEFAULT_FALLBACK_SVG, GLib.FileTest.EXISTS)) {
      this._fallbackIcon.gicon = Gio.icon_new_for_string(DEFAULT_FALLBACK_SVG);
    }
    this._cursorActor.add_child(this._fallbackIcon);

    this._settingsSignalIds.push(
      this._interfaceSettings.connect("changed::cursor-size", () => {
        const sz = this._interfaceSettings.get_int("cursor-size") || 24;
        this._fallbackIcon.icon_size = sz;
        this._settings.set_int("cursor-size", sz);
      })
    );

    this._settingsSignalIds.push(
      this._settings.connect("changed::enabled", () => {
        const en = this._settings.get_boolean("enabled");
        if (en) {
          this._interfaceSettings.set_string("cursor-theme", "adwaita-invisible");
          this._cont.visible = true;
          this._refreshCursor();
        } else {
          const orig = this._settings.get_string("saved-cursor-theme") || "MacTahoe-dark";
          this._interfaceSettings.set_string("cursor-theme", orig);
          this._cont.visible = false;
        }
      })
    );

    this._cont.visible = isEnabled;
    Shell.util_set_hidden_from_pick(this._cont, true);
    global.stage.add_child(this._cont);

    this._overviewShowingId = Main.overview.connect("showing", () => {
      global.stage.set_child_above_sibling(this._cont, null);
    });

    // Native cursor tracker connection
    this._cursorTracker = global.backend.get_cursor_tracker();
    if (this._cursorTracker) {
      const onCursorChanged = () => this._refreshCursor();
      const onVisibilityChanged = () => {
        const vis = this._cursorTracker.get_pointer_visible ? this._cursorTracker.get_pointer_visible() : true;
        this._cont.visible = this._settings.get_boolean("enabled") && vis;
      };

      const cId = this._cursorTracker.connect("cursor-changed", onCursorChanged);
      const vId = this._cursorTracker.connect("visibility-changed", onVisibilityChanged);
      this._trackerSignals.push(cId, vId);
    }

    const [coords] = this._cursorTracker.get_pointer();
    let initialX = coords.x;
    let initialY = coords.y;

    const getSpringConfig = () => ({
      damping: this._settings.get_int("spring-damping") || 42,
      stiffness: this._settings.get_int("spring-stiffness") || 450,
      mass: this._settings.get_int("spring-mass") || 1,
      adaptive: true,
    });

    const updatePhysics = () => {
      const sc = getSpringConfig();
      this._cursorX.baseDamping = sc.damping;
      this._cursorX.baseStiffness = sc.stiffness;
      this._cursorX.mass = sc.mass;
      this._cursorY.baseDamping = sc.damping;
      this._cursorY.baseStiffness = sc.stiffness;
      this._cursorY.mass = sc.mass;
    };

    this._settingsSignalIds.push(this._settings.connect("changed::spring-damping", updatePhysics));
    this._settingsSignalIds.push(this._settings.connect("changed::spring-stiffness", updatePhysics));
    this._settingsSignalIds.push(this._settings.connect("changed::spring-mass", updatePhysics));

    const springConfig = getSpringConfig();
    this._cursorX = new Spring({ ...springConfig, initial: initialX });
    this._cursorY = new Spring({ ...springConfig, initial: initialY });

    this._tickTime = GLib.get_monotonic_time() / 1000;

    // Initial shape load
    this._refreshCursor();

    this._timeoutId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 16, () => {
      try {
        this._tick();
      } catch (e) {
        console.error("[SmoothCursor] _tick error:", e);
      }
      return GLib.SOURCE_CONTINUE;
    });
  }

  _refreshCursor() {
    if (!this._cursorTracker || !this._cursorActor) return;

    try {
      const isVisible = this._cursorTracker.get_pointer_visible
        ? this._cursorTracker.get_pointer_visible()
        : true;
      if (!isVisible) {
        this._cont.visible = false;
        return;
      }
      if (this._settings.get_boolean("enabled")) {
        this._cont.visible = true;
      }

      const sprite = this._cursorTracker.get_sprite ? this._cursorTracker.get_sprite() : null;
      if (sprite) {
        let [hotX, hotY] = [0, 0];
        if (this._cursorTracker.get_hot) {
          [hotX, hotY] = this._cursorTracker.get_hot();
        }
        const w = sprite.get_width();
        const h = sprite.get_height();

        const content = Clutter.TextureContent.new_from_texture(sprite, null);
        this._cursorActor.set_content(content);
        this._cursorActor.set_size(w, h);
        this._cursorActor.set_translation(-hotX, -hotY, 0);

        if (this._fallbackIcon) {
          this._fallbackIcon.visible = false;
        }
      } else {
        // Fallback to default SVG if Mutter does not provide sprite
        this._cursorActor.set_content(null);
        if (this._fallbackIcon) {
          this._fallbackIcon.visible = true;
          this._cursorActor.set_size(this._fallbackIcon.icon_size, this._fallbackIcon.icon_size);
          this._cursorActor.set_translation(-4, -4, 0);
        }
      }
    } catch (e) {
      console.error("[SmoothCursor] _refreshCursor error:", e);
    }
  }

  _tick() {
    const isEnabled = this._settings.get_boolean("enabled");
    if (!isEnabled) {
      if (this._cont.visible) this._cont.visible = false;
      return;
    }

    const currentTime = GLib.get_monotonic_time() / 1000;
    let dt = (currentTime - this._tickTime) / 1000.0;
    if (dt > 0.05) dt = 0.016;
    this._tickTime = currentTime;

    const [coords] = this._cursorTracker.get_pointer();
    const ptrX = coords.x;
    const ptrY = coords.y;

    this._cursorX.set(ptrX);
    this._cursorY.set(ptrY);

    const x = this._cursorX.update(dt);
    const y = this._cursorY.update(dt);

    this._cont.set_position(Math.round(x), Math.round(y));
  }

  disable() {
    if (this._timeoutId) {
      GLib.Source.remove(this._timeoutId);
      this._timeoutId = null;
    }

    if (this._overviewShowingId) {
      Main.overview.disconnect(this._overviewShowingId);
      this._overviewShowingId = null;
    }

    for (const id of this._settingsSignalIds) {
      try { this._settings.disconnect(id); } catch (e) {}
      try { this._interfaceSettings.disconnect(id); } catch (e) {}
    }
    this._settingsSignalIds = [];

    if (this._cursorTracker) {
      for (const id of this._trackerSignals) {
        try { this._cursorTracker.disconnect(id); } catch (e) {}
      }
      this._trackerSignals = [];
    }

    // Restore original cursor theme
    try {
      const orig = this._settings.get_string("saved-cursor-theme") || "MacTahoe-dark";
      this._interfaceSettings.set_string("cursor-theme", orig);
    } catch (e) {
      console.error("[SmoothCursor] Could not restore cursor theme:", e);
    }

    if (this._cont) {
      this._cont.destroy();
      this._cont = null;
    }
  }
}
