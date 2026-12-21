#!/usr/bin/env python3
"""TEST TOOL, not shipped: a stand-in for the pulsaros-flyplay backend.

Implements only the documented D-Bus contract (name org.pulsaros.FlyPlay) with
canned devices, so the Control Center FlyPlay widget can be driven without a
Chromecast. Device id "bad" always ends in State=error.

    fake_flyplay.py [--delay SECONDS]     (session bus)
"""
import argparse
import dbus
import dbus.mainloop.glib
import dbus.service
from gi.repository import GLib

NAME = "org.pulsaros.FlyPlay"
PATH = "/org/pulsaros/FlyPlay"
IFACE = "org.pulsaros.FlyPlay"

DEVICES = [
    {"id": "living", "name": "Living Room TV", "model": "Chromecast Ultra", "host": "192.168.1.40", "port": 8009},
    {"id": "bedroom", "name": "Bedroom", "model": "Google Nest Hub", "host": "192.168.1.41", "port": 8009},
    {"id": "bad", "name": "Broken Cast", "model": "Chromecast", "host": "192.168.1.42", "port": 8009},
]


class FakeFlyPlay(dbus.service.Object):
    def __init__(self, bus, delay):
        super().__init__(dbus.service.BusName(NAME, bus), PATH)
        self.delay = delay
        self.props = {"State": "idle", "CurrentDevice": "", "Message": ""}

    def _set(self, state, dev, msg):
        self.props.update(State=state, CurrentDevice=dev, Message=msg)
        self.StateChanged(state, dev, msg)
        self.PropertiesChanged(IFACE, dict(self.props), [])

    @dbus.service.signal("org.freedesktop.DBus.Properties", signature="sa{sv}as")
    def PropertiesChanged(self, iface, changed, inval):
        pass

    @dbus.service.method("org.freedesktop.DBus.Properties", in_signature="ss", out_signature="v")
    def Get(self, iface, prop):
        return self.props[prop]

    @dbus.service.method("org.freedesktop.DBus.Properties", in_signature="s", out_signature="a{sv}")
    def GetAll(self, iface):
        return dict(self.props)

    @dbus.service.method(IFACE, out_signature="aa{sv}")
    def ListDevices(self):
        return dbus.Array([
            dbus.Dictionary({
                "id": d["id"], "name": d["name"], "model": d["model"], "host": d["host"],
                "port": dbus.UInt32(d["port"]),
            }, signature="sv") for d in DEVICES], signature="a{sv}")

    @dbus.service.method(IFACE)
    def Rescan(self):
        GLib.timeout_add(300, lambda: (self.DevicesChanged(), False)[1])

    @dbus.service.method(IFACE, in_signature="s")
    def Start(self, dev_id):
        self._set("connecting", dev_id, "")

        def done():
            if dev_id == "bad":
                self._set("error", dev_id, "Could not reach the device")
            else:
                self._set("casting", dev_id, "")
            return False
        GLib.timeout_add(int(self.delay * 1000), done)

    @dbus.service.method(IFACE)
    def Stop(self):
        self._set("idle", "", "")

    @dbus.service.signal(IFACE)
    def DevicesChanged(self):
        pass

    @dbus.service.signal(IFACE, signature="sss")
    def StateChanged(self, state, dev, msg):
        pass


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--delay", type=float, default=1.5)
    a = ap.parse_args()
    dbus.mainloop.glib.DBusGMainLoop(set_as_default=True)
    FakeFlyPlay(dbus.SessionBus(), a.delay)
    GLib.MainLoop().run()
