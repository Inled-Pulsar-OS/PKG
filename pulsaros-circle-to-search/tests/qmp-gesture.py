#!/usr/bin/env python3
"""QMP reproducer for Draw to Search / Shake to find (run on the HOST against a QEMU VM, never
against the real session). Regression it covers: the gesture used to work only on the empty
desktop, because over a client window the shell stage gets no motion events.

Recipe: boot an installed Pulsar OS VM (-display none, QMP socket, usb-tablet), open an app
(gnome-text-editor) in the guest, then
    qmp-gesture.py VM.qmp circle 640 420 100 2.2 125 0.9   # over the window: must open the overlay
    qmp-gesture.py VM.qmp circle 140 500 100 2.2 125 0.9   # empty desktop: same
    qmp-gesture.py VM.qmp shake  640 420 150 1.5 125       # cursor must grow, nothing opens
and watch the guest (`journalctl --user`, screendump). Note: QEMU's tablet delivers about
20 events/s to the guest, far below a real mouse (125 Hz); that is enough to see the effect.

usage: gesture.py QMP_SOCK circle|shake CX CY [R=120] [LAPS=2] [HZ=125] [SECS_PER_LAP=0.9] [W=1280 H=800]
Injects absolute pointer samples through QMP input-send-event at a mouse-like cadence."""
import socket, json, sys, time, math
sock, kind, cx, cy = sys.argv[1], sys.argv[2], float(sys.argv[3]), float(sys.argv[4])
a = sys.argv[5:]
R = float(a[0]) if len(a) > 0 else 120
LAPS = float(a[1]) if len(a) > 1 else 2
HZ = float(a[2]) if len(a) > 2 else 125
SPL = float(a[3]) if len(a) > 3 else 0.9
W = float(a[4]) if len(a) > 4 else 1280
H = float(a[5]) if len(a) > 5 else 800
s = socket.socket(socket.AF_UNIX); s.connect(sock); f = s.makefile('rw'); f.readline()
def cmd(c, **k):
    f.write(json.dumps({'execute': c, 'arguments': k}) + '\n'); f.flush()
    while True:
        l = json.loads(f.readline())
        if 'return' in l or 'error' in l: return l
cmd('qmp_capabilities')
def move(x, y):
    cmd('input-send-event', events=[{'type': 'abs', 'data': {'axis': 'x', 'value': int(max(0, min(W - 1, x)) * 32767 / W)}},
                                    {'type': 'abs', 'data': {'axis': 'y', 'value': int(max(0, min(H - 1, y)) * 32767 / H)}}])
def pos(t):
    if kind == 'circle':
        ang = 2 * math.pi * t / SPL
        return cx + R * math.cos(ang), cy + R * math.sin(ang)
    # shake: side to side, amplitude R, 6 Hz
    return cx + R * math.sin(2 * math.pi * 6 * t), cy
dur = (LAPS * SPL) if kind == 'circle' else SPL * LAPS
move(*pos(0)); time.sleep(0.3)
t0 = time.monotonic(); n = 0
while True:
    t = time.monotonic() - t0
    if t > dur: break
    move(*pos(t)); n += 1
    nxt = t0 + (n + 1) / HZ
    d = nxt - time.monotonic()
    if d > 0: time.sleep(d)
print('sent', n, 'samples in %.2fs' % (time.monotonic() - t0))
