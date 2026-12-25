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
| Suspend and resume (deep, RTC wake after 45 s) | works; Wi-Fi came back with its address | nothing |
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
