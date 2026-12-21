"""Minimal mDNS (RFC 6762) client able to find Google Cast devices.

It sends "legacy unicast" queries (source port != 5353) so it never fights
with avahi/systemd-resolved for port 5353; the devices answer unicast to us.
Only what is needed is implemented: PTR / SRV / TXT / A / AAAA parsing and
a PTR+SRV+TXT+A query builder.  No third-party dependency.
"""
import socket
import struct
import time

MDNS_GROUP = "224.0.0.251"
MDNS_PORT = 5353
CAST_SERVICE = "_googlecast._tcp.local"

TYPE_A, TYPE_PTR, TYPE_TXT, TYPE_AAAA, TYPE_SRV = 1, 12, 16, 28, 33


def build_query(name, qtype=TYPE_PTR, unicast=True):
    """DNS query packet for a single question."""
    out = struct.pack(">HHHHHH", 0, 0, 1, 0, 0, 0)
    for label in name.strip(".").split("."):
        raw = label.encode()
        out += bytes([len(raw)]) + raw
    out += b"\x00"
    qclass = 1 | (0x8000 if unicast else 0)
    return out + struct.pack(">HH", qtype, qclass)


def read_name(data, off):
    """Read a (possibly compressed) DNS name. Returns (name, next_offset)."""
    labels = []
    jumped = False
    end = off
    hops = 0
    while True:
        if off >= len(data):
            raise ValueError("truncated name")
        n = data[off]
        if n == 0:
            off += 1
            break
        if n & 0xC0 == 0xC0:
            ptr = ((n & 0x3F) << 8) | data[off + 1]
            if not jumped:
                end = off + 2
            jumped = True
            off = ptr
            hops += 1
            if hops > 32:
                raise ValueError("compression loop")
            continue
        off += 1
        labels.append(data[off:off + n].decode("utf-8", "replace"))
        off += n
    if not jumped:
        end = off
    return ".".join(labels), end


def parse_txt(rdata):
    """TXT rdata -> dict (keys lowercase, values str)."""
    out = {}
    i = 0
    while i < len(rdata):
        n = rdata[i]
        i += 1
        item = rdata[i:i + n]
        i += n
        if not item:
            continue
        k, sep, v = item.partition(b"=")
        out[k.decode("utf-8", "replace").lower()] = v.decode("utf-8", "replace") if sep else ""
    return out


def parse_packet(data):
    """Parse a DNS response into a list of (name, rtype, value)."""
    if len(data) < 12:
        raise ValueError("short packet")
    _id, flags, qd, an, ns, ar = struct.unpack(">HHHHHH", data[:12])
    off = 12
    for _ in range(qd):
        _, off = read_name(data, off)
        off += 4
    records = []
    for _ in range(an + ns + ar):
        name, off = read_name(data, off)
        if off + 10 > len(data):
            raise ValueError("truncated record")
        rtype, _cls, ttl, rdlen = struct.unpack(">HHIH", data[off:off + 10])
        off += 10
        rdata = data[off:off + rdlen]
        if len(rdata) != rdlen:
            raise ValueError("truncated rdata")
        if rtype == TYPE_PTR:
            value = read_name(data, off)[0]
        elif rtype == TYPE_SRV:
            prio, weight, port = struct.unpack(">HHH", rdata[:6])
            value = {"port": port, "target": read_name(data, off + 6)[0]}
        elif rtype == TYPE_TXT:
            value = parse_txt(rdata)
        elif rtype == TYPE_A and rdlen == 4:
            value = socket.inet_ntoa(rdata)
        elif rtype == TYPE_AAAA and rdlen == 16:
            value = socket.inet_ntop(socket.AF_INET6, rdata)
        else:
            value = None
        off += rdlen
        records.append((name, rtype, value, ttl))
    return records


class CastCollector:
    """Accumulates records from many packets and yields complete devices."""

    def __init__(self):
        self.ptr = {}    # instance -> ttl
        self.srv = {}
        self.txt = {}
        self.addr = {}   # hostname -> ipv4
        self.source = {}  # instance -> source ip of the packet

    def feed(self, data, source_ip=None):
        try:
            recs = parse_packet(data)
        except (ValueError, struct.error, IndexError):
            return
        for name, rtype, value, ttl in recs:
            lname = name.lower()
            if rtype == TYPE_PTR and lname == CAST_SERVICE:
                if ttl == 0:          # goodbye packet
                    self.ptr.pop(value, None)
                else:
                    self.ptr[value] = ttl
            elif rtype == TYPE_SRV:
                self.srv[name] = value
                if source_ip:
                    self.source[name] = source_ip
            elif rtype == TYPE_TXT:
                self.txt[name] = value
            elif rtype == TYPE_A:
                self.addr[lname] = value

    def devices(self):
        """Complete devices: dict id -> {id,name,model,host,port}."""
        out = {}
        for inst, ttl in self.ptr.items():
            srv, txt = self.srv.get(inst), self.txt.get(inst)
            if not srv or not txt:
                continue
            host = self.addr.get(srv["target"].lower()) or self.source.get(inst)
            if not host:
                continue
            dev_id = txt.get("id") or inst
            name = txt.get("fn") or inst.split("._googlecast")[0]
            out[dev_id] = {"id": dev_id, "name": name, "model": txt.get("md", ""),
                           "host": host, "port": int(srv["port"]), "ttl": ttl}
        return out


def local_ipv4_interfaces():
    """IPv4 addresses of non-loopback interfaces that are up (via /proc + ip)."""
    import subprocess
    try:
        res = subprocess.run(["ip", "-4", "-o", "addr", "show", "up", "scope", "global"],
                             capture_output=True, text=True, timeout=5)
    except (OSError, subprocess.SubprocessError):
        return []
    addrs = []
    for line in res.stdout.splitlines():
        parts = line.split()
        if "inet" in parts:
            addrs.append(parts[parts.index("inet") + 1].split("/")[0])
    return addrs


class Scanner:
    """Multicast listener/querier on UDP 5353 (shared with avahi via SO_REUSEPORT).

    Chromecasts on Wi-Fi often ignore legacy-unicast queries, so we join the
    group on every interface, send ordinary multicast queries and listen.
    """

    def __init__(self, interfaces=None):
        self.collector = CastCollector()
        self.interfaces = interfaces if interfaces is not None else local_ipv4_interfaces()
        self.sock = None
        self._open()

    def _open(self):
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        if hasattr(socket, "SO_REUSEPORT"):
            s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEPORT, 1)
        s.bind(("", MDNS_PORT))
        joined = 0
        for ip in self.interfaces:
            try:
                s.setsockopt(socket.IPPROTO_IP, socket.IP_ADD_MEMBERSHIP,
                             socket.inet_aton(MDNS_GROUP) + socket.inet_aton(ip))
                joined += 1
            except OSError:
                pass
        s.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_TTL, 255)
        s.setblocking(False)
        self.sock = s
        self.joined = joined

    def fileno(self):
        return self.sock.fileno()

    def query(self):
        pkt = build_query(CAST_SERVICE, TYPE_PTR, unicast=False)
        for ip in self.interfaces:
            try:
                self.sock.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_IF, socket.inet_aton(ip))
                self.sock.sendto(pkt, (MDNS_GROUP, MDNS_PORT))
            except OSError:
                pass

    def read_pending(self):
        """Drain the socket, feeding the collector. Returns packets read."""
        n = 0
        while True:
            try:
                data, addr = self.sock.recvfrom(9000)
            except (BlockingIOError, InterruptedError):
                return n
            except OSError:
                return n
            n += 1
            if addr[0] in self.interfaces:
                continue  # our own query
            self.collector.feed(data, addr[0])

    def close(self):
        if self.sock:
            self.sock.close()
            self.sock = None


def scan(timeout=8.0, interfaces=None):
    """Blocking helper: query every 2 s for `timeout` seconds."""
    import select
    sc = Scanner(interfaces)
    end = time.monotonic() + timeout
    nxt = 0.0
    try:
        while time.monotonic() < end:
            if time.monotonic() >= nxt:
                sc.query()
                nxt = time.monotonic() + 2.0
            select.select([sc], [], [], 0.3)
            sc.read_pending()
    finally:
        sc.close()
    return sc.collector
