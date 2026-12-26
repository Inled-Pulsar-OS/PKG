# Upgrade 1.x → 2.0 notes

Tested on a real Pulsar OS 1.1-beta-unstable install (MacBook Air 2014, Arch) with
`pacman -Syu` against a local repository holding the 2.0 packages. Snapshot taken
first (`dconf dump`, `/etc`, `~/.config`, `~/.local/share`, package list).

## What migrates by itself
- Old packages are replaced in the same transaction (`Replaces`/`Conflicts`/`Provides`):
  `finder`/`nautilus` → `pulsar-files`, `pulsaros-timemachine` → `pulsaros-flashback-machine`,
  `pulsaros-spotlight-launcher` → `pulsaros-search-hub`, `pulsaros-notchnux` → `pulsaros-isle`,
  `gnome-system-monitor` → `system-monitor`, `gnome-calculator`, `gnome-control-center`, `totem`,
  `gnome-shell-extensions`.
- `pulsar-store` → `appinstall-gui` (sustituido): `appinstall-gui` declara `replaces`/`conflicts` (Arch) y `Replaces`/`Conflicts`/`Breaks` (Debian) sobre `pulsar-store`, que se desinstala al actualizar.
- SDDM theme `Apple.Tahoe` → `Pulsar` (`/etc/sddm.conf.d/theme.conf`); the greeter starts.
- First login after the upgrade: `pulsaros-reconcile-extensions` removes retired extensions
  (`flydrop@pulsaros.org`, `wiggle@mechtifs`, `pulsaros-spotlight-launcher@inled.es`,
  `mission-control-overview@pulsar.local`, …), adds the new ones, and moves dock favourites
  (`org.gnome.Nautilus.desktop`, `finder.desktop`, `pulsaros-spotlight.desktop`, …) to the new launchers.
- The Welcome assistant does not run again (`~/.config/pulsaros-welcome.done` is kept).
- `pulsaros-search-hub` keeps the `pulsaros-spotlight` command, so custom keyboard shortcuts still work.

## Problems found while upgrading, and the fix (all in PKG)
| Problem | Fix |
|---|---|
| `pacman -Syu` aborted at "system-monitor and gnome-system-monitor are in conflict. Remove?" (default N with `--noconfirm`) | `system-monitor` now also `replaces=gnome-system-monitor` |
| File conflict: `pulsar-files` shipped `/usr/share/xdg-desktop-portal/gnome-portals.conf` (owned by `gnome-session`) | Only the `/etc/xdg/xdg-desktop-portal/` copy is shipped |
| Old Pulsar `nautilus` stayed installed next to `pulsar-files` | `pulsar-files` provides/conflicts/replaces `nautilus` |
| `mkinitcpio` plymouth hook failed (`/usr/share/pixmaps/archlinux-logo.png` missing) after the upgrade | `pulsaros-plymouth` restores the file in `post_install`/`post_upgrade` |
| Dock kept `org.gnome.Nautilus.desktop` (launcher no longer exists) | reconcile script maps it to `pulsar-files.desktop` |
| Top bar / dock icons looked different (plain fallback icons): `pulsaros-symbols` (PulsarSymbols icon theme) was never installed because the Arch `pulsaros-meta` did not depend on it | `pulsaros-meta` (Arch) depends on `pulsaros-symbols` like the Debian one |
| After the upgrade the machine no longer logged in by itself: `pulsaros-live-autologin.service` deleted `/etc/sddm.conf.d/autologin.conf` at every boot (in 1.x the unit was failing, so it never got that far) | The unit only removes the live user's autologin and the installer's one-time one (marked `# pulsar-once`); an autologin the user set up stays |
| 2.0 packages are *older* than the installed ones for users on the unstable channel: `1.0.123.unstable-1` > `1.0.123-11` | Publish 2.0 on the **same channel** the machine uses (unstable → `*.unstable-N`, higher `pkgrel`). Moving a machine unstable → stable needs `epoch` or `pacman -U` |
| `gazed` fails after the upgrade (`libopencv_imgproc.so.500`): package built against an older `opencv` than the repo's (the old `gaze` PKGBUILD repackaged the upstream binary, which links OpenCV 5.0, while Arch had moved to 5.1) | `gaze` and `gaze-gui` are now compiled from source (upstream v0.3.10, `opencv` crate 0.102) in an up-to-date Arch container and pin `opencv>=X.Y` / `opencv<X.(Y+1)` from the linked soname, so pacman updates them together or refuses. **Rule: when `opencv` changes soname (`libopencv_core.so.NNN`), rebuild `gaze` and `gaze-gui` and bump their `pkgrel`** (check: `ldd /usr/bin/gazed /usr/bin/gaze-gui \| grep 'not found'`). Build packages in an up-to-date Arch chroot right before publishing (Arch is rolling; soname-dependent packages must match) |
| `gaze` stayed on `0.3.10.unstable-2` on machines that took the unstable build: `0.3.10-3` sorts *older* than `0.3.10.unstable-2` (`vercmp`) | `gaze` and `gaze-gui` carry `epoch=1` (`1:0.3.10-3` beats every `0.3.10[.unstable]-N`) |
| "Face login" in Fingerprint & Face login did not open Gaze: `gaze-gui` was not installed on the machine (only `gaze`) and the fallback ran a CLI with no window | `gaze-gui` is a package of its own (`optdepends` of `pulsaros-essential`); the window now shows "not installed" / the real reason and keeps the switch off whenever the reader, camera, `gaze` or its libraries are missing |

## Known leftovers / notes
- `/etc/sudoers.d/live` owned by a normal user makes `sudo` print a warning (left by a live-ISO install on that machine, not by an upgrade); remove it.
- `*.pacnew` files (`bluetooth/main.conf`, `systemd/system.conf`, `user.conf`) are normal Arch upgrade leftovers.
- Custom keyboard-shortcut *labels* still say "Spotlight" (the command works).
