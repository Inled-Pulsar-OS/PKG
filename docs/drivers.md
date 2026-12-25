# Drivers: the hardware assistant (`pulsaros-drivers`)

Pulsar OS does not ship every driver and firmware in the ISO. A small assistant looks at the hardware of the
computer and installs what it needs from the signed repositories, so nobody has to search for drivers on the web.

## How it works

```
hardware facts (sysfs)         rules (TOML, data only)            actions
 PCI  vendor:device:class  ->  /usr/share/pulsaros-drivers/   ->  install / remove packages (pacman, apt)
 USB  vid:pid, interfaces      rules.d/*.toml                     modprobe snippet (blacklist, options)
 DMI  vendor, product, chassis                                    enable services
 ACPI ids, CPU vendor, virtualisation                             built-in firmware fetchers (consent)
```

* **Engine**: `/usr/bin/pulsaros-drivers` (Python 3.11+, standard library only). `status` lists what the hardware needs and in
  which state: `ok` (installed), `available` (can be installed), `native` (the kernel handles it), `community` (only in a community repository;
  never installed from here).
* **Service**: `pulsaros-drivers.service` is a oneshot. It starts at boot and when udev reports a new USB or PCI device. It reads sysfs
  once and exits at once when the hardware is the same as last time (0.2 s, no timer, no polling, nothing running at idle). It installs
  only rules with `install = "auto"` that need no consent. Offline, it records the work as pending and the NetworkManager dispatcher
  (`90-pulsaros-drivers`) retries when the network is up.
* **Notification**: at login, one discreet notification per set of findings: "Your computer can use better drivers", with *Install* and
  *Not now*. *Install* asks for the administrator password (polkit) and installs. Nothing is installed without the click, except
  free drivers and firmware marked `auto`.
* **System Settings, Drivers panel**: the list of what was found, its state, and an *Install* button per item. Items that need consent
  (proprietary driver, download from the manufacturer) show what will be downloaded before installing.
* **Command line**: `pulsaros-drivers status [--json|--tsv]`, `install <id> [--accept]`, `remove <id>`, `apply [--force]`,
  `rules-check [--repos]`. `--dry-run` shows the commands without running them. `--fake-hw file.json` replaces the real hardware.

## Safety policy

* A rule is **data only**. It can name packages from the distribution's signed repositories, write a modprobe snippet, enable a
  systemd unit and call one of the built-in firmware fetchers. It cannot run a shell command or download a script. Package names are
  validated (`^[a-z0-9][a-z0-9+._@-]*$`) before they reach `pacman` or `apt-get`.
* Community-repository packages (`arch.aur = true`) are listed so the user knows, but never installed by the assistant.
* Proprietary or vendor-owned software needs the user's explicit approval (`consent = true` or a firmware fetcher). The approval is
  recorded in `/etc/pulsaros-drivers/consent/<rule>`.
* Firmware that cannot be redistributed is downloaded **on the user's computer from the vendor's server**, over verified TLS, and checked
  against pinned SHA-256 sums before it is installed. It is never in the ISO or in our repositories (the FaceTime HD camera is the first one).
* Rules do not apply inside virtual machines, except the guest-tools rules (`virt = [...]`), unless a rule sets `allow_virt = true`.
* Disable everything with `touch /etc/pulsaros-drivers/disabled`.

## Rule format

One table per rule, in any file of `rules.d/`:

```toml
[nvidia-open]
desc = "NVIDIA graphics (open kernel modules, Turing and newer)"
category = "gpu"                    # network gpu audio camera input printing laptop virtual
bus = "pci"                         # pci | usb | acpi | dmi | virt | any
vendor_ids = ["10de"]
device_ids = "*"                    # "43a0", "1e00-21ff", "@ids/nvidia-580.ids" or "*"
class_ids = ["0300", "0302"]        # PCI class prefix, or USB interface class ("07" = printer)
group = "gpu-nvidia"                # only the highest `priority` match of a group is proposed
priority = 1
kernel_glob = ["*-arch*"]           # also not_kernel_glob
dmi.sys_vendor = ["ASUSTeK*"]       # globs on dmi fields; requires = [{ ...another device that must be present }]
install = "ask"                     # auto | ask | manual
consent = true                      # the user must approve first
license = "proprietary"             # free | firmware | proprietary
size_mb = 350                       # download estimate, shown to the user
modprobe.options.nvidia_drm = "modeset=1 fbdev=1"
modprobe.blacklist = ["..."]
services = ["nvidia-suspend.service"]
load_modules = ["facetimehd"]
firmware_fetch = "facetimehd"       # one of the built-in fetchers
arch.packages = ["nvidia-open", "nvidia-utils"]
debian.packages = ["nvidia-driver"]
```

To support new hardware, add a table to a TOML file, run `pulsaros-drivers rules-check --repos` (checks the schema and that every package exists
in the repositories of the machine) and add a fixture to `tests/` if the hardware is new.

## Coverage

Package names and sizes were checked against the Arch repositories (as of 2026-12-25, `pacman -Si`) and the Debian trixie package index.
"Not verified" means no real hardware of that kind was available.

| Hardware | What the rules install | Size | State |
|---|---|---|---|
| Broadcom Wi-Fi 4360/4352/43142 | `broadcom-wl-dkms` (+ `dkms`, headers, firmware); Debian `broadcom-sta-dkms` | 145 MB (headers 70 + compiler 58 + module) | **verified** on a MacBook Air 2014 (BCM4360) |
| Broadcom chips with a free driver | firmware only; the STA driver is offered as `manual` | 13 MB | rules only |
| Realtek Wi-Fi, Bluetooth, Ethernet firmware (PCI and USB) | `linux-firmware-realtek` / `firmware-realtek` | 9 MB | tested on fixtures; not verified |
| Realtek USB Wi-Fi without kernel driver (8821CU, 8812AU, 88x2BU) | listed as `community` (needs a community DKMS package) | - | rules only |
| Intel Wi-Fi / Bluetooth | `linux-firmware-intel` / `firmware-iwlwifi` | 146 MB (Arch ships one package) | verified on the Mac (package present) |
| MediaTek, Atheros/Qualcomm, Marvell | `linux-firmware-mediatek` 36 MB, `-atheros` 55 MB, `-marvell` 78 MB | | MediaTek verified on a Framework with MT7925 |
| NVIDIA Turing and newer | `nvidia-open` (`-lts`, or `-dkms` for other kernels) + `nvidia-utils` + settings, EGL-Wayland, VA-API; DRM modeset, suspend/resume services | 350 MB | rules + dry-run; not verified on a real GPU |
| NVIDIA Maxwell to Volta (driver 580), Kepler (470), Fermi (390) | listed as `community`/native; the Debian rule installs `nvidia-driver` | | rules only |
| Hybrid graphics (Intel/AMD + NVIDIA) | `nvidia-prime`, `switcheroo-control` | 1 MB | fixture |
| Intel GPU | `vulkan-intel`, `intel-media-driver` (or `libva-intel-driver` for old GPUs) + firmware | 10 to 55 MB | legacy rule verified on the Mac |
| AMD GPU | `vulkan-radeon`, `linux-firmware-amdgpu` | 32 MB | verified on the Framework host |
| Intel / AMD audio firmware | `sof-firmware`, `alsa-ucm-conf` (only for platforms that need SOF) | 3 MB | verified on the host; Intel device-id list not verified |
| FaceTime HD camera (Apple) | `pulsaros-facetimehd-dkms` + firmware fetched from Apple | 160 MB (140 for the DKMS toolchain) | **verified** on the Mac: capture works |
| Intel MIPI cameras (IPU6) | `community` | - | rules only; ids not verified |
| Fingerprint readers | `fprintd` (libfprint ids from the freedesktop list) | 3 MB | verified: reader detected on the Framework host |
| Printers and scanners | `cups`, `cups-filters`, `ipp-usb`, `ghostscript`; HP `hplip`, Epson/Brother packages; `sane`, `sane-airscan` | 30 MB | fixtures; not verified |
| Convertibles (rotation, light sensor) | `iio-sensor-proxy` | 1 MB | fixture |
| Laptop brands | ASUS ROG/TUF `asusctl`; `fwupd` on Dell/Lenovo/HP/Framework/System76/Microsoft; Apple T2 and Surface listed as `community` | 7 to 9 MB | fixtures |
| Virtual machines | `qemu-guest-agent`, `spice-vdagent`; VirtualBox; VMware; Hyper-V | 1 MB | fixtures; not run inside a real VM |

Game controllers, touch screens and pens, SD card readers and Ethernet cards need nothing: the kernel and GNOME already handle them (a MacBook SD reader was checked).
CPU microcode is already in the ISO.

## What goes in the ISO and what is downloaded

Sizes are installed sizes from `pacman -Si` (2026-12-25). The ISO size effect is an estimate (squashfs compresses about 2:1); it was not built.

| Component | Installed | In the ISO | Why |
|---|---|---|---|
| `linux-firmware-intel` | 150 MB | yes | Intel Wi-Fi is the most common network chip |
| `linux-firmware-realtek` | 9 MB | yes | common Wi-Fi and Ethernet, tiny |
| `linux-firmware-mediatek` | 37 MB | yes | MT7921/MT7922/MT7925 are in most new laptops |
| `linux-firmware-amdgpu` | 30 MB | yes | an AMD GPU does not start without it |
| `linux-firmware-broadcom` | 13 MB | yes | Mac Wi-Fi and Bluetooth |
| `linux-firmware-atheros` | 56 MB | optional | keep if the ISO has room; Qualcomm Wi-Fi 6/7 needs it |
| `linux-firmware-nvidia` | 104 MB | no | the proprietary driver brings its own; Nouveau/NVK need it only after the install |
| `linux-firmware-marvell` | 80 MB | no | rare, on demand |
| `linux-firmware-qcom` | 211 MB | no | Snapdragon laptops only, on demand |
| `linux-firmware-other` | 21 MB | no | on demand |
| `sof-firmware` + `alsa-ucm-conf` | 56 MB | no | on demand (3 MB download) |
| `linux-headers` + `gcc` + `binutils` + `dkms` + `broadcom-wl-dkms` | about 600 MB | **no**, replaced by `pulsaros-broadcom-wl-kmod` (2.2 MB) | only Macs need them, and only after the first boot |

Dropping nvidia, marvell, qcom, other and atheros firmware saves about 470 MB installed (about 250 MB of ISO, estimated).
Replacing headers, compiler and DKMS with the prebuilt module saves about 600 MB installed (about 150 MB of ISO, estimated).

**Offline.** The ISO needs a network to install anything. What works without it: Intel, Realtek, MediaTek, AMD GPU and Broadcom firmware, and the
prebuilt Broadcom module for Macs. Everything else needs Ethernet or USB tethering from a phone; the Drivers panel and the notification say so.

`pulsaros-broadcom-wl-kmod` (PKGBUILD in `arch/pkgbuilds/pulsaros-broadcom-wl-kmod`) is tied to one exact kernel build. It is meant for the ISO only:
on the first boot with a network, the `broadcom-wl` rule installs `broadcom-wl-dkms`, which replaces it (`conflicts`) and survives kernel updates.
It has to be rebuilt every time the ISO's kernel changes (the PKGBUILD reads the kernel version from `linux-headers`).
The ISO lists (`ISO/configs/base-arch*.list`) were NOT changed: removing headers and DKMS from them is a decision for the ISO maintainer.
Debian has no equivalent prebuilt module; `broadcom-sta-dkms` stays in the Debian ISO.

## Tests

`python3 PKG/pulsaros-drivers/tests/test_engine.py` runs 14 tests on fixtures (MacBook Air 6,2, an ASUS ROG laptop with hybrid graphics, a Pascal desktop with a Realtek
dongle, a Debian laptop with an HP printer, a bare QEMU VM, a VirtualBox guest). They check, among others: a bare VM installs only the guest tools; NVIDIA generations
pick the right rule; consent is required; community packages are never installed; offline marks work as pending; unchanged hardware exits at once; a rule cannot smuggle a command.
No test runs a package manager.

## Not done or not verified

* No real QEMU VM was booted with the engine inside; the "bare VM" case uses a fixture with the PCI ids of a QEMU Q35 machine.
* The NVIDIA, printer, scanner and Realtek paths were exercised with fixtures and `--dry-run`, not on real hardware.
* Debian package names were checked in the trixie package index but not installed. The Debian package of the engine builds with `dpkg-deb`; it was not built in the chroot.
* The notification path (`notify-send --action`, `pkexec`) was written but not exercised inside a graphical session. The Settings panel was rendered in an isolated X server only.
* A "Controllers while installing" step in Welcome (OOTB) is not implemented.
* The Intel audio and IPU6 PCI id lists come from kernel tables and were not verified on hardware.
