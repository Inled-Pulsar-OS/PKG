"""Splits a fragmented-MP4 byte stream into an init segment and media fragments."""
import struct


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
