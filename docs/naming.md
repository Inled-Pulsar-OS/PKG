# Names in Pulsar OS

Pulsar OS has its own identity, and its apps and features carry names of their own. This page lists the names
used in the interface and the names they replace in older documents, packages and conversations.

Package names, binaries, D-Bus names and settings keys are kept as they are, so updates keep working.

| Former name | Pulsar OS name | Notes |
|---|---|---|
| Time Machine | **Flashback Machine** | Package `pulsaros-timemachine`. Keyword `timemachine` still finds it in search. |
| Spotlight, Spotlight Search | **Search Hub** | Package `pulsaros-spotlight-launcher`, binary `pulsaros-spotlight`. Keyword `spotlight` still finds it in search. |
| SF Pro Display, SF Pro Text, SF UI Text (interface font) | **Inter** (SIL OFL) | Installed through `inter-font` (Arch) / `fonts-inter` (Debian), a dependency of `pulsaros-essential`. The login screen bundles its own copy. |
| SF Pro Rounded (rounded digits and labels) | **Open Runde** (SIL OFL) | Already shipped by `pulsaros-global-menu` and the login theme. |
| SF Mono (monospaced text) | **JetBrains Mono** (SIL OFL) | Recovery tools. |
| New York (serif clock digits) | **Newsreader** (SIL OFL) | Bundled in `pulsaros-gnome` with the other clock fonts. The clock font setting keeps its five choices: Soft, Rounded, Rails, Serif, Stencil. |
| SF Pro "Rails" and "Stencil" clock digits | **Barlow Condensed** and **Big Shoulders Stencil Display** (SIL OFL) | Same place. |
| SF Symbols font in the AirPods daemon | removed | The daemon already drew its icons with Nerd Font glyphs. |
| Finder | **Files** | Package `finder`, binary `finder`, app id `es.inled.pulsar.Finder`. The window, menus, cloud drives and settings all say Files. |
| QuickTime Player | **Player** | Package `video-player`. The `.mov` format is shown as "MOV Video". |
| Mission Control | **Overview** | Extension `mission-control-overview@pulsar.local`; the workspace and window overview. |
| MacOS (virtual machine app) | **OS VM** | Package `pulsaros-reims-vgpu`, binary `pulsar-macvm`, app id `es.pulsaros.MacVM`. macOS versions are listed by number ("macOS 26"). |
| Apple.Tahoe (login theme) | **Pulsar** | Package `pulsaros-sddm`, theme folder `/usr/share/sddm/themes/Pulsar`. Updates move `Current=Apple.Tahoe` to `Current=Pulsar` by themselves. |
| Touch ID | **Fingerprint login** | Biometrics settings, Welcome, lock screen, login screen and Recovery. Spanish: "acceso por huella". |
| Face ID | **Face login** | Same places. Spanish: "acceso facial". |
| Touch ID & Face ID (settings page) | **Fingerprint & Face login** | System Settings, biometrics settings and Welcome. |
| Vibrant (Tahoe) | **Vibrant** | Glass style choice in System Settings. |
| macOS 26 Tahoe (Default) / macOS 27 Golden Gate (icon sets) | **Pulsar (Default)** / **Golden Gate** | Icon set picker in System Settings. Theme ids stay the same. |
| Tahoe (macOS) cursor | **Pulsar** | Cursor picker in System Settings. Theme ids stay the same. |
| Apple iCloud Drive entry (Pulsar Cloud) | **Cloud drive** | Generic cloud account in the cloud wizard and System Settings; the rclone backend is unchanged, so existing mounts keep working. |
| `apple-hello/` (source folder) | `hello-animation/` | Source of the "hello" animation in Welcome. |
| Pulsar OS Tahoe (wallpaper name) | **Pulsar OS** | Only the visible name; the image file keeps its file name. |
| Dynamic Island Drop Shelf (FlyDrop) | **Isle drop shelf** | Package description only. |
