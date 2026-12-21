"""GStreamer capture -> H.264/AAC fragmented MP4 -> progressive HTTP stream."""
import http.server
import queue
import secrets
import socketserver
import threading

import gi
gi.require_version("Gst", "1.0")
from gi.repository import Gst

from mp4frag import FragmentSplitter

Gst.init(None)

MAX_W, MAX_H, FPS = 1920, 1080, 30
CLIENT_QUEUE = 40          # fragments (~20 s at 0.5 s each) before a stalled client is dropped


class StreamError(Exception):
    pass


def target_size(w, h, max_w=MAX_W, max_h=MAX_H):
    """Fit (w,h) inside max box, keep aspect, never upscale, even dimensions."""
    if w <= 0 or h <= 0:
        raise ValueError("invalid size")
    scale = min(1.0, max_w / w, max_h / h)
    return max(2, int(w * scale) // 2 * 2), max(2, int(h * scale) // 2 * 2)


def have(factory):
    return Gst.ElementFactory.find(factory) is not None


def build_description(node_id, width, height, audio, audio_source="@DEFAULT_MONITOR@",
                      bitrate=6000):
    for need in ("pipewiresrc", "x264enc", "mp4mux", "h264parse"):
        if not have(need):
            raise StreamError("missing GStreamer element: " + need)
    w, h = target_size(width, height)
    desc = (
        "pipewiresrc path=%d always-copy=true keepalive-time=100 do-timestamp=true ! "
        "queue max-size-buffers=3 leaky=downstream ! videoconvert ! videoscale ! videorate ! "
        "video/x-raw,format=I420,width=%d,height=%d,framerate=%d/1 ! "
        "x264enc tune=zerolatency speed-preset=veryfast bitrate=%d key-int-max=15 bframes=0 "
        "option-string=level=4.1 ! video/x-h264,profile=high ! h264parse ! queue ! mux. "
        % (node_id, w, h, FPS, bitrate))
    mux = ("mp4mux name=mux fragment-duration=500 streamable=true ! "
           "appsink name=sink emit-signals=true sync=false max-buffers=64")
    if audio:
        enc = "fdkaacenc" if have("fdkaacenc") else ("avenc_aac" if have("avenc_aac") else None)
        if enc and have("pulsesrc") and have("aacparse"):
            desc += ("pulsesrc device=%s provide-clock=false do-timestamp=true ! queue ! "
                     "audioconvert ! audioresample ! audio/x-raw,rate=48000,channels=2 ! "
                     "%s bitrate=128000 ! aacparse ! queue ! mux. " % (audio_source, enc))
    return desc + mux


class _Server(socketserver.ThreadingMixIn, http.server.HTTPServer):
    daemon_threads = True
    allow_reuse_address = True


class Streamer:
    def __init__(self, node_id, width, height, bind_ip, allowed_ip, audio=True,
                 on_error=None, log=None):
        self.node_id, self.width, self.height = node_id, width, height
        self.bind_ip, self.allowed_ip = bind_ip, allowed_ip
        self.audio = audio
        self.on_error = on_error
        self.log = log or (lambda *a: None)
        self.token = secrets.token_urlsafe(12)
        self.splitter = FragmentSplitter(self._on_fragment)
        self.clients = set()
        self.lock = threading.Lock()
        self.pipeline = None
        self.httpd = None
        self._stop = threading.Event()
        self.first_client = threading.Event()

    # ---- HTTP
    def url(self):
        return "http://%s:%d/%s/stream.mp4" % (self.bind_ip, self.httpd.server_address[1], self.token)

    def _make_handler(streamer):
        class Handler(http.server.BaseHTTPRequestHandler):
            protocol_version = "HTTP/1.1"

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
                q = queue.Queue(CLIENT_QUEUE)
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
                    init = streamer.splitter.init
                    self._chunk(init)
                    with streamer.lock:
                        streamer.clients.add(q)
                    while not streamer._stop.is_set():
                        try:
                            data = q.get(timeout=1.0)
                        except queue.Empty:
                            continue
                        if data is None:
                            break
                        self._chunk(data)
                except (OSError, ValueError):
                    pass
                finally:
                    with streamer.lock:
                        streamer.clients.discard(q)

            def _chunk(self, data):
                self.wfile.write(b"%x\r\n" % len(data) + data + b"\r\n")
                self.wfile.flush()
        return Handler

    def _on_fragment(self, frag):
        with self.lock:
            for q in list(self.clients):
                try:
                    q.put_nowait(frag)
                except queue.Full:
                    self.clients.discard(q)
                    try:
                        q.get_nowait(); q.put_nowait(None)   # tell the handler to close
                    except (queue.Empty, queue.Full):
                        pass

    # ---- pipeline
    def start(self):
        desc = build_description(self.node_id, self.width, self.height, self.audio)
        self.log("pipeline: " + desc)
        try:
            self.pipeline = Gst.parse_launch(desc)
        except GLib_Error as e:
            raise StreamError("cannot build the pipeline: %s" % e)
        sink = self.pipeline.get_by_name("sink")
        sink.connect("new-sample", self._on_sample)
        self.httpd = _Server((self.bind_ip, 0), self._make_handler())
        threading.Thread(target=self.httpd.serve_forever, daemon=True, name="flyplay-http").start()
        if self.pipeline.set_state(Gst.State.PLAYING) == Gst.StateChangeReturn.FAILURE:
            self.stop()
            raise StreamError("the capture pipeline could not start")
        threading.Thread(target=self._watch_bus, daemon=True, name="flyplay-bus").start()
        # wait until the init segment exists (first frames encoded)
        for _ in range(100):
            if self.splitter.init:
                return self.url()
            if self._stop.wait(0.1):
                break
        self.stop()
        raise StreamError("no video frames received from the screen capture")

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
            for q in self.clients:
                try:
                    q.put_nowait(None)
                except queue.Full:
                    pass
            self.clients.clear()
        if self.pipeline:
            self.pipeline.set_state(Gst.State.NULL)
            self.pipeline = None
        if self.httpd:
            threading.Thread(target=self.httpd.shutdown, daemon=True).start()
            self.httpd.server_close()
            self.httpd = None


from gi.repository import GLib   # noqa: E402
GLib_Error = GLib.Error
