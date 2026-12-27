# Migration of four stand-alone apps into Settings (Pulsar OS 2.0)

Status: implemented. Panels live in `system-settings` (C++/uikit); the packages of the old apps keep only their backends.

## 1. Inventory of what the apps did (1.x)

### Pulsar OS Optimizer (package `pulsaros-essential`)
- Screens: service on/off, CPU/RAM/zRAM gauges, vm sysctls, flush memory, learned habits (list, delete, erase), process list with priority (Turbo/High/Normal/Low) and filter.
- Backend: `/usr/bin/pulsaros-optimizer` (root service `pulsaros-optimizer.service`), habit DBs under `/var/lib` and `~/.local/share`, focus channel from the `pulsaros-focus` extension. The GUI (`pulsaros-optimizer-gui`, GTK) was launched from the menu, the menu bar (`bar.js`) and the welcome app.
- Not easy to port: nothing; but the old GUI wrote files as root directly. Now privileged work goes through `pkexec pulsaros-optimizer --renice/--compact-memory` (polkit action `es.inled.pulsaros-optimizer.manage`) and `--pin` runs as the user.

### Ad block (`pulsaros-hblock`)
- Screens: protection switch, update, blocklists (default 50 + custom with preview), allow/deny exceptions, domain check.
- Backend: `hblock` binary + root helper `hblock-helper` (polkit `es.inled.pulsaros-hblock.helper`), `/etc/hosts`, config JSON. The GUI was a GTK4/WebKit window (`main.py`, `app.html/js/css`).
- New: `hblock_cli.py` / `/usr/bin/pulsaros-hblock` is a JSON command line over the existing `hblock_core`.

### Firewall (`pulsaros-firewall`)
- It is UFW (not nftables): the GUI toggled it, preset services, listening apps, custom rules, defaults. A user service `pulsar-firewall-watcher` launches the "Allow incoming connections?" prompt.
- Backend: `firewall-helper` (polkit `es.pulsaros.firewall.manage`), `core.py`, `watcher.py`, decisions in `~/.config/pulsaros-firewall/`.
- New: `pulsar-firewall` JSON CLI (`status`, `sockets`, `prefs`, `set-pref`, `act`, `decide`). The prompt was rewritten in uikit (`/usr/lib/system-settings/firewall-prompt`); `/usr/bin/pulsar-firewall-prompt` is now a wrapper so the watcher keeps working.

### Pulsar VPN (`pulsaros-vpn`)
- Screens: Tailscale connect/disconnect/login, pairing QR for the phone, view/control the phone, PC to phone stream, prevent sleep, sync phone apps, tailnet peers (SSH, remote desktop).
- Backend: `tailscale_manager.py`, `bridge_daemon.py` (HTTP 127.0.0.1:8989, user service `pulsar-bridge`), `app_sync.py`.
- New: `pulsar-vpn` JSON CLI (`status`, `qr`, `connect`, `disconnect`, `stream`, `inhibit-sleep`, `sync-apps`, `remote-desktop`, `ssh`, `ensure-bridge`).

## 2. Where things are now

| Old app | Settings location |
|---|---|
| Optimizer | Performance (sidebar, group "System") |
| Ad block | Ad Blocker (next to Privacy & Security) |
| Firewall | Firewall (next to Privacy & Security) |
| VPN: Tailscale + tailnet peers | Network, after the NetworkManager VPN card |
| VPN: phone bridge | Pulsar Phone (sidebar, connectivity group) |

The sidebar is flat, so the "Privacy & Security" children are sibling entries, not nested. Deep links: `system-settings --panel optimizer|adblock|firewall|phone|network`, with aliases (`performance`, `ufw`, `hblock`, `vpn`, `tailscale`, `pulsar-phone`...).

## 3. What was left out or degraded
- `pulsar-phone-viewer` / `pulsar-phone-runner` (phone screen window and app runner) stay GTK/WebKit, launched by the bridge daemon. `pulsaros-vpn` keeps the gi/gtk4/libadwaita/webkit dependencies for them.
- The GUI of the optimizer showed the same data; the 15 s "history" graphs did not exist and were not added.
- Pairing QR is drawn from `qrencode` output; without `qrencode` the panel says so.
- Tailscale login still opens the browser (`xdg-open`); the panel cannot embed it.
- Not tested for real in this environment: the polkit/pkexec prompts, `--compact-memory`, a real Tailscale login/connection, a real phone, and the real bridge.

## 4. Packaging
- `pulsaros-firewall`, `pulsaros-hblock`, `pulsaros-vpn` no longer install the GUI nor the `.desktop`; they keep names, so upgrades from 1.x need no `replaces/conflicts` (the removed files are simply owned by nobody after upgrade). They depend on `system-settings` where the interface is required (firewall, vpn) or suggest it (hblock).
- `system-settings` lists the backends as optdepends (Arch) / Suggests (Debian) and builds its `po` catalog (domain `system-settings`).
- Versions bumped: see the commit messages (Arch pkgrel and Debian Version of every touched package).

## 5. Verification
Logic tests (`system-settings/tests/test_backends.cpp`, `search_tests`), the vpn CLI tests against a simulated tailscale and bridge (`pulsaros-vpn/tests/test_vpn_cli.py`), real hblock in a private root, real UFW inside `unshare -rmn` (private network and mount namespaces), and screenshots in an isolated Xvfb + dbus session.
