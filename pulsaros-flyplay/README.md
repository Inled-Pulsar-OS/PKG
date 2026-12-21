# pulsaros-flyplay (FlyPlay)

AirPlay-style screen casting from Pulsar OS to Chromecast. Sibling of FlyDrop. No UI of its own:
the Control Center widget talks to the D-Bus service.

## docs

**How it works**

1. Discovery: own mDNS client (`mdns.py`) sends multicast queries for `_googlecast._tcp` and parses
   PTR/SRV/TXT/A records. No avahi or zeroconf dependency (it shares UDP 5353 with avahi via `SO_REUSEPORT`).
2. Capture: `org.gnome.Mutter.ScreenCast` `RecordMonitor` on the primary monitor (cursor embedded, no portal
   prompt) gives a PipeWire node. Needs Mutter, so it only works inside a GNOME/Pulsar session.
3. Encode: GStreamer `pipewiresrc ! x264enc` (H.264 High 4.1, max 1920x1080, 30 fps, 6 Mbit/s, keyframe every
   0.5 s) plus optional AAC audio from `@DEFAULT_MONITOR@`, muxed to fragmented MP4 (0.5 s fragments).
4. Serve: progressive chunked HTTP on the LAN address facing the device, random URL token, only the device's
   IP is accepted.
5. Cast: minimal Cast V2 client (TLS 8009, hand-encoded protobuf `CastMessage`) launches the Default Media
   Receiver (`CC1AD845`) and sends `LOAD` with `streamType: LIVE`. State becomes `casting` only when the
   receiver reports `PLAYING`.

**D-Bus** (session bus) `org.pulsaros.FlyPlay`, object `/org/pulsaros/FlyPlay`, interface `org.pulsaros.FlyPlay`

- `ListDevices() -> aa{sv}` (`id`, `name`, `model`, `host`, `port`), `Rescan()`, `Start(s id)`, `Stop()`
- properties `State` (idle|connecting|casting|error), `CurrentDevice`, `Message`
- signals `DevicesChanged()`, `StateChanged(state, deviceId, message)`
- Errors: `org.pulsaros.FlyPlay.Error.NotFound` (unknown device id), `...Failed`. Failures while connecting are
  reported through `State=error` and `Message`.
- Activated on demand (`/usr/share/dbus-1/services/org.pulsaros.FlyPlay.service`); exits after 10 minutes idle.

**CLI**: `flyplay list | rescan | start <id|name> | stop | status`.

**Environment**: `FLYPLAY_AUDIO=0` disables audio capture, `FLYPLAY_DEBUG=1` logs Cast traffic,
`FLYPLAY_IDLE_EXIT=<seconds>` changes the idle exit time.

**Latency** (measured): capture to HTTP output, decoded locally, median about 0.4 s (0.2 to 0.6 s). On a real
Chromecast the receiver keeps roughly 2 s of media ahead of its playhead, so expect about 2.5 s end to end.

**Limitations**: video only was verified on a TV; audio muxing was verified locally but not on a device.
Chromecast Wi-Fi often answers mDNS slowly (first answer can take several seconds). Only IPv4 is used.

**Tests**: `python3 -m unittest discover -s tests` (no network needed).
