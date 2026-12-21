"""FlyPlay daemon: screen casting to Chromecast over D-Bus (org.pulsaros.FlyPlay)."""
import gettext
import os
import signal
import sys
import threading
import time

import gi
gi.require_version("Gio", "2.0")
from gi.repository import Gio, GLib

import castv2
import mdns
import screencast
import state as st
import streamer as streamer_mod

_t = gettext.translation("flyplay", fallback=True)
_ = _t.gettext

BUS_NAME = "org.pulsaros.FlyPlay"
OBJ_PATH = "/org/pulsaros/FlyPlay"
IFACE = "org.pulsaros.FlyPlay"
ERR = "org.pulsaros.FlyPlay.Error."

IDLE_EXIT_SECONDS = int(os.environ.get("FLYPLAY_IDLE_EXIT", "600"))
DEVICE_TTL = 180            # forget a device not heard for this long
QUERY_INTERVAL = 30         # background re-query (s)
DEBUG = bool(os.environ.get("FLYPLAY_DEBUG"))
AUDIO = os.environ.get("FLYPLAY_AUDIO", "1") != "0"
DEFAULT_QUALITY = os.environ.get("FLYPLAY_QUALITY", "auto")

XML = """
<node>
  <interface name="org.pulsaros.FlyPlay">
    <method name="ListDevices"><arg type="aa{sv}" direction="out"/></method>
    <method name="Rescan"/>
    <method name="Start"><arg type="s" name="id" direction="in"/></method>
    <method name="Stop"/>
    <method name="SetQuality"><arg type="s" name="mode" direction="in"/></method>
    <property name="Quality" type="s" access="read"/>
    <property name="State" type="s" access="read"/>
    <property name="CurrentDevice" type="s" access="read"/>
    <property name="Message" type="s" access="read"/>
    <signal name="DevicesChanged"/>
    <signal name="StateChanged">
      <arg type="s" name="state"/><arg type="s" name="deviceId"/><arg type="s" name="message"/>
    </signal>
  </interface>
</node>
"""


def log(*a):
    print("flyplay:", *a, file=sys.stderr, flush=True)


class CastSession:
    """Everything that must be torn down together for one casting run."""

    def __init__(self):
        self.client = None
        self.screen = None
        self.stream = None
        self.cancelled = threading.Event()

    def teardown(self):
        if self.client:
            try:
                self.client.stop_app()
            except Exception as e:           # noqa: BLE001 - best effort cleanup
                log("stop_app failed:", e)
            self.client.close()
            self.client = None
        if self.stream:
            self.stream.stop()
            self.stream = None
        if self.screen:
            self.screen.stop()
            self.screen = None


class FlyPlay:
    def __init__(self):
        self.loop = GLib.MainLoop()
        self.conn = None
        self.sm = st.StateMachine(self._state_changed)
        self.devices = {}            # id -> dict (+ last_seen)
        self.scanner = None
        self.session = None
        self.session_lock = threading.Lock()
        self.gen = 0                 # incremented per Start/Stop; stale workers abort
        self.last_activity = time.monotonic()
        self.burst_until = 0.0
        self.last_query = 0.0
        self.last_ifcheck = 0.0
        self.pending_lists = []
        self.quality = DEFAULT_QUALITY if DEFAULT_QUALITY in streamer_mod.QUALITIES else "auto"

    # ---- D-Bus plumbing
    def run(self):
        node = Gio.DBusNodeInfo.new_for_xml(XML)
        Gio.bus_own_name(Gio.BusType.SESSION, BUS_NAME, Gio.BusNameOwnerFlags.NONE,
                         lambda c, n: self._on_bus(c, node), None, lambda *a: self._lost())
        GLib.timeout_add(500, self._tick)
        for sig in (signal.SIGTERM, signal.SIGINT):
            GLib.unix_signal_add(GLib.PRIORITY_DEFAULT, sig, self._on_signal)
        self.loop.run()
        self._shutdown()

    def _lost(self):
        if self.conn is None:
            log("could not own", BUS_NAME)
        self.loop.quit()

    def _on_signal(self):
        self.loop.quit()
        return False

    def _on_bus(self, conn, node):
        self.conn = conn
        conn.register_object(OBJ_PATH, node.interfaces[0], self._on_call, self._get_prop, None)
        self._open_scanner()
        self.burst(8)

    def _get_prop(self, _c, _s, _p, _i, name):
        if name == "State":
            return GLib.Variant("s", self.sm.state)
        if name == "CurrentDevice":
            return GLib.Variant("s", self.sm.device)
        if name == "Message":
            return GLib.Variant("s", self.sm.message)
        if name == "Quality":
            return GLib.Variant("s", self.quality)
        return None

    def _emit(self, signal_name, params):
        if self.conn:
            self.conn.emit_signal(None, OBJ_PATH, IFACE, signal_name, params)

    def _state_changed(self, state, device, message):
        self._emit("StateChanged", GLib.Variant("(sss)", (state, device, message)))
        changed = {"State": GLib.Variant("s", state), "CurrentDevice": GLib.Variant("s", device),
                   "Message": GLib.Variant("s", message)}
        self._emit_props(changed)
        log("state:", state, device, message)

    def _emit_props(self, changed):
        if self.conn:
            self.conn.emit_signal(None, OBJ_PATH, "org.freedesktop.DBus.Properties",
                                  "PropertiesChanged",
                                  GLib.Variant("(sa{sv}as)", (IFACE, changed, [])))

    def _on_call(self, _c, _sender, _path, _iface, method, params, inv):
        self.last_activity = time.monotonic()
        try:
            if method == "ListDevices":
                self._list_devices(inv)
            elif method == "Rescan":
                self.burst(8)
                inv.return_value(None)
            elif method == "Start":
                self._start(params.unpack()[0])
                inv.return_value(None)
            elif method == "Stop":
                self._stop(_("Casting stopped"))
                inv.return_value(None)
            elif method == "SetQuality":
                self._set_quality(params.unpack()[0])
                inv.return_value(None)
        except KeyError as e:
            inv.return_dbus_error(ERR + "NotFound", str(e.args[0]) if e.args else "not found")
        except RuntimeError as e:
            inv.return_dbus_error(ERR + "Failed", str(e))

    def _set_quality(self, mode):
        if mode not in streamer_mod.QUALITIES:
            raise RuntimeError(_("Unknown quality mode: {mode}").format(mode=mode))
        if mode != self.quality:
            self.quality = mode          # takes effect on the next Start()
            self._emit_props({"Quality": GLib.Variant("s", mode)})

    # ---- discovery
    def _open_scanner(self):
        if self.scanner:
            self.scanner.close()
        try:
            self.scanner = mdns.Scanner()
        except OSError as e:
            log("cannot open the mDNS socket:", e)
            self.scanner = None
            return
        GLib.io_add_watch(self.scanner.fileno(), GLib.PRIORITY_DEFAULT, GLib.IOCondition.IN,
                          self._on_mdns, self.scanner)

    def _on_mdns(self, _fd, _cond, scanner):
        if scanner is not self.scanner or scanner.sock is None:
            return False
        scanner.read_pending()
        self._merge(scanner.collector.devices())
        return True

    def burst(self, seconds):
        self.burst_until = max(self.burst_until, time.monotonic() + seconds)

    def _merge(self, found):
        now = time.monotonic()
        changed = False
        for dev_id, dev in found.items():
            old = self.devices.get(dev_id)
            new = dict(dev, last_seen=now)
            if old is None or any(old[k] != new[k] for k in ("name", "model", "host", "port")):
                changed = True
            self.devices[dev_id] = new
        if changed:
            self._devices_changed()

    def _devices_changed(self):
        self._emit("DevicesChanged", None)
        self._flush_lists()

    def _expire(self):
        now = time.monotonic()
        gone = [i for i, d in self.devices.items()
                if now - d["last_seen"] > DEVICE_TTL and i != self.sm.device]
        for i in gone:
            del self.devices[i]
            if self.scanner:
                self.scanner.collector.ptr = {k: v for k, v in self.scanner.collector.ptr.items()
                                              if self.scanner.collector.txt.get(k, {}).get("id") != i}
        if gone:
            self._devices_changed()

    def _tick(self):
        now = time.monotonic()
        if self.scanner:
            interval = 1.0 if now < self.burst_until else QUERY_INTERVAL
            if now - self.last_query >= interval:
                self.last_query = now
                self.scanner.query()
        elif now - self.last_query > 10:
            self.last_query = now
            self._open_scanner()
        if now - self.last_ifcheck > 10:
            self.last_ifcheck = now
            if self.scanner and mdns.local_ipv4_interfaces() != self.scanner.interfaces:
                log("network interfaces changed, restarting discovery")
                self._open_scanner()
                self.burst(8)
        self._expire()
        if now > self.burst_until:
            self._flush_lists(force=True)
        if (not self.sm.busy and IDLE_EXIT_SECONDS
                and now - self.last_activity > IDLE_EXIT_SECONDS):
            log("idle, exiting")
            self.loop.quit()
            return False
        return True

    def _devices_variant(self):
        rows = []
        for d in sorted(self.devices.values(), key=lambda d: (d["name"].lower(), d["id"])):
            rows.append({"id": GLib.Variant("s", d["id"]), "name": GLib.Variant("s", d["name"]),
                         "model": GLib.Variant("s", d["model"]), "host": GLib.Variant("s", d["host"]),
                         "port": GLib.Variant("u", d["port"])})
        return GLib.Variant("(aa{sv})", (rows,))

    def _list_devices(self, inv):
        # right after start-up nothing is known yet: wait (briefly) for the first answers
        if self.devices or time.monotonic() > self.burst_until:
            inv.return_value(self._devices_variant())
        else:
            self.pending_lists.append(inv)
            GLib.timeout_add(4000, self._flush_lists, True)

    def _flush_lists(self, force=False):
        if self.pending_lists and (self.devices or force):
            pend, self.pending_lists = self.pending_lists, []
            for inv in pend:
                inv.return_value(self._devices_variant())
        return False

    # ---- casting
    def _start(self, dev_id):
        dev = self.devices.get(dev_id)
        if dev is None:
            raise KeyError(_("Unknown device"))
        if self.sm.busy and self.sm.device == dev_id:
            return
        if self.sm.busy:
            self._stop(_("Switching to another device"))
        self.gen += 1
        gen = self.gen
        self.sm.to(st.CONNECTING, dev_id, _("Connecting to {name}").format(name=dev["name"]))
        sess = CastSession()
        self.session = sess
        threading.Thread(target=self._worker, args=(gen, sess, dict(dev)), daemon=True,
                         name="flyplay-start").start()

    def _post(self, fn, *args):
        GLib.idle_add(lambda: (fn(*args), False)[1])

    def _worker(self, gen, sess, dev):
        try:
            conn = Gio.bus_get_sync(Gio.BusType.SESSION, None)
            connector, w, h = screencast.primary_monitor(conn)
            sess.screen = screencast.ScreenCastSession(connector)
            node = sess.screen.start()
            if sess.cancelled.is_set():
                raise RuntimeError(_("Cancelled"))
            client = castv2.CastClient(dev["host"], dev["port"],
                                       on_message=lambda m, p: self._on_cast_msg(gen, m, p),
                                       on_close=lambda r: self._post(self._cast_closed, gen, r))
            sess.client = client
            client.connect()
            sess.stream = streamer_mod.Streamer(
                node, w, h, client.local_ip(), dev["host"], audio=AUDIO, log=log, quality=self.quality,
                on_error=lambda t: self._post(self._fail, gen, t))
            url = sess.stream.start()
            log("serving", url)
            client.launch()
            if sess.cancelled.is_set():
                raise RuntimeError(_("Cancelled"))
            client.load(url, "video/mp4", "LIVE")
            # casting is declared by the MEDIA_STATUS handler (PLAYING), with a deadline
            deadline = time.monotonic() + 25
            while time.monotonic() < deadline and not sess.cancelled.is_set():
                if self.sm.state == st.CASTING:
                    return
                time.sleep(0.2)
            if not sess.cancelled.is_set():
                raise RuntimeError(_("The device did not start playing the stream"))
        except (screencast.ScreenCastError, castv2.CastError, streamer_mod.StreamError,
                RuntimeError, OSError, GLib.Error) as e:
            if not sess.cancelled.is_set():
                self._post(self._fail, gen, str(e))
        finally:
            if sess.cancelled.is_set():
                sess.teardown()      # a Stop() raced with the set-up: release what we created

    def _on_cast_msg(self, gen, msg, payload):
        if DEBUG:
            log("cast <-", msg["namespace"].rsplit(".", 1)[-1], str(payload)[:300])
        if msg["namespace"] != castv2.NS_MEDIA or payload.get("type") != "MEDIA_STATUS":
            if payload.get("type") in ("LOAD_FAILED", "LOAD_CANCELLED", "INVALID_REQUEST", "LAUNCH_ERROR"):
                self._post(self._fail, gen, _("The device rejected the stream ({reason})").format(
                    reason=payload.get("reason") or payload.get("type")))
            return
        for s in payload.get("status", []):
            player = s.get("playerState")
            log("media status:", player, s.get("idleReason", ""))
            if player == "PLAYING":
                self._post(self._playing, gen)
            elif player == "IDLE" and s.get("idleReason"):
                self._post(self._idle_from_device, gen, s["idleReason"])

    def _playing(self, gen):
        if gen == self.gen and self.sm.state == st.CONNECTING:
            name = self.devices.get(self.sm.device, {}).get("name", "")
            self.sm.to(st.CASTING, message=_("Casting to {name}").format(name=name))

    def _idle_from_device(self, gen, reason):
        if gen != self.gen or not self.sm.busy:
            return
        if reason == "ERROR":
            self._fail(gen, _("The device could not play the stream"))
        elif self.sm.state == st.CASTING:
            self._stop(_("The device stopped playback"))

    def _cast_closed(self, gen, reason):
        if gen == self.gen and self.sm.busy:
            self._fail(gen, _("Lost connection to the device ({reason})").format(reason=reason))

    def _fail(self, gen, text):
        if gen != self.gen or not self.sm.busy:
            return
        log("failure:", text)
        self.gen += 1
        self._teardown_async()
        self.sm.to(st.ERROR, message=text)

    def _teardown_async(self):
        sess, self.session = self.session, None
        if sess:
            sess.cancelled.set()
            threading.Thread(target=sess.teardown, daemon=True, name="flyplay-teardown").start()

    def _stop(self, message=""):
        self.gen += 1
        sess, self.session = self.session, None
        if sess:
            sess.cancelled.set()
            sess.teardown()          # synchronous: when Stop returns everything is gone
        if self.sm.state != st.IDLE:
            self.sm.to(st.IDLE, message=message)

    def _shutdown(self):
        sess, self.session = self.session, None
        if sess:
            sess.cancelled.set()
            sess.teardown()


def main():
    FlyPlay().run()


if __name__ == "__main__":
    main()
