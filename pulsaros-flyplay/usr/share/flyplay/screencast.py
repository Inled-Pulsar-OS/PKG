"""org.gnome.Mutter.ScreenCast + DisplayConfig helpers (no portal prompt)."""
import threading

import gi
gi.require_version("Gio", "2.0")
from gi.repository import Gio, GLib

BUS = "org.gnome.Mutter.ScreenCast"
PATH = "/org/gnome/Mutter/ScreenCast"


class ScreenCastError(Exception):
    pass


def _call(conn, name, path, iface, method, params, reply, timeout=10000):
    try:
        return conn.call_sync(name, path, iface, method, params, GLib.VariantType(reply),
                              Gio.DBusCallFlags.NONE, timeout, None)
    except GLib.Error as e:
        raise ScreenCastError("%s.%s: %s" % (iface, method, e.message))


def primary_monitor(conn):
    """Return (connector, width, height) of the primary monitor."""
    state = _call(conn, "org.gnome.Mutter.DisplayConfig", "/org/gnome/Mutter/DisplayConfig",
                  "org.gnome.Mutter.DisplayConfig", "GetCurrentState", None,
                  "(ua((ssss)a(siiddada{sv})a{sv})a(iiduba(ssss)a{sv})a{sv})")
    _serial, monitors, logical, _props = state.unpack()
    modes = {}
    for (connector, _v, _p, _s), mlist, _mp in monitors:
        cur = [m for m in mlist if m[6].get("is-current")]
        if cur:
            modes[connector] = (cur[0][1], cur[0][2])
    chosen = None
    for _x, _y, _scale, _tr, primary, mons, _lp in logical:
        for m in mons:
            if m[0] in modes and (primary or chosen is None):
                chosen = m[0]
        if primary and chosen:
            break
    if not chosen:
        raise ScreenCastError("no active monitor found")
    return (chosen,) + modes[chosen]


class ScreenCastSession:
    """Mutter ScreenCast session for one monitor; yields a PipeWire node id.

    start() blocks: call it from a worker thread while a GLib main loop runs."""

    def __init__(self, connector):
        self.conn = Gio.bus_get_sync(Gio.BusType.SESSION, None)
        self.connector = connector
        self.session = None
        self.stream = None
        self.node_id = None
        self._sub = None
        self._got = threading.Event()

    def start(self, timeout=10.0):
        res = _call(self.conn, BUS, PATH, "org.gnome.Mutter.ScreenCast", "CreateSession",
                    GLib.Variant("(a{sv})", ({},)), "(o)")
        self.session = res.unpack()[0]
        # cursor-mode 1 = embedded in the video
        res = _call(self.conn, BUS, self.session, "org.gnome.Mutter.ScreenCast.Session",
                    "RecordMonitor",
                    GLib.Variant("(sa{sv})", (self.connector, {"cursor-mode": GLib.Variant("u", 1)})),
                    "(o)")
        self.stream = res.unpack()[0]
        self._sub = self.conn.signal_subscribe(BUS, "org.gnome.Mutter.ScreenCast.Stream",
                                               "PipeWireStreamAdded", self.stream, None,
                                               Gio.DBusSignalFlags.NONE, self._on_added)
        _call(self.conn, BUS, self.session, "org.gnome.Mutter.ScreenCast.Session", "Start", None, "()")
        # the signal is delivered by the GLib main loop running in another thread
        self._got.wait(timeout)
        if self.node_id is None:
            self.stop()
            raise ScreenCastError("Mutter did not provide a PipeWire stream")
        return self.node_id

    def _on_added(self, _c, _s, _p, _i, _sig, params):
        self.node_id = params.unpack()[0]
        self._got.set()

    def stop(self):
        if self._sub is not None:
            self.conn.signal_unsubscribe(self._sub)
            self._sub = None
        if self.session:
            try:
                _call(self.conn, BUS, self.session, "org.gnome.Mutter.ScreenCast.Session",
                      "Stop", None, "()", 3000)
            except ScreenCastError:
                pass
            self.session = None
