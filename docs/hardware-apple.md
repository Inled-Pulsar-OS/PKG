# Apple Macs (MacBook Air 2014 audit)

Audit of a MacBook Air 6,2 (13", 2014; Intel i7-4650U, HD Graphics 5000, 8 GB) running Pulsar OS 2.0 with kernel 7.3.10, on 2026-12-25.
Test machine only; nothing here needs to be repeated on other Macs except the camera and Wi-Fi steps.

| Hardware | Result | What it needs |
|---|---|---|
| Wi-Fi, Broadcom BCM4360 `14e4:43a0` | works with the proprietary `wl` driver; the kernel prints a security warning and taints the kernel; suspend and resume keep the connection | `broadcom-wl-dkms` (+ `dkms`, `linux-headers`); no free driver supports this chip |
| Bluetooth, BCM20702 (USB) | works at boot, no extra firmware | nothing |
| FaceTime HD camera, Broadcom `14e4:1570` | **works** after installing the driver and the firmware: `/dev/video0`, 1280x720 YUYV at 30 fps, a real frame was captured | `pulsaros-facetimehd-dkms` + firmware fetched from Apple (see below) |
| Audio, Intel HDA with Cirrus CS4208 | works (speaker, headphones, microphone mixers) | nothing (the `power_save=0` rule from `pulsaros-essential` applies) |
| Trackpad (`bcm5974`), keyboard (`hid_apple`) | work | nothing; see keyboard below |
| Keyboard backlight (`smc::kbd_backlight`, 0 to 255) | works through UPower | nothing |
| Screen brightness (`acpi_video0`) | works | nothing |
| Fan and temperatures (`applesmc`) | the SMC controls the fan itself: 1200 rpm idle, 3800 rpm and a 94 C package under a 4 thread load, then it cools down | nothing; `mbpfan` and `thermald` are not needed |
| Battery and charger (`bq20z451`, UPower) | works | nothing |
| Suspend and resume (deep) | works; Wi-Fi came back with its address. Without the fix below the screen and keyboard stay dead for 31 s after waking | `pulsaros-drivers` (`pulsaros-apple-acpi`), automatic |
| SD card reader (`APPLE SD Card Reader`, USB) | present and recognised by the kernel (no card tested) | nothing |
| Thunderbolt (DSL3510) | the kernel driver is loaded; `bolt` is masked, so Thunderbolt devices need authorisation by hand | not tested |
| SSD (Samsung, AHCI) | works | nothing |

## Keyboard

`hid_apple` defaults are right for Pulsar OS: `fnmode=3` (media keys by default, F-keys with Fn), `iso_layout=-1` (automatic).
The Command and Control swap that Pulsar applies is done by the keyboard layout options (`ctrl:swap_lwin_lctl`, `ctrl:swap_rwin_rctl`), so the
`hid_apple` options `swap_ctrl_cmd`, `swap_opt_cmd` and `swap_fn_leftctrl` must stay at 0: setting them as well would swap twice.
No `hid_apple` configuration is installed.

## FaceTime HD camera

* **Driver**: open source (GPL-2.0), https://github.com/patjak/facetimehd, packaged as `pulsaros-facetimehd-dkms` (commit `4159eef`, 2026-11-20).
  It built without patches against Linux 7.3.10 and the DKMS install from the local repository worked (module build and initramfs hook, about 30 s).
* **Firmware**: belongs to Apple and is not redistributable. `usr/lib/pulsaros-drivers/facetimehd/fetch-firmware` downloads only the byte ranges
  that hold the camera driver from Apple's update server (about 17 MB out of a 1.9 GB file) with verified TLS (the upstream script uses `curl -k`),
  extracts the firmware with the upstream `extract-firmware.sh` (GPL-2.0), checks every file against the pinned `SHA256SUMS`, and installs it in
  `/usr/lib/firmware/facetimehd/` (12 files, 1.7 MB). It runs only after the user approved it. It took 7 s on the Mac.
* **Install**: `pulsaros-drivers install facetimehd --accept` (or the Install button of the Drivers panel). Removing the package removes the module; the firmware
  can be deleted by hand.
* **Face login**: not tested. `gazed` does not start on this Mac because the `gaze` package was built against OpenCV 5.0 and the Mac has 5.1
  (`libopencv_imgproc.so.500`). `gaze` has to be rebuilt in an up to date Arch chroot just before release.

## Wi-Fi in the ISO

`broadcom-wl-dkms` needs the kernel headers and a compiler: about 140 MB to download and 600 MB installed (headers 329 MB, gcc 221 MB, binutils 44 MB).
The prebuilt module (`pulsaros-broadcom-wl-kmod`) is 2.2 MB and was built and checked on the Mac (its `vermagic` equals the running kernel); it was not installed
over the live Wi-Fi link. See [drivers.md](drivers.md#what-goes-in-the-iso-and-what-is-downloaded).

## Other Macs

The rules also recognise Apple T2 Macs (`106b:1801`, need a special kernel that is not in the repository: listed as `community`) and any Mac by its DMI vendor
(`apple-hardware`, informational). Macs with Wi-Fi chips supported by `brcmfmac` (for example BCM4350/BCM4364) need only `linux-firmware-broadcom`.

## Waking from sleep took 31 seconds

Measured on the MacBook Air 6,2 with kernel 7.3.10 (deep sleep, `rtcwake -m mem`): the kernel needed 31.2 s from "Waking up from system sleep state S3"
to the end of the resume, four samples between 31.1 and 31.2 s. The screen backlight and the internal keyboard and trackpad (they sit on the USB 3 controller)
only came back at the end.

**Cause.** The firmware method `\_SB.PCI0.XHC1._PS0`, which powers the USB 3 controller back up, has a Darwin branch with an empty `While` loop that waits for the
USB 3 ports to leave the "polling" link state (`P141..P144 == 0x02E0`). Linux enables the Darwin interface on Apple hardware, the ports never leave that state, and
ACPI gives up after exactly 30 s: `ACPI Error: Aborting method \_SB.PCI0.XHC1._PS0 (AE_AML_LOOP_TIMEOUT)`. The loop is in the table `SSDT3` (`APPLE SDUsbLpt`).

**Fix (automatic, Apple computers only).** `pulsaros-apple-acpi` (service `pulsaros-apple-acpi.service`, also run by the package install script):

1. exits at once unless the DMI vendor is Apple and the firmware has an `SDUsbLpt` SSDT with that exact loop (found by its byte pattern, once);
2. reads the table the firmware already gave this computer, changes the four constants of the wait condition so it is false at once (same size), raises the OEM revision by one and fixes the checksum. Nothing from Apple is shipped in the package;
3. writes it as an ACPI table override (`/boot/pulsaros-acpi-override.img`, an uncompressed `newc` cpio with `kernel/firmware/acpi/`), which the kernel loads before the initramfs and which replaces the firmware table;
4. registers the image in the boot loader: `initrd=` in the `options` of this system's rEFInd entries (the ones whose `root=` matches the running root and that are not `disabled`), or `GRUB_EARLY_INITRD_LINUX_CUSTOM` in GRUB. A `.pulsaros-bak-acpi` copy of each file it edits is kept. `pulsaros-apple-acpi revert` undoes everything; removing the package does it too.

It needs one reboot. Everything else in the firmware is kept, including the Darwin interface (so Thunderbolt power management is not changed, unlike the simpler `acpi_osi=!Darwin`, which also works but disables every Darwin-gated Apple method).

**Result on the same Mac.** Kernel resume 31.2 s to 1.4 s, no AML error, Wi-Fi, Bluetooth, keyboard, trackpad and camera back as before.
The remaining ~0.4 s each are `i915` and `facetimehd`.

Also: the USB 3 Apple card reader (`05ac:8406`) loses its power in sleep and used to cost 2.6 s of failed reset-resume before disconnecting. The udev rule `91-pulsaros-apple.rules` sets `power/persist=0` for it.

Not verified: other Apple models (the pattern check stops it from touching a table that does not have the loop), Thunderbolt hotplug (no device to test with), a Secure Boot setup
(table overrides are ignored when the kernel is locked down; the images are not signed).
