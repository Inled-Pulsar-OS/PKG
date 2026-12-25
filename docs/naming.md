# Names in Pulsar OS

Pulsar OS has its own identity, and its apps and features carry names of their own. This page lists the names
used in the interface and the names they replace in older documents, packages and conversations.

Packages, commands and app ids carry the new names too (see [Package names](#package-names-old--new)). The old names stay as aliases, so updates, shortcuts and settings keep working.

| Former name | Pulsar OS name | Notes |
|---|---|---|
| Time Machine | **Flashback Machine** | Package `pulsaros-flashback-machine`. Keyword `timemachine` still finds it in search. |
| Spotlight, Spotlight Search | **Search Hub** | Package `pulsaros-search-hub`, binary `pulsaros-search-hub`. Keyword `spotlight` still finds it in search. |
| SF Pro Display, SF Pro Text, SF UI Text (interface font) | **Open Runde** (SIL OFL) | The UI font of the whole system: Regular, Medium, Semibold and Bold ship in `pulsaros-essential` (`/usr/share/fonts/pulsar-openrunde`), `pulsar-uikit` embeds the four weights, and the default GNOME interface font is `Open Runde 11`. The login screen bundles its own copy. |
| Fallback and dense text | **Inter** (SIL OFL) | Installed through `inter-font` (Arch) / `fonts-inter` (Debian), a dependency of `pulsaros-essential`. fontconfig (`60-pulsar-fonts.conf`) falls back to Inter for glyphs Open Runde lacks and for italics (Open Runde has none); the document font stays `Inter 11`. CJK comes from Noto Sans CJK. |
| SF Pro Rounded (rounded digits and labels) | **Open Runde** (SIL OFL) | Same family as the UI font; the clock's Soft style uses Semibold and Rounded uses Bold. |
| SF Mono (monospaced text) | **JetBrains Mono** (SIL OFL) | Recovery tools. |
| New York (serif clock digits) | **Newsreader** (SIL OFL) | Bundled in `pulsaros-gnome` with the other clock fonts. The clock font setting keeps its five choices: Soft, Rounded, Rails, Serif, Stencil. |
| SF Pro "Rails" and "Stencil" clock digits | **Barlow Condensed** and **Big Shoulders Stencil Display** (SIL OFL) | Same place. |
| SF Symbols font in the AirPods daemon | removed | The daemon already drew its icons with Nerd Font glyphs. |
| Lucide (icons of the Pulsar UIKit toolkit) | **Ionicons** (MIT) | Only `pulsar-uikit` and the apps drawn with it (Files, Player, Calculator, System Settings, System Monitor, App Store) use Ionicons. The rest of the interface (menu bar, Control Center, Notification Center, Isle, dock, widgets, PulsarSymbols theme, Recovery, Welcome) keeps its own icons. |
| Finder | **Files** | Package `pulsar-files`, binary `pulsar-files`, app id `es.inled.pulsar.Files`. The window, menus, cloud drives and settings all say Files. |
| QuickTime Player | **Player** | Package `video-player`. The `.mov` format is shown as "MOV Video". |
| Mission Control | **Overview** | Extension `overview@pulsar.local`; the workspace and window overview. |
| MacOS (virtual machine app) | **OS VM** | Package `pulsaros-reims-vgpu`, binary `pulsar-macvm`, app id `es.pulsaros.MacVM`. macOS versions are listed by number ("macOS 26"). |
| Apple.Tahoe (login theme) | **Pulsar** | Package `pulsaros-sddm`, theme folder `/usr/share/sddm/themes/Pulsar`. Updates move `Current=Apple.Tahoe` to `Current=Pulsar` by themselves. |
| Touch ID | **Fingerprint login** | Biometrics settings, Welcome, lock screen, login screen and Recovery. Spanish: "acceso por huella". |
| Face ID | **Face login** | Same places. Spanish: "acceso facial". |
| Touch ID & Face ID (settings page) | **Fingerprint & Face login** | System Settings, biometrics settings and Welcome. |
| Vibrant (Tahoe) | **Vibrant** | Glass style choice in System Settings. |
| macOS 26 Tahoe (Default) / macOS 27 Golden Gate (icon sets) | **Pulsar (Default)** / **Golden Gate** | Icon set picker in System Settings. Theme ids stay the same. |
| Tahoe (macOS) cursor | **Pulsar** | Cursor picker in System Settings. Theme ids stay the same. |
| `apple-hello/` (source folder) | `hello-animation/` | Source of the "hello" animation in Welcome. |
| Pulsar OS Tahoe (wallpaper name) | **Pulsar OS** | Only the visible name; the image file keeps its file name. |
| Dynamic Island Drop Shelf (FlyDrop) | **Isle drop shelf** | Package description only. |

## Package names (old → new)

Each new package declares the old one in `Provides`, `Conflicts` and `Replaces` (`provides`/`conflicts`/`replaces`
on Arch), so installing it removes the old one in the same step.

| Old | New | What moves by itself |
|---|---|---|
| `finder` (command `finder`, app id `es.inled.pulsar.Finder`) | `pulsar-files` (command `pulsar-files`, app id `es.inled.pulsar.Files`) | Commands `finder` and `files` still start it. On first login the settings folder `~/.config/uikit/finder` becomes `~/.config/uikit/files`, and the dock entry and default-app choices point to `pulsar-files.desktop`. |
| `pulsaros-timemachine` | `pulsaros-flashback-machine` | Command `pulsaros-timemachine` still works. The state folder in `/var/lib` moves with the package. |
| `pulsaros-spotlight-launcher` (command `pulsaros-spotlight`, extension `pulsaros-spotlight-launcher@inled.es`) | `pulsaros-search-hub` (command `pulsaros-search-hub`, extension `pulsaros-search-hub@inled.es`) | Command `pulsaros-spotlight` still works, so existing keyboard shortcuts keep working. The app moves its settings, history, scripts and caches to the `pulsaros-search-hub` folders on first run. The dock entry and the enabled extension are updated at login. |
| extension `mission-control-overview@pulsar.local` (inside `pulsaros-gnome`) | `overview@pulsar.local` | The enabled-extensions list is updated at login. |
| `pulsar-macvm` (app id `es.pulsaros.MacVM`) inside `pulsaros-reims-vgpu` | `pulsar-osvm` (app id `es.pulsaros.OsVM`) | Command `pulsar-macvm` still works. Virtual machines and the engine stay where they are. |
| icon `quicktime-player` of `video-player` | `video-player` | Same package. |
