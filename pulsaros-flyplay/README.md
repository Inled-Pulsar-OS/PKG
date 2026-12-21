# pulsaros-flyplay (FlyPlay)

AirPlay-style screen casting from Pulsar OS to Chromecast. Sibling of FlyDrop. No UI of its own:
the Control Center widget talks to the D-Bus service.

## docs

**How it works**

1. Discovery: own mDNS client (`mdns.py`) sends multicast queries for `_googlecast._tcp` and parses
   PTR/SRV/TXT/A records. No avahi or zeroconf dependency (it shares UDP 5353 with avahi via `SO_REUSEPORT`).
2. Capture: `org.gnome.Mutter.ScreenCast` `RecordMonitor` on the primary monitor (cursor embedded, no portal
   prompt) gives a PipeWire node. Needs Mutter, so it only works inside a GNOME/Pulsar session.
3. Encode: GStreamer `pipewiresrc ! videorate ! videoconvert ! x264enc` (H.264 High 4.1, 30 fps, key frame every
   0.5 s = one fragment, zerolatency, no B-frames) plus AAC-LC 48 kHz stereo 128 kbit/s audio, muxed to fragmented
   MP4 (0.5 s fragments). Frames are dropped, never queued, when the encoder is behind (leaky queues of 1-2
   buffers). A hardware H.264 encoder (`nvh264enc`, `vah264lpenc`, `vah264enc`, `qsvh264enc`) is tried first when
   the plugin is installed and x264 is the fallback if it fails to start (the hardware path is untested: none of
   those plugins exist on the development machine). `FLYPLAY_ENCODER=x264|<element>` forces one.
   Audio is the default sink monitor (`pulsesrc device=@DEFAULT_MONITOR@`, needs `pipewire-pulse`) mixed with a
   silent source so the audio timeline never stalls when nothing plays. The monitor is taken before the sink
   volume/mute, so nothing has to be unmuted, and local speakers keep playing as usual (they are never muted).
4. Serve: progressive chunked HTTP on the LAN address facing the device, random URL token, only the device's
   IP is accepted.
5. Cast: minimal Cast V2 client (TLS 8009, hand-encoded protobuf `CastMessage`) launches the Default Media
   Receiver (`CC1AD845`) and sends `LOAD` with `streamType: LIVE`. State becomes `casting` only when the
   receiver reports `PLAYING`.

**D-Bus** (session bus) `org.pulsaros.FlyPlay`, object `/org/pulsaros/FlyPlay`, interface `org.pulsaros.FlyPlay`

- `ListDevices() -> aa{sv}` (`id`, `name`, `model`, `host`, `port`), `Rescan()`, `Start(s id)`, `Stop()`
- optional: `SetQuality(s mode)` with `auto|low-latency|balanced|quality`, property `Quality` (default `auto`, or
  `FLYPLAY_QUALITY`); it applies to the next `Start`. `low-latency` = 1280x720 3 Mbit/s, `balanced` = 1600x900
  4.5 Mbit/s, `quality` = 1920x1080 6 Mbit/s; `auto` picks `quality` with a hardware encoder or 8+ CPUs,
  `balanced` with 4+, else `low-latency`. The mode changes CPU and bandwidth, not the TV delay (see Latency).
- properties `State` (idle|connecting|casting|error), `CurrentDevice`, `Message`
- signals `DevicesChanged()`, `StateChanged(state, deviceId, message)`
- Errors: `org.pulsaros.FlyPlay.Error.NotFound` (unknown device id), `...Failed`. Failures while connecting are
  reported through `State=error` and `Message`.
- Activated on demand (`/usr/share/dbus-1/services/org.pulsaros.FlyPlay.service`); exits after 10 minutes idle.

**CLI**: `flyplay list | rescan | start <id|name> | stop | status | quality [mode]`.

**Environment**: `FLYPLAY_AUDIO=0` disables audio capture, `FLYPLAY_DEBUG=1` logs Cast traffic,
`FLYPLAY_IDLE_EXIT=<seconds>` changes the idle exit time, `FLYPLAY_QUALITY`, `FLYPLAY_ENCODER`,
`FLYPLAY_X264_PRESET` and `FLYPLAY_FRAGMENT_MS` (do not lower it, see Latency) are for experiments.

**Latency** (measured on a real Chromecast "Salon", Wi-Fi, 1080p, private mutter source; "behind" = newest
captured frame time minus the receiver's `currentTime`, polled with `GET_STATUS`):

| stream | behind live |
| --- | --- |
| previous release (0.5 s fragments, video only) | 1.69 s (median, range 1.67-1.89) |
| previous release + audio | 1.93 s |
| this release, audio on | 1.74 s (median, range 1.68-1.91) |
| 100 ms fragments, video only | 3.06 s (the receiver starves at start and rebuffers) |
| 100 ms or 250 ms fragments + audio | the receiver freezes in BUFFERING |

Local stages (not the TV): capture to H.264 about 15-35 ms, plus up to 0.5 s waiting for the fragment to close,
so about 0.55 s until the first byte of a frame reaches HTTP; the rest (about 1.2 s) is the Default Media
Receiver's own buffer. The compositor-to-capture time (about one frame, not measured reliably) and the TV panel's own processing are
not included. `SET_PLAYBACK_RATE 1.05` works on the receiver (the lag fell
0.05 s per second) but was not shipped: the receiver rebuffers (about 3 s behind) if it ever runs dry, and that
was not tested long enough. Realistic floor with the Default Media Receiver: about 1.5-2 s. Going under 0.5 s
needs a custom receiver app, which needs a Google Cast developer registration; there is no other way.
Encoder load (1080p30, `quality`, 24 cores): 0.9 core for a normal desktop, 1.7 cores for full-screen noise;
`balanced` 0.7 / 1.2, `low-latency` 0.35 / 0.45; 30 fps held in all cases.

**Audio** (verified locally on a private PipeWire with a null sink, 62 s capture): AAC-LC, 48 kHz stereo,
non-silent (RMS about 4400 of 32768 on a click track), clean decode, 440 Hz / 880 Hz tones come out as 440 / 880 Hz
without gaps, audio-versus-video offset constant within 40 ms (about -47 ms, video early) over 60 s. A slow receiver
is moved to the live edge (the backlog is dropped and the stream resumes at the next key frame).

**Limitations**: a person has not yet confirmed hearing the sound on the TV (only that the stream with audio plays
without stalls was verified). Audio is always the default sink monitor; changing the default output during a cast is not
followed. Chromecast Wi-Fi often answers mDNS slowly (first answer can take several seconds) and some stay
silent on ARP while asleep. Only IPv4 is used.

**Tests**: `python3 -m unittest discover -s tests` (no network needed).
