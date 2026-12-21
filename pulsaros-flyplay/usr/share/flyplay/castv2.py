"""Minimal Google Cast V2 sender (TLS 8009, length-prefixed protobuf CastMessage).

CastMessage (proto2) fields used:
  1 protocol_version (enum, 0), 2 source_id, 3 destination_id, 4 namespace,
  5 payload_type (0 = STRING), 6 payload_utf8, 7 payload_binary
"""
import json
import socket
import ssl
import struct
import threading
import time

NS_CONNECTION = "urn:x-cast:com.google.cast.tp.connection"
NS_HEARTBEAT = "urn:x-cast:com.google.cast.tp.heartbeat"
NS_RECEIVER = "urn:x-cast:com.google.cast.receiver"
NS_MEDIA = "urn:x-cast:com.google.cast.media"
DEFAULT_MEDIA_RECEIVER = "CC1AD845"
PLATFORM = "receiver-0"
SENDER = "sender-flyplay"
MAX_FRAME = 1 << 20


class CastError(Exception):
    pass


# ---- protobuf wire helpers -------------------------------------------------
def _varint(n):
    out = bytearray()
    while True:
        b = n & 0x7F
        n >>= 7
        if n:
            out.append(b | 0x80)
        else:
            out.append(b)
            return bytes(out)


def _read_varint(data, i):
    shift = n = 0
    while True:
        if i >= len(data):
            raise ValueError("truncated varint")
        b = data[i]
        i += 1
        n |= (b & 0x7F) << shift
        if not b & 0x80:
            return n, i
        shift += 7
        if shift > 63:
            raise ValueError("varint too long")


def _ld(field, payload):
    return _varint(field << 3 | 2) + _varint(len(payload)) + payload


def encode_message(source, dest, namespace, payload_text):
    """CastMessage bytes (without the 4-byte frame length)."""
    return (_varint(1 << 3 | 0) + _varint(0)
            + _ld(2, source.encode()) + _ld(3, dest.encode())
            + _ld(4, namespace.encode())
            + _varint(5 << 3 | 0) + _varint(0)
            + _ld(6, payload_text.encode()))


def decode_message(data):
    """Bytes -> dict(source, dest, namespace, payload_type, payload)."""
    msg = {"source": "", "dest": "", "namespace": "", "payload_type": 0, "payload": ""}
    i = 0
    while i < len(data):
        tag, i = _read_varint(data, i)
        field, wt = tag >> 3, tag & 7
        if wt == 0:
            val, i = _read_varint(data, i)
            if field == 5:
                msg["payload_type"] = val
        elif wt == 2:
            ln, i = _read_varint(data, i)
            chunk = data[i:i + ln]
            if len(chunk) != ln:
                raise ValueError("truncated field")
            i += ln
            if field == 2:
                msg["source"] = chunk.decode()
            elif field == 3:
                msg["dest"] = chunk.decode()
            elif field == 4:
                msg["namespace"] = chunk.decode()
            elif field == 6:
                msg["payload"] = chunk.decode()
            elif field == 7:
                msg["payload"] = chunk
        elif wt == 1:
            i += 8
        elif wt == 5:
            i += 4
        else:
            raise ValueError("unsupported wire type %d" % wt)
    return msg


def frame(message_bytes):
    return struct.pack(">I", len(message_bytes)) + message_bytes


class FrameReader:
    """Incremental splitter of the 4-byte length-prefixed stream."""

    def __init__(self):
        self.buf = b""

    def feed(self, data):
        self.buf += data
        out = []
        while len(self.buf) >= 4:
            (n,) = struct.unpack(">I", self.buf[:4])
            if n > MAX_FRAME:
                raise ValueError("frame too large")
            if len(self.buf) < 4 + n:
                break
            out.append(self.buf[4:4 + n])
            self.buf = self.buf[4 + n:]
        return out


# ---- client ------------------------------------------------------------------
class CastClient:
    """One TLS connection to a Chromecast. Thread-based; callbacks run on the reader thread.

    on_message(msg_dict, payload_json) for every message, on_close(reason) once.
    """

    def __init__(self, host, port=8009, on_message=None, on_close=None):
        self.host, self.port = host, port
        self.on_message = on_message
        self.on_close = on_close
        self.sock = None
        self._send_lock = threading.Lock()
        self._req = 0
        self._closed = threading.Event()
        self._last_rx = time.monotonic()
        self.transport_id = None
        self.session_id = None
        self.media_session_id = None

    def connect(self, timeout=8.0):
        ctx = ssl.create_default_context()
        ctx.check_hostname = False
        ctx.verify_mode = ssl.CERT_NONE   # Cast devices use device-specific certificates
        try:
            raw = socket.create_connection((self.host, self.port), timeout=timeout)
            self.sock = ctx.wrap_socket(raw, server_hostname=self.host)
        except (OSError, ssl.SSLError) as e:
            raise CastError("cannot connect to %s:%d: %s" % (self.host, self.port, e))
        try:
            raw.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        except OSError:
            pass
        self.sock.settimeout(1.0)
        self._last_rx = time.monotonic()
        threading.Thread(target=self._reader, daemon=True, name="cast-reader").start()
        threading.Thread(target=self._heartbeat, daemon=True, name="cast-heartbeat").start()
        self.send(NS_CONNECTION, {"type": "CONNECT"}, PLATFORM)

    def local_ip(self):
        return self.sock.getsockname()[0]

    def send(self, namespace, payload, dest=PLATFORM):
        data = frame(encode_message(SENDER, dest, namespace, json.dumps(payload)))
        with self._send_lock:
            if not self.sock:
                raise CastError("not connected")
            try:
                self.sock.sendall(data)
            except (OSError, ssl.SSLError) as e:
                raise CastError("send failed: %s" % e)

    def request(self, namespace, payload, dest=PLATFORM):
        self._req += 1
        self.send(namespace, dict(payload, requestId=self._req), dest)
        return self._req

    def _reader(self):
        fr = FrameReader()
        reason = "closed by device"
        try:
            while not self._closed.is_set():
                try:
                    data = self.sock.recv(65536)
                except (socket.timeout, ssl.SSLWantReadError):
                    if time.monotonic() - self._last_rx > 15:
                        reason = "heartbeat timeout"
                        break
                    continue
                if not data:
                    break
                self._last_rx = time.monotonic()
                for raw in fr.feed(data):
                    try:
                        msg = decode_message(raw)
                        payload = json.loads(msg["payload"]) if msg["payload_type"] == 0 and msg["payload"] else {}
                    except ValueError:
                        continue
                    self._dispatch(msg, payload)
        except (OSError, ssl.SSLError, ValueError, AttributeError) as e:
            reason = str(e)
        self._finish(reason)

    def _dispatch(self, msg, payload):
        t = payload.get("type")
        if msg["namespace"] == NS_HEARTBEAT and t == "PING":
            try:
                self.send(NS_HEARTBEAT, {"type": "PONG"}, msg["source"] or PLATFORM)
            except CastError:
                pass
            return
        if msg["namespace"] == NS_CONNECTION and t == "CLOSE" and msg["source"] == PLATFORM:
            self._finish("connection closed by receiver")
            return
        if msg["namespace"] == NS_RECEIVER and t == "RECEIVER_STATUS":
            apps = payload.get("status", {}).get("applications", [])
            if apps:
                self.transport_id = apps[0].get("transportId")
                self.session_id = apps[0].get("sessionId")
            else:
                self.transport_id = self.session_id = None
        if msg["namespace"] == NS_MEDIA and t == "MEDIA_STATUS":
            for st in payload.get("status", []):
                if "mediaSessionId" in st:
                    self.media_session_id = st["mediaSessionId"]
        if self.on_message:
            self.on_message(msg, payload)

    def _heartbeat(self):
        while not self._closed.wait(5.0):
            try:
                self.send(NS_HEARTBEAT, {"type": "PING"})
            except CastError:
                return

    def _finish(self, reason):
        if self._closed.is_set():
            return
        self._closed.set()
        sock, self.sock = self.sock, None
        if sock:
            try:
                sock.close()
            except OSError:
                pass
        if self.on_close:
            self.on_close(reason)

    def close(self):
        """Close without calling on_close."""
        self.on_close = None
        self._finish("closed")

    def launch(self, app_id=DEFAULT_MEDIA_RECEIVER, timeout=15.0):
        """Launch the app, wait for its transportId and open a virtual connection to it."""
        deadline = time.monotonic() + timeout
        self.transport_id = None
        self.request(NS_RECEIVER, {"type": "LAUNCH", "appId": app_id})
        while time.monotonic() < deadline:
            if self._closed.is_set():
                raise CastError("connection lost while launching the receiver app")
            if self.transport_id:
                self.send(NS_CONNECTION, {"type": "CONNECT"}, self.transport_id)
                return self.transport_id
            time.sleep(0.1)
        raise CastError("receiver app did not start in time")

    def load(self, url, content_type, stream_type="LIVE", extra=None, media_extra=None):
        """LOAD a URL. `extra` adds fields to the request, `media_extra` to the media object."""
        if not self.transport_id:
            raise CastError("no receiver app running")
        media = {"contentId": url, "streamType": stream_type, "contentType": content_type}
        media.update(media_extra or {})
        payload = {"type": "LOAD", "autoplay": True, "media": media}
        payload.update(extra or {})
        self.media_session_id = None
        return self.request(NS_MEDIA, payload, self.transport_id)

    def get_status(self):
        if not self.transport_id:
            raise CastError("no receiver app running")
        return self.request(NS_MEDIA, {"type": "GET_STATUS"}, self.transport_id)

    def media_command(self, kind, **fields):
        """PLAY/PAUSE/SEEK/SET_PLAYBACK_RATE... for the current media session."""
        if not self.transport_id or self.media_session_id is None:
            raise CastError("no media session")
        return self.request(NS_MEDIA, dict(fields, type=kind, mediaSessionId=self.media_session_id),
                            self.transport_id)

    def stop_app(self):
        if self.session_id and self.sock:
            try:
                self.request(NS_RECEIVER, {"type": "STOP", "sessionId": self.session_id})
                time.sleep(0.3)
            except CastError:
                pass
