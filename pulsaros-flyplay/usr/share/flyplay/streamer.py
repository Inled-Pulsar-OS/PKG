"""GStreamer capture -> H.264/AAC fragmented MP4 -> progressive HTTP stream."""
import http.server
import os
import queue
import secrets
import socket
import socketserver
import threading
import time

import gi
gi.require_version("Gst", "1.0")
gi.require_version("GstVideo", "1.0")
from gi.repository import Gst, GstVideo, GLib

import mp4frag
from mp4frag import FragmentSplitter

Gst.init(None)

FPS = 30
CLIENT_QUEUE = 200          # hard cap of queued fragments per client (safety net)
BACKLOG_SECONDS = 1.5       # a client further behind than this is moved to the live edge

# name -> (max width, max height, bitrate kbit/s, x264 preset, key-frame interval in frames)
# The key-frame interval equals one fragment (15 frames = 0.5 s) so every fragment starts on an IDR
# frame: a receiver may join at any fragment and the Chromecast measured best with this layout.
PROFILES = {
    "low-latency": (1280, 720, 3000, "ultrafast", 15),
    "balanced": (1600, 900, 4500, "veryfast", 15),
    "quality": (1920, 1080, 6000, "veryfast", 15),
}
QUALITIES = ("auto",) + tuple(PROFILES)
# fMP4 fragment duration. Measured on a real Chromecast (Default Media Receiver): 500 ms plays
# smoothly with audio (about 1.7-2.0 s behind the screen); 250 ms and 100 ms stall with audio and
# 100 ms also rebuffers at start (about 3 s behind), so do not lower it without testing on a TV.
FRAGMENT_MS = 500
# hardware H.264 encoders, in order of preference (GStreamer element name)
HW_ENCODERS = ("nvh264enc", "vah264lpenc", "vah264enc", "qsvh264enc")


def fragment_ms():
    try:
        return max(20, int(os.environ.get("FLYPLAY_FRAGMENT_MS", FRAGMENT_MS)))
    except ValueError:
        return FRAGMENT_MS


class StreamError(Exception):
    pass


def target_size(w, h, max_w=1920, max_h=1080):
    """Fit (w,h) inside max box, keep aspect, never upscale, even dimensions."""
    if w <= 0 or h <= 0:
        raise ValueError("invalid size")
    scale = min(1.0, max_w / w, max_h / h)
    return max(2, int(w * scale) // 2 * 2), max(2, int(h * scale) // 2 * 2)


def have(factory):
    return Gst.ElementFactory.find(factory) is not None


def choose_quality(quality, cpus=None, hw=False):
    """Resolve 'auto' to a concrete profile name (hardware encoder or enough cores: full HD)."""
    if quality in PROFILES:
        return quality
    cpus = cpus if cpus is not None else (os.cpu_count() or 2)
    if hw or cpus >= 8:
        return "quality"
    return "balanced" if cpus >= 4 else "low-latency"


def available_encoders():
    """Encoders usable on this machine, preferred first; x264 is always the last resort."""
    env = os.environ.get("FLYPLAY_ENCODER", "auto")
    if env == "x264":
        return ["x264enc"] if have("x264enc") else []
    found = [e for e in HW_ENCODERS if have(e)]
    if env not in ("auto", ""):
        found = [e for e in found if e == env]
    return found + (["x264enc"] if have("x264enc") else [])


def _props(factory, wanted):
    """'name=value' string with only the properties the installed plugin version knows."""
    el = Gst.ElementFactory.make(factory, None)
    out = []
    for key, val in wanted:
        if el is not None and el.find_property(key) is not None:
            out.append("%s=%s" % (key, val))
    return " ".join(out)


def encoder_description(encoder, bitrate, preset, keyint):
    """Gst description of the video encoder; input is raw video, output H.264."""
    if encoder == "x264enc":
        # zerolatency = no lookahead, no B-frames, sliced threads
        return ("x264enc tune=zerolatency speed-preset=%s bitrate=%d key-int-max=%d bframes=0 "
                "option-string=level=4.1 ! video/x-h264,profile=high"
                % (preset, bitrate, keyint))
    if encoder == "nvh264enc":
        return "nvh264enc " + _props(encoder, [("bitrate", bitrate), ("gop-size", keyint),
                                                ("bframes", 0), ("zerolatency", "true"),
                                                ("rc-mode", "cbr"), ("repeat-sequence-header", "true")])
    if encoder in ("vah264lpenc", "vah264enc"):
        return encoder + " " + _props(encoder, [("bitrate", bitrate), ("key-int-max", keyint),
                                                 ("b-frames", 0), ("rate-control", "cbr"),
                                                 ("target-usage", 7)])
    if encoder == "qsvh264enc":
        return "qsvh264enc " + _props(encoder, [("bitrate", bitrate), ("gop-size", keyint),
                                                 ("b-frames", 0), ("rate-control", "cbr")])
    raise StreamError("unknown encoder " + encoder)


def audio_encoder():
    for enc in ("fdkaacenc", "avenc_aac"):
        if have(enc):
            return enc
    return None


def build_description(node_id, width, height, audio, audio_source="@DEFAULT_MONITOR@",
                      quality="balanced", encoder="x264enc"):
    for need in ("pipewiresrc", "mp4mux", "h264parse", encoder):
        if not have(need):
            raise StreamError("missing GStreamer element: " + need)
    max_w, max_h, bitrate, preset, keyint = PROFILES[choose_quality(quality, hw=encoder != "x264enc")]
    preset = os.environ.get("FLYPLAY_X264_PRESET") or preset
    w, h = target_size(width, height, max_w, max_h)
    raw = "NV12" if encoder != "x264enc" else "I420"
    desc = (
        # frames are dropped (not queued) whenever the encoder is behind: latency over smoothness
        "pipewiresrc path=%d always-copy=true keepalive-time=100 do-timestamp=true ! "
        "queue max-size-buffers=1 max-size-bytes=0 max-size-time=0 leaky=downstream ! "
        "videorate skip-to-first=true ! video/x-raw,framerate=%d/1 ! "
        "videoconvert ! videoscale ! video/x-raw,format=%s,width=%d,height=%d ! "
        "queue max-size-buffers=2 max-size-bytes=0 max-size-time=0 leaky=downstream ! "
        "%s ! h264parse name=parse ! video/x-h264,stream-format=avc,alignment=au ! "
        "queue max-size-buffers=0 max-size-bytes=0 max-size-time=500000000 ! mux. "
        % (node_id, FPS, raw, w, h, encoder_description(encoder, bitrate, preset, keyint)))
    mux = ("mp4mux name=mux fragment-duration=%d streamable=true ! "
           "appsink name=sink emit-signals=true sync=false max-buffers=64"
           % fragment_ms())
    if audio:
        enc = audio_encoder()
        if enc and have("pulsesrc") and have("aacparse"):
            # a silent source keeps the audio timeline running when nothing is playing
            desc += (
                "pulsesrc device=%s buffer-time=100000 latency-time=20000 provide-clock=false "
                "do-timestamp=true ! audio/x-raw,rate=48000,channels=2 ! queue ! amix. "
                "audiotestsrc wave=silence is-live=true samplesperbuffer=960 ! "
                "audio/x-raw,rate=48000,channels=2 ! amix. "
                "audiomixer name=amix latency=60000000 ! audioconvert ! audioresample ! "
                "audio/x-raw,rate=48000,channels=2 ! %s bitrate=128000 ! aacparse ! "
                "queue max-size-buffers=0 max-size-bytes=0 max-size-time=500000000 ! mux. "
                % (audio_source, enc))
    return desc + mux


class _Server(socketserver.ThreadingMixIn, http.server.HTTPServer):
    daemon_threads = True
    allow_reuse_address = True


class _Client:
    """One HTTP receiver: its fragment queue and whether it still waits for a keyframe."""

    def __init__(self):
        self.q = queue.Queue(CLIENT_QUEUE)
        self.need_key = True
        self.wait_since = time.monotonic()      # waiting for a keyframe since
        self.pending = 0                        # queued video fragments (each lasts one fragment_ms)


class Streamer:
    def __init__(self, node_id, width, height, bind_ip, allowed_ip, audio=True,
                 on_error=None, log=None, quality="auto"):
        self.node_id, self.width, self.height = node_id, width, height
        self.bind_ip, self.allowed_ip = bind_ip, allowed_ip
        self.audio = audio
        self.quality = quality
        self.on_error = on_error
        self.log = log or (lambda *a: None)
        self.token = secrets.token_urlsafe(12)
        self.splitter = FragmentSplitter(self._on_fragment)
        self.video_track = 1
        self.clients = set()
        self.lock = threading.Lock()
        self.pipeline = None
        self.encoder = None
        self.httpd = None
        self._stop = threading.Event()
        self.first_client = threading.Event()
        self.skipped = 0            # times a slow receiver was moved to the live edge

    # ---- HTTP
    def url(self):
        return "http://%s:%d/%s/stream.mp4" % (self.bind_ip, self.httpd.server_address[1], self.token)

    def _make_handler(streamer):
        class Handler(http.server.BaseHTTPRequestHandler):
            protocol_version = "HTTP/1.1"

            def setup(self):
                super().setup()
                try:
                    self.connection.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
                except OSError:
                    pass

            def log_message(self, *a):
                pass

            def do_OPTIONS(self):
                self.send_response(204)
                self._cors()
                self.end_headers()

            def _cors(self):
                self.send_header("Access-Control-Allow-Origin", "*")
                self.send_header("Access-Control-Allow-Headers", "*")

            def do_GET(self):
                if (self.client_address[0] != streamer.allowed_ip
                        or self.path.split("?")[0] != "/%s/stream.mp4" % streamer.token):
                    self.send_error(403)
                    return
                cl = _Client()
                streamer.first_client.set()
                streamer.log("receiver connected to the stream")
                self.send_response(200)
                self._cors()
                self.send_header("Content-Type", "video/mp4")
                self.send_header("Cache-Control", "no-store")
                self.send_header("Transfer-Encoding", "chunked")
                self.end_headers()
                try:
                    # init segment is available because we only LOAD after it exists
                    self._chunk(streamer.splitter.init)
                    with streamer.lock:
                        streamer.clients.add(cl)
                    while not streamer._stop.is_set():
                        try:
                            data = cl.q.get(timeout=1.0)
                        except queue.Empty:
                            continue
                        if data is None:
                            break
                        data, is_video = data
                        if is_video:
                            cl.pending -= 1
                        self._chunk(data)
                except (OSError, ValueError):
                    pass
                finally:
                    with streamer.lock:
                        streamer.clients.discard(cl)

            def _chunk(self, data):
                self.wfile.write(b"%x\r\n" % len(data) + data + b"\r\n")
                self.wfile.flush()
        return Handler

    def _on_fragment(self, frag):
        key = mp4frag.starts_with_keyframe(frag, self.video_track)   # None: audio-only fragment
        want_key = False
        with self.lock:
            for cl in list(self.clients):
                if not cl.need_key and cl.pending * fragment_ms() / 1000.0 > BACKLOG_SECONDS:
                    # receiver (Wi-Fi) is behind: drop what is queued and resume at the next keyframe
                    self.skipped += 1
                    self.log("receiver is %d fragments behind, skipping to the live edge" % cl.pending)
                    try:
                        while True:
                            cl.q.get_nowait()
                    except queue.Empty:
                        pass
                    cl.pending = 0
                    cl.need_key = want_key = True
                    cl.wait_since = time.monotonic()
                if cl.need_key:
                    # wait for a video keyframe (audio before it is useless), but never forever
                    if not key and not (key is False and time.monotonic() - cl.wait_since > 3.0):
                        continue
                    cl.need_key = False
                try:
                    cl.q.put_nowait((frag, key is not None))
                    if key is not None:
                        cl.pending += 1
                except queue.Full:
                    self.clients.discard(cl)
                    try:
                        cl.q.get_nowait(); cl.q.put_nowait(None)   # tell the handler to close
                    except (queue.Empty, queue.Full):
                        pass
        if want_key:
            self.request_keyframe()

    def request_keyframe(self):
        pipe = self.pipeline
        parse = pipe.get_by_name("parse") if pipe else None
        if parse is not None:
            ev = GstVideo.video_event_new_upstream_force_key_unit(Gst.CLOCK_TIME_NONE, True, 0)
            parse.get_static_pad("src").send_event(ev)

    # ---- pipeline
    def _launch(self, encoder):
        desc = build_description(self.node_id, self.width, self.height, self.audio,
                                 quality=self.quality, encoder=encoder)
        self.log("pipeline: " + desc)
        try:
            self.pipeline = Gst.parse_launch(desc)
        except GLib.Error as e:
            raise StreamError("cannot build the pipeline: %s" % e)
        self.encoder = encoder
        self.splitter = FragmentSplitter(self._on_fragment)
        self.pipeline.get_by_name("sink").connect("new-sample", self._on_sample)
        if self.pipeline.set_state(Gst.State.PLAYING) == Gst.StateChangeReturn.FAILURE:
            self._drop_pipeline()
            raise StreamError("the capture pipeline could not start (%s)" % encoder)
        for _ in range(60):          # up to 6 s until the first fragment
            if self.splitter.init:
                self.video_track = mp4frag.video_track_id(self.splitter.init) or 1
                return
            msg = self.pipeline.get_bus().timed_pop_filtered(100 * Gst.MSECOND, Gst.MessageType.ERROR)
            if msg is not None:
                err, dbg = msg.parse_error()
                self._drop_pipeline()
                raise StreamError("%s: %s" % (encoder, err.message))
            if self._stop.is_set():
                break
        self._drop_pipeline()
        raise StreamError("no video frames received from the screen capture")

    def _drop_pipeline(self):
        if self.pipeline:
            self.pipeline.set_state(Gst.State.NULL)
            self.pipeline = None

    def start(self):
        encoders = available_encoders()
        if not encoders:
            raise StreamError("missing GStreamer element: x264enc")
        self.httpd = _Server((self.bind_ip, 0), self._make_handler())
        last = None
        for enc in encoders:                # hardware first, software as the fallback
            try:
                self._launch(enc)
                last = None
                break
            except StreamError as e:
                self.log("encoder %s failed: %s" % (enc, e))
                last = e
        if last is not None:
            self.stop()
            raise last
        self.log("encoder: " + self.encoder)
        threading.Thread(target=self.httpd.serve_forever, daemon=True, name="flyplay-http").start()
        threading.Thread(target=self._watch_bus, daemon=True, name="flyplay-bus").start()
        return self.url()

    def _on_sample(self, sink):
        sample = sink.emit("pull-sample")
        buf = sample.get_buffer()
        ok, info = buf.map(Gst.MapFlags.READ)
        if ok:
            try:
                self.splitter.feed(bytes(info.data))
            except ValueError as e:
                self._fail("invalid media stream: %s" % e)
            finally:
                buf.unmap(info)
        return Gst.FlowReturn.OK

    def _watch_bus(self):
        bus = self.pipeline.get_bus()
        while not self._stop.is_set():
            msg = bus.timed_pop_filtered(500 * Gst.MSECOND, Gst.MessageType.ERROR | Gst.MessageType.EOS)
            if msg is None:
                continue
            if msg.type == Gst.MessageType.ERROR:
                err, dbg = msg.parse_error()
                self.log("gst error: %s (%s)" % (err.message, dbg))
                self._fail("capture pipeline error: %s" % err.message)
            else:
                self._fail("capture ended")
            return

    def _fail(self, text):
        if not self._stop.is_set() and self.on_error:
            self.on_error(text)

    def stop(self):
        self._stop.set()
        with self.lock:
            for cl in self.clients:
                try:
                    cl.q.put_nowait(None)
                except queue.Full:
                    pass
            self.clients.clear()
        self._drop_pipeline()
        if self.httpd:
            threading.Thread(target=self.httpd.shutdown, daemon=True).start()
            self.httpd.server_close()
            self.httpd = None
