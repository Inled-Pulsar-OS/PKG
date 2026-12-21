"""Unit tests (no network, no GStreamer pipeline). Run: python3 -m unittest discover -s tests"""
import os
import socket
import struct
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "usr", "share", "flyplay"))

import castv2  # noqa: E402
import mdns  # noqa: E402
import mp4frag  # noqa: E402
import state  # noqa: E402


class CastFraming(unittest.TestCase):
    def test_known_bytes(self):
        raw = castv2.encode_message("s", "d", "n", "{}")
        self.assertEqual(raw, bytes([0x08, 0x00, 0x12, 1, ord("s"), 0x1A, 1, ord("d"),
                                     0x22, 1, ord("n"), 0x28, 0x00, 0x32, 2]) + b"{}")

    def test_roundtrip_and_long_payload(self):
        payload = '{"type":"LOAD","x":"%s"}' % ("é" * 300)   # > 127 bytes: 2-byte varint length
        m = castv2.decode_message(castv2.encode_message("sender-0", "receiver-0", castv2.NS_MEDIA, payload))
        self.assertEqual((m["source"], m["dest"], m["namespace"], m["payload"], m["payload_type"]),
                         ("sender-0", "receiver-0", castv2.NS_MEDIA, payload, 0))

    def test_frame_reader_split_and_joined(self):
        a = castv2.frame(castv2.encode_message("a", "b", "c", "1"))
        b = castv2.frame(castv2.encode_message("a", "b", "c", "2"))
        stream = a + b
        fr = castv2.FrameReader()
        out = []
        for i in range(len(stream)):            # one byte at a time
            out += fr.feed(stream[i:i + 1])
        self.assertEqual([castv2.decode_message(x)["payload"] for x in out], ["1", "2"])
        self.assertEqual(len(castv2.FrameReader().feed(stream)), 2)

    def test_rejects_garbage(self):
        with self.assertRaises(ValueError):
            castv2.FrameReader().feed(struct.pack(">I", 1 << 30))
        with self.assertRaises(ValueError):
            castv2.decode_message(b"\x12\x10abc")  # length longer than data

    def test_binary_payload_and_unknown_fields_skipped(self):
        data = castv2.encode_message("a", "b", "c", "x") + b"\x38\x07" + b"\x45\x01\x02\x03\x04"
        self.assertEqual(castv2.decode_message(data)["payload"], "x")


def _name(n):
    return b"".join(bytes([len(l)]) + l.encode() for l in n.split(".")) + b"\x00"


def _rr(name_bytes, rtype, rdata, ttl=120):
    return name_bytes + struct.pack(">HHIH", rtype, 0x8001, ttl, len(rdata)) + rdata


def cast_response(ttl=120):
    """A response shaped like a real Chromecast's (PTR + SRV + TXT + A, with name compression)."""
    inst = "Chromecast-abc._googlecast._tcp.local"
    head = struct.pack(">HHHHHH", 0, 0x8400, 0, 4, 0, 0)
    ptr_name = _name("_googlecast._tcp.local")
    pkt = head + _rr(ptr_name, mdns.TYPE_PTR, _name(inst), ttl)
    inst_off = len(head) + len(ptr_name) + 10                      # where the PTR rdata (instance) starts
    ptr_inst = struct.pack(">H", 0xC000 | inst_off)                # compressed pointer to instance
    txt = b"".join(bytes([len(x)]) + x for x in
                   (b"id=2b3502ca455c", b"md=Chromecast", b"fn=Sal\xc3\xb3n", b"rs=", b"flag"))
    pkt += _rr(ptr_inst, mdns.TYPE_TXT, txt, ttl)
    host = _name("dev-1.local")
    pkt += _rr(ptr_inst, mdns.TYPE_SRV, struct.pack(">HHH", 0, 0, 8009) + host, ttl)
    pkt += _rr(host, mdns.TYPE_A, socket.inet_aton("172.16.180.136"), ttl)
    return pkt


class Mdns(unittest.TestCase):
    def test_query_packet(self):
        q = mdns.build_query("_googlecast._tcp.local", mdns.TYPE_PTR, unicast=False)
        self.assertEqual(q[:12], struct.pack(">HHHHHH", 0, 0, 1, 0, 0, 0))
        self.assertTrue(q.endswith(b"\x00" + struct.pack(">HH", 12, 1)))
        self.assertTrue(mdns.build_query("a.b").endswith(struct.pack(">HH", 12, 0x8001)))

    def test_txt(self):
        self.assertEqual(mdns.parse_txt(b"\x05fn=Hi\x04ID=1\x03rs=\x00\x04flag"),
                         {"fn": "Hi", "id": "1", "rs": "", "flag": ""})

    def test_device_from_response(self):
        col = mdns.CastCollector()
        col.feed(cast_response(), "172.16.180.136")
        self.assertEqual(col.devices(), {"2b3502ca455c": {
            "id": "2b3502ca455c", "name": "Sal\u00f3n", "model": "Chromecast",
            "host": "172.16.180.136", "port": 8009, "ttl": 120}})

    def test_goodbye_removes_device(self):
        col = mdns.CastCollector()
        col.feed(cast_response(), "1.2.3.4")
        col.feed(cast_response(ttl=0), "1.2.3.4")
        self.assertEqual(col.devices(), {})

    def test_partial_and_garbage_packets_ignored(self):
        col = mdns.CastCollector()
        pkt = cast_response()
        for bad in (b"", b"\x00" * 5, pkt[:40], pkt[:-3]):
            col.feed(bad)
        self.assertEqual(col.devices(), {})      # never a half-built device
        loop = b"\x00" * 6 + struct.pack(">HHH", 1, 0, 0) + b"\xc0\x0c" + b"\x00" * 10
        with self.assertRaises(ValueError):
            mdns.read_name(b"\xc0\x00", 0)       # pointer loop

    def test_falls_back_to_source_ip_without_a_record(self):
        pkt = cast_response()
        col = mdns.CastCollector()
        col.feed(pkt, "10.0.0.9")
        col.addr.clear()
        self.assertEqual(col.devices()["2b3502ca455c"]["host"], "10.0.0.9")


class Machine(unittest.TestCase):
    def test_happy_path_and_events(self):
        ev = []
        m = state.StateMachine(lambda *a: ev.append(a))
        m.to(state.CONNECTING, "dev", "c")
        m.to(state.CASTING, message="on")
        self.assertTrue(m.busy)
        m.to(state.IDLE, message="stopped")
        self.assertEqual((m.state, m.device, m.busy), ("idle", "", False))
        self.assertEqual([e[0] for e in ev], ["connecting", "casting", "idle"])
        self.assertEqual(ev[1], ("casting", "dev", "on"))

    def test_illegal_transitions(self):
        m = state.StateMachine()
        with self.assertRaises(ValueError):
            m.to(state.CASTING)                  # idle -> casting
        with self.assertRaises(ValueError):
            m.to("bogus")
        m.to(state.CONNECTING, "d")
        m.to(state.ERROR, message="boom")
        with self.assertRaises(ValueError):
            m.to(state.CASTING)                  # error -> casting
        m.to(state.CONNECTING, "d2")             # retry allowed
        self.assertEqual(m.device, "d2")

    def test_no_event_when_nothing_changed(self):
        ev = []
        m = state.StateMachine(lambda *a: ev.append(a))
        self.assertFalse(m.to(state.IDLE))
        self.assertEqual(ev, [])


def box(typ, payload=b""):
    return struct.pack(">I4s", 8 + len(payload), typ) + payload


class Fragments(unittest.TestCase):
    def test_split_init_and_fragments_any_chunking(self):
        stream = box(b"ftyp", b"iso5") + box(b"moov", b"m" * 40)
        frags = [box(b"moof", b"a" * 10) + box(b"mdat", b"x" * 100),
                 box(b"moof", b"b" * 10) + box(b"mdat", b"y" * 5)]
        stream += frags[0] + frags[1]
        got = []
        sp = mp4frag.FragmentSplitter(got.append)
        for i in range(0, len(stream), 7):
            sp.feed(stream[i:i + 7])
        self.assertEqual(sp.init, box(b"ftyp", b"iso5") + box(b"moov", b"m" * 40))
        self.assertEqual(got, frags)

    def test_bad_box(self):
        with self.assertRaises(ValueError):
            mp4frag.FragmentSplitter().feed(struct.pack(">I4s", 3, b"free"))


def moof(track, flags_first=None, sample_flags=None, default=None):
    """Synthetic moof: one traf with tfhd (+ optional default flags) and a one-sample trun."""
    tfhd_flags = 0x20 if default is not None else 0
    tfhd = box(b"tfhd", struct.pack(">II", tfhd_flags, track) + (struct.pack(">I", default) if default is not None else b""))
    trun_flags = 0x1 | (0x4 if flags_first is not None else 0) | (0x400 if sample_flags is not None else 0)
    body = struct.pack(">II", trun_flags, 1) + struct.pack(">i", 0)
    if flags_first is not None:
        body += struct.pack(">I", flags_first)
    if sample_flags is not None:
        body += struct.pack(">I", sample_flags)
    return box(b"moof", box(b"traf", tfhd + box(b"trun", body)))


class Keyframes(unittest.TestCase):
    NON_SYNC = 0x10000

    def test_per_sample_flags(self):
        self.assertTrue(mp4frag.starts_with_keyframe(moof(1, sample_flags=0x2000000), 1))
        self.assertFalse(mp4frag.starts_with_keyframe(moof(1, sample_flags=self.NON_SYNC | 0x1000000), 1))

    def test_first_sample_flags_and_default(self):
        self.assertFalse(mp4frag.starts_with_keyframe(moof(1, flags_first=self.NON_SYNC), 1))
        self.assertTrue(mp4frag.starts_with_keyframe(moof(1, flags_first=0), 1))
        self.assertFalse(mp4frag.starts_with_keyframe(moof(1, default=self.NON_SYNC), 1))

    def test_other_track_is_not_the_video_and_unknown_means_key(self):
        two = box(b"moof", moof(2, sample_flags=0)[8:] + moof(1, sample_flags=self.NON_SYNC)[8:])
        self.assertFalse(mp4frag.starts_with_keyframe(two, 1))
        self.assertTrue(mp4frag.starts_with_keyframe(two, 2))
        self.assertTrue(mp4frag.starts_with_keyframe(b"", 1))
        self.assertIsNone(mp4frag.starts_with_keyframe(moof(2, sample_flags=0), 1))   # audio-only moof

    def test_video_track_id(self):
        def trak(tid, handler):
            tkhd = box(b"tkhd", struct.pack(">I", 0) + b"\0" * 8 + struct.pack(">I", tid))
            hdlr = box(b"hdlr", b"\0" * 4 + b"\0" * 4 + handler)
            return box(b"trak", tkhd + box(b"mdia", hdlr))
        init = box(b"ftyp", b"iso5") + box(b"moov", trak(1, b"soun") + trak(2, b"vide"))
        self.assertEqual(mp4frag.video_track_id(init), 2)
        self.assertIsNone(mp4frag.video_track_id(box(b"ftyp", b"x")))


class Sizes(unittest.TestCase):
    def test_target_size(self):
        import streamer
        self.assertEqual(streamer.target_size(3840, 2160), (1920, 1080))
        self.assertEqual(streamer.target_size(2560, 1600), (1728, 1080))
        self.assertEqual(streamer.target_size(1280, 720), (1280, 720))
        self.assertEqual(streamer.target_size(1367, 769), (1366, 768))   # even sizes
        self.assertEqual(streamer.target_size(1080, 1920), (606, 1080))
        self.assertEqual(streamer.target_size(1920, 1080, 1280, 720), (1280, 720))
        self.assertEqual(streamer.target_size(1280, 800, 1600, 900), (1280, 800))   # never upscale


class Fanout(unittest.TestCase):
    def frag(self, key):
        return moof(1, sample_flags=0 if key else 0x10000) + box(b"mdat", b"x" * 8)

    def test_new_receiver_waits_for_a_keyframe_and_slow_one_skips_to_live(self):
        import streamer
        s = streamer.Streamer(1, 1920, 1080, "127.0.0.1", "127.0.0.1", audio=False)
        cl = streamer._Client()
        s.clients.add(cl)
        s._on_fragment(self.frag(False))
        s._on_fragment(self.frag(False))
        s._on_fragment(moof(2, sample_flags=0) + box(b"mdat", b"a"))       # audio before the first IDR
        self.assertEqual(cl.q.qsize(), 0)                 # delta frames before the first IDR are dropped
        s._on_fragment(self.frag(True))
        s._on_fragment(moof(2, sample_flags=0) + box(b"mdat", b"a"))       # audio after it is kept
        self.assertEqual(cl.q.qsize(), 2)
        self.assertEqual(cl.pending, 1)                   # audio does not count as backlog
        for _ in range(int(streamer.BACKLOG_SECONDS * 1000 / streamer.FRAGMENT_MS) + 2):
            s._on_fragment(self.frag(False))              # receiver is not reading
        self.assertEqual(s.skipped, 1)
        self.assertTrue(cl.need_key)
        self.assertEqual(cl.q.qsize(), 0)                 # backlog dropped, nothing stale is delivered
        s._on_fragment(self.frag(True))
        self.assertEqual(cl.q.qsize(), 1)


class Quality(unittest.TestCase):
    def test_auto_follows_cpu_and_hardware(self):
        import streamer
        self.assertEqual(streamer.choose_quality("auto", cpus=2), "low-latency")
        self.assertEqual(streamer.choose_quality("auto", cpus=4), "balanced")
        self.assertEqual(streamer.choose_quality("auto", cpus=16), "quality")
        self.assertEqual(streamer.choose_quality("auto", cpus=2, hw=True), "quality")
        self.assertEqual(streamer.choose_quality("low-latency", cpus=64), "low-latency")

    def test_pipeline_description(self):
        import streamer
        if not (streamer.have("x264enc") and streamer.have("mp4mux") and streamer.have("pipewiresrc")):
            self.skipTest("GStreamer plugins missing")
        d = streamer.build_description(7, 3840, 2160, False, quality="low-latency")
        self.assertIn("pipewiresrc path=7", d)
        self.assertIn("width=1280,height=720", d)
        self.assertIn("leaky=downstream", d)               # drops frames instead of queueing them
        self.assertIn("tune=zerolatency", d)
        self.assertIn("bframes=0", d)
        self.assertIn("fragment-duration=%d" % streamer.FRAGMENT_MS, d)
        self.assertNotIn("pulsesrc", d)
        if streamer.audio_encoder() and streamer.have("pulsesrc") and streamer.have("aacparse"):
            a = streamer.build_description(7, 1920, 1080, True, quality="quality")
            self.assertIn("pulsesrc device=@DEFAULT_MONITOR@", a)
            self.assertIn("rate=48000,channels=2", a)
            self.assertIn("bitrate=128000", a)
            self.assertIn("width=1920,height=1080", a)
        self.assertIn("video/x-h264,stream-format=avc", d)

    def test_unknown_encoder_property_is_dropped(self):
        import streamer
        if not streamer.have("x264enc"):
            self.skipTest("x264enc missing")
        self.assertEqual(streamer._props("x264enc", [("bitrate", 1000), ("no-such-prop", 1)]), "bitrate=1000")

    def test_encoder_order_prefers_hardware_and_always_ends_with_x264(self):
        import streamer
        saved = streamer.have
        try:
            streamer.have = lambda f: f in ("vah264lpenc", "x264enc", "nvh264enc")
            self.assertEqual(streamer.available_encoders(), ["nvh264enc", "vah264lpenc", "x264enc"])
            os.environ["FLYPLAY_ENCODER"] = "x264"
            self.assertEqual(streamer.available_encoders(), ["x264enc"])
        finally:
            streamer.have = saved
            os.environ.pop("FLYPLAY_ENCODER", None)


if __name__ == "__main__":
    unittest.main()
