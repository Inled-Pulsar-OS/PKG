# Pulsar OS – PKG (Package Sources)  

> [!IMPORTANT]
> **Pulsar OS 2.0 Package Status & Deprecations**  
> This repository contains the source code of the packages for **Pulsar OS** (Bitten Fruit) and its version for NAS servers **Tube OS**. Below are the current system packages, new components introduced in version 2.0, and formally **deprecated/discontinued** packages that should no longer be included in new images or installations.

This repository stores the code of the Pulsar OS packages, which are developed for both Debian and Arch.  
These packages include a `prepare-assets.sh` file whose task is to place the assets in the staging so that they are then packaged for the Arch or Debian system. Packages can be compiled and installed locally (for the development process) but to be deployed to users they are always packaged from GH Actions, guaranteeing reproducibility and trust. The packages are deployed to the [APT Inled](https://apt.inled.es) repository (called apt but it is really a pacman, dnf and apt repository). These packages are then used to create the ISO (also from GH Actions) as well as to provide new functionalities to users who have the system already installed.  

This repository contains all packages for all Pulsar OS distributions, which are currently Bittenfruit and Tube OS.  

You may want to [check the ISO repository](https://github.com/Inled-Pulsar-OS/ISO) to learn how the ISO image is built.

**Want to tune the Pulsar UI Liquid Glass?** See [LIQUID-GLASS-TUNING.md](LIQUID-GLASS-TUNING.md).

---

## Outdated packages

The following packages are marked as **deprecated** or have been completely **deprecated** in Pulsar OS 2.0:

| Package | Status | Reason/Replacement |
|---|---|---|
| `pulsar-store` | **Discontinued / Removed** | The previous Pulsar Store has been retired and is not included in the ISO or installation. Package and software management is done using the system's native tools, Flatpak and AppInstall. ||
| `pulsaros-control-center-button` | **Obsolete** | Replaced by native integration in GNOME Shell via `pulsaros-control-center`, `Pulsar-CC-27-Gnome` and `Pulsar-Notification-Center`. |
| `scrcpy` | **Obsolete (Packaged)** | Legacy internal packaging; It directly uses the official upstream package provided by the Arch/Debian repositories. |
| `hblock` | **Obsolete** | Redistributed binary package replaced by modern integrated solution `pulsaros-hblock` and firewall `pulsaros-firewall`. |
| `nautilus` (Files, GNOME Files fork) | **Replaced** | Replaced by our own file manager, **`pulsar-files`** (Files, formerly Finder), which declares `Provides/Replaces: nautilus`. Kept in the repository only for reference. |
| `pulsaros-control-center` (GNOME Control Center fork) | **Replaced** | Replaced by our own **`system-settings`** (Pulsar Settings), which declares `Provides/Replaces: gnome-control-center`. |

---

## What each program does

### Branding, identity & content

| Package | What it does |
|---|---|
| `pulsaros-branding` | Brands the base OS as **Pulsar OS "Bitten Fruit"**: ships `/etc/os-release`, `/etc/issue`, hostname conventions and system identity files. |
| `pulsaros-emoji-fonts` | Installs **Google Noto Color Emoji**, the standard emoji font of Linux desktops, so every application gets full color-emoji support. |
| `pulsar-pear-sound-theme` | macOS-like **system sound theme**: alerts, notifications, volume changes, device connection, trash and dialog sounds for Linux desktop environments. |
| `pulsaros-bootsound` | Plays the official **startup sound** at boot with `aplay` through a systemd service. |
| `pulsar-boot-icons` | High-resolution **bootloader icons** (live and installed boot entries) used by the rEFInd and GRUB themes. |
| `pulsaros-essential` | System glue for the desktop & live environment: ships default locales, network interfaces, official wallpapers (registered in GNOME), passwordless sudo/polkit for the `live` user, NVIDIA VRAM-preservation modprobe options, systemd sleep configuration for hibernation and default MIME associations. |

### Boot & login

| Package | What it does |
|---|---|
| `pulsaros-plymouth` | macOS-like **Plymouth boot splash**, replacing the default Debian/Arch boot logos. |
| `pulsaros-grub` | macOS-like **GRUB theme** (bootloader menu), packaged and configured for BIOS/EFI installs. |
| `pulsaros-refind` | **rEFInd** configuration with a macOS-style theme, packaged from the Inled rEFInd theme repository with single-label clean icons. |
| `pulsaros-sddm` | Makes **SDDM** the default display manager using the **Pulsar** login theme (formerly Apple.Tahoe; video-wallpaper capable). Keeps the gdm3 libraries so GNOME screen locking keeps working. |
| `pulsaros-hibernate` | Hibernation UX: shows a **Plymouth progress splash** during hibernation (covering the NVIDIA VRAM save and the kernel-image write) and a **resume-offset guardian** that verifies at every boot that the rEFInd `resume_offset` matches the real `/swapfile` geometry, repairing it automatically if the swapfile is recreated or moved. |

### Desktop & GNOME (the macOS-like experience)

| Package | What it does |
|---|---|
| `pulsaros-theme` | **MacTahoe GTK theme** (GTK3/GTK4) and **MacTahoe icon theme**, compiled and applied system-wide and to new users via `/etc/skel`. |
| `pulsaros-gnome` | The Pulsar desktop extension layer: downloads and preinstalls a curated stack of GNOME Shell extensions, compiles and installs **Pulsar Dock** and **Liquid Glass**, and injects GSchema overrides + dconf databases that produce the macOS-like desktop out of the box. |
| `Pulsar-Dock` | Inled fork of Dash-to-Dock maintained for Pulsar OS with smart dynamic autohide, macOS bottom placement, and subtle indicators. |
| `Pulsar-Liquid-Glass` | Translucent glass effects engine for GNOME Shell, producing frosted glass visuals for dock, panels, and system popups. |
| `Pulsar-CC-27-Gnome` | Modular macOS-style **Control Center** for GNOME Shell with quick toggles for Wi-Fi, Bluetooth, FlyDrop, Display Brightness, and Sound. |
| `Pulsar-Notification-Center` | Native macOS-styled **Notification Center** for GNOME Shell with grouped alerts, widgets, and clean dismissal. |
| `pulsaros-global-menu` | Large in-house GNOME Shell extension (Wayland): **Mac-style global application menus** in the top bar (Pulsar menu, File/Edit/View…, power-off/restart dialogs with countdown) plus a full-screen **custom lock screen**. |
| `pulsaros-isle` | **Isle**, a notch-style island for the GNOME top bar (music with lyrics, timer, calendar, clipboard/file shelf, app usage). Its ✦ button opens Sayri and its Shelf sends files with FlyDrop. Replaces `pulsaros-notchnux`. |
| `pulsaros-control-center` | Custom compile of **GNOME Control Center** with Pulsar OS patches: Appearance panel with Live Wallpaper engine, Liquid Glass effects, macOS-style accent colors and custom layout. |
| `pulsar-desktop-icons` | Fluid, minimalist desktop icon manager designed specifically for Pulsar OS. |
| `no-overview` | Lightweight GNOME extension that prevents the Activities Overview from launching at login, booting directly with the desktop focused. |
| `pulsaros-ui-tweaks` | Fine-grained shell configuration suite: startup behavior, icon sizes, panel margins, and fluid animations. |
| `pulsaros-search-hub` | **Search Hub** (formerly Spotlight): native Rust/GTK4 search window with full-text file & application search powered by GNOME Tracker/TinySPARQL (`localsearch`). |
| `nautilus` | **Files**, the Pulsar OS file manager: custom build of GNOME Files with macOS layout, real-time **folder color tagging** and per-color filters in the sidebar. |
| `pulsaros-live-wallpaper` | **Animated / video wallpaper engine and daemon**: plays MP4, WebM, GIF, MKV and WebP wallpapers natively through the Hidamari engine, synchronized across desktop, lock screen, and SDDM login screen. |
| `pulsaros-cloud` | **Cloud drives in Files sidebar**: wrapper around `rclone` that mounts cloud accounts (Google Drive, OneDrive, iCloud or any rclone backend) under `~/Cloud/<name>`. |

### Apps, assistants & utilities

| Package | What it does |
|---|---|
| `pulsaros-welcome` | First-boot **Welcome / OOTB** application: native onboarding with an animated "hello" screen, real-time configuration progress bar, live log viewer, and user setup. |
| `pulsaros-recovery` | **Recovery & installer UI** in the style of macOS Recovery: full-screen GTK4/Libadwaita interface with Recovery Utilities (Install Pulsar OS, Seafari browser, Disk Utility/GParted, Flashback Machine), Btrfs repair, and multi-boot installers. |
| `pulsaros-firewall` | Modern desktop firewall interface built on UFW: simple toggles, connection profiles, and port management without terminal commands. |
| `pulsaros-vpn` | Integrated VPN manager for WireGuard and OpenVPN configurations with instant top-bar status and connection control. |
| `pulsaros-feedback` | User feedback and bug reporting assistant for submitting diagnostics and improvement suggestions. |
| `pulsaros-whatsnew` | Interactive release notes and update showcase dialog displayed automatically after system upgrades. |
| `pulsaros-hblock` | System-wide ad, tracking, and malware blocker with interactive GTK4 management interface. |
| `pulsaros-flashback-machine` | **Flashback Machine** (formerly Time Machine): **continuous backup suite**: local Btrfs snapshots synced with restic to USB drives, Samba/NAS shares, and cloud storage. |
| `pulsaros-circle-to-search` | **Draw to Search**: draw circles with the pointer (or press the shortcut), select a screen region for real-time OCR (Tesseract), AI analysis with Sayri, or Google visual search. Also **Shake to find**: shaking the pointer makes the cursor grow. |
| `pulsaros-flydrop` | **FlyDrop: local file sharing with nearby devices.** Self-contained Python daemon speaking the LocalSend v2 protocol on LAN with GTK4 UI, Nautilus right-click integration. |
| `pulsaros-flyplay` | **FlyPlay: screen casting to Chromecast.** Python D-Bus daemon (`org.pulsaros.FlyPlay`): mDNS discovery, Mutter ScreenCast capture, GStreamer H.264/AAC fragmented-MP4 over HTTP, own Cast V2 client. |
| `sayri` | **Voice AI assistant**: floating orb (GTK4 layer-shell), local speech-to-text with whisper.cpp, Piper TTS, and agentic integrations. |
| `pulsaros-update` | Graphical system update assistant for scheduled and on-demand maintenance of Arch and Debian packages. |
| `calculator` | **Calculator**: a macOS-style calculator written in C++20 on the **Mayonnaise** toolkit (SDL3, Vulkan/OpenGL) with Liquid Glass styling. Basic and scientific keypads, operator precedence and parentheses, memory, 2nd functions, degrees/radians, macOS-style percentages (`50 + 10 % = 55`), repeated `=`, keyboard/numpad input and locale-grouped numbers. Replaces `gnome-calculator`. |
| `finder` | **Files** (formerly Finder): macOS-style file manager written in C++20 on the **Mayonnaise** toolkit with Pulsar OS customizations. Icons, List and Columns views, spacebar Quick Look + thumbnails for images, videos and PDFs, sidebar with Applications shortcut and color tags, right-click menu with ZIP compression, Move to, FlyDrop sharing and color tags, file picker mode for system file dialogs, and Liquid Glass controls. |
| `system-monitor` | **System Monitor**: macOS Activity Monitor-style process and resource monitor (CPU, memory, disk, network, per-process icons from the system icon theme), translated into English, Spanish, French and Italian. |
| `system-settings` | **Settings**: macOS System Settings-style control center for the desktop, network, display, sound, power, keyboard, users and privacy, translated into English, Spanish, French and Italian. |
| `pulsaros-reims-vgpu` | **OS VM** (formerly MacOS): simple GTK4/Libadwaita front-end for [reims-vgpu](https://github.com/steelbrain/reims-vgpu), which runs macOS VMs with accelerated graphics on the host's Vulkan driver. Runs `reims-ctl doctor`, creates VMs choosing the macOS version, CPUs, memory, disk and resolution, switches their window between a normal window and a borderless fullscreen one, and starts, stops and deletes them. |

### Tube OS (NAS / home-server line)

| Package | What it does |
|---|---|
| `tube-os-dash` | **Tube OS Dashboard**: web dashboard and app orchestrator for Tube OS — Docker app management, storage, disk health, and cloud mounts. |
| `tubeos-installer` | **Headless web installer / OOTB setup** for Tube OS: browser-accessible installer at `http://tubeos.local` for complete disk install and setup without HDMI. |
| `tubeos-branding` | Logos, icons, and branding assets for Tube OS. |
| `tubeos-plymouth` | Animated Plymouth boot splash for Tube OS. |
| `tubeos-ui` | Specialized system utilities and management interfaces for Tube OS. |

### Support folders & scripts

| Path | What it is |
|---|---|
| `arch/` | `PKGBUILD`s packaging all Pulsar OS components for the **Arch Linux** edition of the ISO. |
| `hello-animation/` | Source of the "hello" boot animation used by the Welcome app (formerly `apple-hello/`). |
| `.github/workflows/` | CI that compiles the packages (`build-packages.yml`) and deploys them to the Inled central repository. |
| `package-and-deploy.sh` | Builds packages into `.deb` / `.pkg.tar.zst` and deploys them to local and central repositories. |
| `install-local.sh` / `install-spotlight-local.sh` | Local-development installers (global menu / Search Hub extension). |
| `test-*.sh`, `check-repo-versions.sh`, `test-installer-mounts.py` | Testing and repo-health helpers. |
| `build/` | Local build staging (`.deb` output), not source. |

---

## Derivatives

PulsarOS couldn't get this far if it weren't for all the projects it uses:  
> [!NOTE]
> **Is your project or your name missing, or is the attribution wrong?** That is our mistake, not intentional.
> Write to **[hi@inled.es](mailto:hi@inled.es)** and we will add or fix it right away
> (you can also reach us on Discord or Telegram).

### Forks & upstream derivatives

| Package | Derives from / built around |
|---|---|
| `nautilus` (Files) — *no longer used; replaced by `pulsar-files`* | **GNOME Files / Nautilus** (GNOME Project) — custom macOS-inspired fork, GPL-3.0. Built from the Inled fork repo (git submodule `Inled-Pulsar-OS/finder`). |
| `pulsaros-control-center` — *no longer used; replaced by `system-settings`* | **GNOME Control Center** (GNOME Project) — recompiled from upstream GNOME source with Pulsar OS patches (same overlay as the Arch edition). |
| `pulsaros-circle-to-search` | **Shotzy** by *SamkitJain660* (EGO extension #9707) — fork that adds the Sayri AI query box, Google Lens/visual search and screenshot uploader. Keeps Shotzy's GPL-3.0 license. |
| `pulsaros-isle` → `isle@zickrian.github.io` | **Isle** by *zickrian* (`zickrian/isle`, GPL-3.0-or-later) — an existing third-party notch/island extension. Inled builds its service from upstream's source and ships the extension with small Pulsar OS changes (see `pulsaros-isle/PULSAR-CHANGES.md`). Upstream code is not original Inled work. |
| `hblock` — *no longer used; replaced by `pulsaros-hblock` and `pulsaros-firewall`* | **hblock** v3.5.1 by *Héctor Molinero Fernández* (`hectorm/hblock`, MIT) — repackaged verbatim for Pulsar OS with the extra `hblock.service` / `hblock.timer` systemd units and the Pulsar blocklist defaults. |
| `pulsaros-hblock` | Original Inled GTK4/Libadwaita switch & statistics UI built **around hblock**; the blocking engine itself is upstream `hectorm/hblock`. |
| `pulsaros-flydrop` | Original Inled **Python/GTK4 + GNOME Shell** code, written as an independent reimplementation of the **LocalSend v2 wire protocol** so FlyDrop interoperates with LocalSend devices. **No LocalSend source is bundled.** The sharing UI is in-house, over the same LocalSend transport. |
| `pulsaros-gnome` → `pulsar-dock@inled.es` | **Dash-to-Dock** (micheleg/dash-to-dock) — Inled fork maintained at `Inled-Pulsar-OS/dash-to-dock`. |
| `pulsaros-gnome` → `liquid-glass@…` | **Liquid Glass** GNOME extension by *thinkingcoding1231* / *ryohsuke1231* — upstream repository at `ryohsuke1231/liquid-glass`. |
| `pulsaros-gnome` (other extensions) | Bundles selected EGO extensions as-is: **Blur my Shell** (aunetx), **Wiggle** (mechtifs, patched for GNOME 50), **Compiz alike magic lamp effect** (hermes83), **Just Perfection**, **Notification Banner Position** (drugo), **No overview** (fthx), **Desktop Icons NG / ding** (rastersoft), **GSConnect** (andyholmes), **GNOME UI Tune** (itstime.tech), **AppIndicator & KStatusNotifierItem** (rgcjonas) and **User Themes**. |
| `pulsaros-essential` | **Fildem HUD** (*gonzaarcr/Fildem*, the Unity-HUD-style global menu) — Inled fork at `InledGroup/Fildem`, shipped with Pulsar OS patches. |
| `gnome-macos-remap-wayland` | **gnome-macos-remap** project config (Inled fork repo) on top of the **xremap** key-remapper (`xremap/xremap`). |
| `pulsaros-live-wallpaper` | Built around the **Hidamari** video-wallpaper engine (`io.github.jeffshee.Hidamari`), extended with Pulsar's own daemon and GNOME/SDDM/lock-screen sync. |
| `pulsaros-sddm` → `Pulsar` login theme | **Sonoma-SDDMT** by *zayronxio*, with components/credits to *varlesh* (rounded), *joshuakraemer* (sddm-theme-dialog), *surajmandalcell* (Elegant-sddm) and the SDDM team. |
| `pulsaros-theme` | **MacTahoe GTK + icon themes**, maintained by Inled (`Inled-Pulsar-OS/MacTahoe-gtk-theme`, `MacTahoe-icon-theme`). |
| `pulsaros-grub` | **macOS-like GRUB theme**, maintained by Inled (`Inled-Pulsar-OS/grub.theme`). |
| `pulsaros-refind` | **macOS rEFInd theme**, maintained by Inled (`Inled-Pulsar-OS/refind-mac-theme`), applied on top of **rEFInd** (rEFInd project). |
| `pulsaros-plymouth` | **macOS-like Plymouth theme**, maintained by Inled (`Inled-Pulsar-OS/plymouth-macoslike`), on **Plymouth** (Canonical/Red Hat boot splash). |
| `tube-os-dash` | **CasaOS** by *IceWhale* — rebranded/adapted as the Tube OS dashboard (UI and backend are CasaOS-based; its app store pulls from the **Inled CasaOS app store** and the **big-bear-casaos** store). |
| `pulsaros-search-hub` | Original **Rust/GTK4** application and extension; search backend is **GNOME Tracker / TinySPARQL** (`localsearch`). Shown in the UI as *Search Hub* (formerly Spotlight). |
| `pulsaros-cloud` | Wrapper around **rclone** (rclone project) — original UI/sidebar integration. |
| `pulsaros-flashback-machine` | Original Pulsar OS application; engine built on **Btrfs** snapshots + **restic** + **rclone**. Concept mirrors macOS Time Machine. Shown in the UI as *Flashback Machine* (formerly Time Machine). |
| `pulsaros-hibernate` | Original Pulsar OS logic on **Plymouth** and **systemd**; also keeps the NVIDIA hibernate requirements in mind. |
| `pulsaros-welcome` | Original **Tauri (Rust + React)** application. Its "hello" animation is the **hello** CodePen original by *steef* (see below). |
| `sayri` | Original **Python/GTK4** assistant by Inled. Speech stack: **whisper.cpp** (STT) and **Piper** (TTS); designed as a lighter, sandboxed alternative to OpenClaw-style agents for any OpenAI-compatible API. |
| `pulsaros-global-menu`, `pulsaros-control-center-button`, `pulsaros-recovery`, `driverman`, `pulsaros-island`, `pulsaros-update`, `dockermigrate`, `tubeos-installer`, `tubeos-plymouth`, `tubeos-branding`, `tubeos-ui`, `pulsaros-branding`, `pulsaros-bootsound`, `pulsar-pear-sound-theme`, `pulsar-boot-icons`, `pulsaros-emoji-fonts`, `pulsaros-meta` | **Original Inled / Pulsar OS work** — no third-party upstream (content may be inspired by macOS visuals, but the code is original). |
| `scrcpy` | **scrcpy** (Genymobile) — repackaged as-is for Pulsar OS. |
| `calculator`, `finder` | **Mayonnaise** by *egely* (`egely1337/mayonnaise`) — built from the toolkit with Pulsar OS Liquid Glass styling and desktop integrations (Quick Look video/PDF previews, color tags, ZIP, FlyDrop, file picker). GPL-3.0. |
| `hello-animation/` | The "hello" animation by **steef** (CodePen: steefmaster/MWvdyGb), MIT — the same animation the Welcome app embeds. |
| `pulsaros-airpods` (`daemon/`) | AirPods daemon: a modified copy of **omarchy-pods**, itself a fork of **librepods** by *Kavish Devar* (`kavishdevar/librepods`, GPL-3.0), who reverse-engineered the Apple AAP protocol. Chain, changes and re-sync steps in `pulsaros-airpods/daemon/UPSTREAM.md`. |
| `pulsaros-facetimehd-dkms` | **facetimehd** camera driver for Apple FaceTime HD cameras by *Patrik Jakobsson*, *Sven Schnelle* and contributors (`patjak/facetimehd`, GPL) — firmware tooling from `patjak/facetimehd-firmware`. |
| `pulsaros-gtk-jelly` | Patch (jelly physics, traffic-light buttons) applied over **GTK 4** (GTK Project, LGPL-2.1-or-later); GTK itself is upstream. |
| `pulsaros-drivers` | Hardware profile and PCI-id tables derived from **chwd** (CachyOS, GPL-3.0); see `pulsaros-drivers/usr/share/pulsaros-drivers/NOTICE`. |
| `pulsar-uikit`, `pulsar-widgetkit` | In-house toolkits. They bundle **Ionicons** (Ionic, MIT), the **Inter** typeface (The Inter Project Authors, OFL-1.1) and parts of **MyGo** (egoist, MIT); widgetkit's Liquid Glass is a port based on the MIT-licensed extension by *Ryosuke Watanabe*. Exact texts in each package's `NOTICE` / `third_party/`. |
| `pulsar-files` | Based on the **Mayonnaise** framework demo app by *egely* (`egely1337/mayonnaise`), GPL-3.0. |
| `Pulsar-Dock` | Fork of **Dash-to-Dock** (`micheleg/dash-to-dock`, GPL-2.0-or-later) — see `Pulsar-Dock/COPYING`. |
| `Pulsar-Liquid-Glass`, `Pulsar-CC-27-Gnome` | Forks of the **Liquid Glass** GNOME Shell extension by *Ryosuke Watanabe* (`ryohsuke1231/liquid-glass`, MIT). The Control Center (`Pulsar-CC-27-Gnome`) and the Liquid Glass adaptations for Pulsar OS are also the work of **Agnell02010** (Angelo). |
| `Pulsar-Notification-Center` | Notification centre by **Agnell02010** (© 2026), adapted for Pulsar OS. |
| `compiz-windows-effect` | **Compiz windows effect** by *hermes83* (`hermes83/compiz-windows-effect`, GPL-3.0). |
| `smooth-cursor` | **Smooth Cursor** extension by *danMoksh* (`smooth-cursor@danMoksh.github.io`). |
| `blur-my-shell`, `compiz-alike-magic-lamp-effect`, `gnome-shell-extension-appindicator`, `no-overview` | Inled-maintained forks of **Blur my Shell** (*aunetx*), **Compiz alike magic lamp effect** (*hermes83*), **AppIndicator and KStatusNotifierItem Support** and **No overview** (*fthx*); each keeps its own license and authors (`LICENSE`, `AUTHORS.md`). |
| `pulsaros-vpn` | Front-end for **Tailscale** (Tailscale Inc., BSD-3-Clause) and **Android Debug Bridge** (AOSP, Apache-2.0); neither is modified. |
| `pulsar-widget-codexbar` | Widget that reads the output of the **CodexBar** CLI (third-party; not bundled). |
| `pulsar-thumbnailer` | Original code (GPL-3.0) written from public format specifications; links to cairo, pango, poppler, librsvg, libheif, libjxl, LibRaw, FFmpeg… — see its `NOTICE`. |

### Contributors

Thanks to the people who have sent code to this repository: **Victor Rosario** (Victor1890), **Angelo** (Agnell02010),
**Adilson Grima** and the Inled Group team. If your contribution is not credited, write to **hi@inled.es**.

---

## License

All **original code** written by Inled for Pulsar OS / Tube OS is licensed under
the **MIT license (Inled)** — see [license.inled.es](https://license.inled.es).

Programs that are forks or derivatives of third-party projects keep the license
of their upstream, as required by it. Notable examples:

- `nautilus` (Files) — derived from GNOME Files, **GPL-3.0**.
- `pulsaros-circle-to-search` — derived from Shotzy, **GPL-3.0**.
- `pulsaros-gnome` extensions — each keeps its own upstream license (GPL-2/3,
  MIT…), e.g. Dash-to-Dock and Liquid Glass forks.
- `pulsaros-sddm`'s `Pulsar` login theme — permissive ISC-style license (©
  Alexey Varfolomeev / varlesh).
- `hello-animation` — **MIT** (© steef, CodePen).
- `hblock` — **MIT** (© Héctor Molinero Fernández, `hectorm/hblock`), upstream
  v3.5.1 redistributed with our systemd units.
- `pulsaros-isle` — **GPL-3.0-or-later** (© zickrian, `zickrian/isle`; Inter font under OFL-1.1),
  Pulsar OS modifications applied on top.
- `pulsaros-flydrop` — the package code is original Inled code, **MIT-INLED**;
  it implements the **LocalSend** v2 protocol specification to interoperate with
  other LocalSend apps. LocalSend itself (© Tien Do Nam) is **Apache-2.0** and
  its source is *not* redistributed inside this package.
- `calculator`, `finder` — from **Mayonnaise**, **GPL-3.0** (the toolkit
  embeds the OFL-1.1 licensed Inter font; its OFL text ships with both packages).
- `pulsaros-search-hub`, `sayri` and the rest of the in-house apps —
  original Inled code, **MIT-INLED**.

When in doubt, read the `LICENSE` / `DEBIAN/copyright` files shipped inside each
package folder.  

> This README has been written by a human at the start, then translated with Google Translator, and then updated by AI.