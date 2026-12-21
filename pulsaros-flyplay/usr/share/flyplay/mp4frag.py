"""Splits a fragmented-MP4 byte stream into an init segment and media fragments."""
import struct


def _boxes(buf, start, end):
    while start + 8 <= end:
        size, typ = struct.unpack(">I4s", buf[start:start + 8])
        if size < 8 or start + size > end:
            return
        yield typ, start + 8, start + size
        start += size


def video_track_id(init):
    """Track id of the first video track in an init segment (ftyp+moov), or None."""
    for typ, a, b in _boxes(init, 0, len(init)):
        if typ != b"moov":
            continue
        for t2, a2, b2 in _boxes(init, a, b):
            if t2 != b"trak":
                continue
            tid = handler = None
            for t3, a3, b3 in _boxes(init, a2, b2):
                if t3 == b"tkhd":
                    off = 20 if init[a3] == 1 else 12
                    tid = struct.unpack(">I", init[a3 + off:a3 + off + 4])[0]
                elif t3 == b"mdia":
                    for t4, a4, b4 in _boxes(init, a3, b3):
                        if t4 == b"hdlr":
                            handler = bytes(init[a4 + 8:a4 + 12])
            if handler == b"vide":
                return tid
    return None


def starts_with_keyframe(frag, track_id=1):
    """Whether `frag` starts a decodable video run: True/False for the first sample of `track_id`
    in the first moof of `frag` (sync sample or not), None when that moof carries no such track
    (mp4mux puts audio and video in separate moofs). Unknown layouts count as a keyframe."""
    for typ, a, b in _boxes(frag, 0, len(frag)):
        if typ != b"moof":
            continue
        for t2, a2, b2 in _boxes(frag, a, b):
            if t2 != b"traf":
                continue
            tid = default_flags = first = None
            for t3, a3, b3 in _boxes(frag, a2, b2):
                if t3 == b"tfhd":
                    flags = struct.unpack(">I", frag[a3:a3 + 4])[0] & 0xFFFFFF
                    tid = struct.unpack(">I", frag[a3 + 4:a3 + 8])[0]
                    p = a3 + 8
                    for bit, size in ((0x1, 8), (0x2, 4), (0x8, 4), (0x10, 4)):
                        if flags & bit:
                            p += size
                    if flags & 0x20:
                        default_flags = struct.unpack(">I", frag[p:p + 4])[0]
                elif t3 == b"trun" and first is None:
                    flags = struct.unpack(">I", frag[a3:a3 + 4])[0] & 0xFFFFFF
                    p = a3 + 8
                    if flags & 0x1:
                        p += 4
                    if flags & 0x4:
                        first = struct.unpack(">I", frag[p:p + 4])[0]
                    elif flags & 0x400:
                        for bit in (0x100, 0x200):
                            if flags & bit:
                                p += 4
                        first = struct.unpack(">I", frag[p:p + 4])[0]
            if tid == track_id:
                if first is None:
                    first = default_flags
                if first is None:
                    return True
                return not first & 0x10000          # sample_is_non_sync_sample
        return None
    return True


class FragmentSplitter:
    """Feed arbitrary byte chunks; collects top-level ISO BMFF boxes.

    `init` is ftyp+moov (bytes, once available). Each completed fragment
    (moof + mdat) is passed to on_fragment(bytes).
    """

    def __init__(self, on_fragment=None):
        self.buf = bytearray()
        self.init = b""
        self._init_parts = []
        self._frag = bytearray()
        self.on_fragment = on_fragment

    def feed(self, data):
        self.buf += data
        while len(self.buf) >= 8:
            size, typ = struct.unpack(">I4s", self.buf[:8])
            if size == 1:
                if len(self.buf) < 16:
                    return
                size = struct.unpack(">Q", self.buf[8:16])[0]
            if size < 8:
                raise ValueError("invalid box size %d" % size)
            if len(self.buf) < size:
                return
            box = bytes(self.buf[:size])
            del self.buf[:size]
            self._box(typ, box)

    def _box(self, typ, box):
        if typ in (b"ftyp", b"moov") and not self.init:
            self._init_parts.append(box)
            if typ == b"moov":
                self.init = b"".join(self._init_parts)
        elif typ in (b"moof", b"styp", b"sidx", b"prft"):
            self._frag += box
        elif typ == b"mdat":
            self._frag += box
            frag, self._frag = bytes(self._frag), bytearray()
            if self.on_fragment and self.init:
                self.on_fragment(frag)
        # other boxes (free, mfra...) are dropped
