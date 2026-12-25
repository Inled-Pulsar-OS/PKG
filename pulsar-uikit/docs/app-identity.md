# App identity

Every app has one reverse-DNS **app id**, for example `es.example.Notes`. Choose a domain you control; Pulsar OS's own
apps use `es.inled.pulsar.*`. The id is used for:

* the Wayland `app_id` / X11 class (`uikit::App(name, UIKIT_DESKTOP_ID)`), which is how the shell matches a window to its
  dock icon, task switcher entry and notifications;
* the desktop entry `data/<id>.desktop`, which **must** carry `StartupWMClass=<id>`;
* the icon `data/<id>.svg`, installed as `<id>` in the hicolor theme.

## `uikit_app()`

```cmake
uikit_app(notes ID es.example.Notes SOURCES main.cpp window.cpp)
```

Signature: `uikit_app(<binary> ID <app id> SOURCES <files…> [NO_ICON] [DESKTOP_FILE <name>] [ICON_NAME <name>])`.

* Builds `<binary>` against `uikit::uikit`, defines `UIKIT_DESKTOP_ID="<id>"` for your sources, installs the binary to
  `bin/`, `data/<id>.desktop` to `share/applications/` and `data/<id>.svg` to `share/icons/hicolor/scalable/apps/`.
* `DESKTOP_FILE <name>` installs the entry under another file name (`notes.desktop`) so existing launcher pins keep
  working; the entry still needs `StartupWMClass=<id>`.
* `ICON_NAME <name>` installs the SVG a second time under that icon name.
* `NO_ICON` skips the icon install (the entry then names a theme icon, e.g. `Icon=accessories-calculator`).

## The `.desktop` file

```ini
[Desktop Entry]
Type=Application
Name=Notes
Name[es]=Notas
Comment=Write and organise notes
Exec=notes
Icon=es.example.Notes
StartupWMClass=es.example.Notes
Terminal=false
StartupNotify=true
Categories=Utility;TextEditor;
```

Without `StartupWMClass` (or with a different value) the dock shows a generic icon and groups the window under
the wrong entry. In code, pass the same string: `App app("notes", UIKIT_DESKTOP_ID);`. If you build without
`uikit_app()`, write the id literally: `App app("notes", "es.example.Notes");`.

Pulsar app ids: `es.inled.pulsar.{Calculator,Finder,Settings,SystemMonitor,VideoPlayer}`; the PulsarUI runtime keeps
`os.pulsar.PulsarUI`.

## The icon

A square SVG, the artwork the system draws in the dock (rounded square, macOS style, around 1024 units or a
`viewBox` you like). Keep detail readable at 32 px. Do not rely on `Icon=` pointing at a theme name unless every
theme you target provides it.
