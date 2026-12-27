#!/usr/bin/env python3
"""Image helper: EXIF metadata, orientation, exact crop/rotate/flip results compared with Pillow, render scaling.
Usage: img_helper_test.py <pulsar-files-imgtool> <testdata dir>"""
import json, os, subprocess, sys, tempfile, struct
from PIL import Image, ImageOps

helper, data = sys.argv[1:3]
scratch = tempfile.mkdtemp(prefix="imgtest-")
fails = 0
def check(c, m):
    global fails
    print(("ok:   " if c else "FAIL: ") + m)
    if not c: fails += 1
class H:
    def __init__(s):
        s.p = subprocess.Popen([helper], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, env={"PATH": os.environ["PATH"], "PULSAR_FILES_SCRATCH": scratch})
        s.hello = json.loads(s.p.stdout.readline()); s.n = 0
    def rq(s, **kw):
        s.n += 1; kw["id"] = s.n; s.p.stdin.write(json.dumps(kw) + "\n"); s.p.stdin.flush(); return json.loads(s.p.stdout.readline())
def rgba(path):
    b = open(path, "rb").read(); magic, w, h, _ = struct.unpack("<4sIII", b[:16]); assert magic == b"PFRG"
    return Image.frombytes("RGBA", (w, h), b[16:])

h = H()
check("crop" in h.hello["save_ops"], "hello lists save ops")
r = h.rq(op="open", path=os.path.join(data, "exif.jpg"))
m = r["metadata"]
check(r["ok"] and r["page_sizes"][0] == [600, 800], f"EXIF orientation 6 swaps the displayed size {r['page_sizes']}")
check(m.get("camera") == "PulsarCam PC-1", f"camera {m.get('camera')}")
check(m.get("taken") == "2025:06:01 10:20:30" and m.get("iso") == 400, "date taken and ISO")
check(m.get("aperture") == "f/2.8" and m.get("exposure") == "1/250 s" and m.get("focal_length") == "35 mm", f"exposure data {m.get('aperture')} {m.get('exposure')} {m.get('focal_length')}")
check(abs(m["gps_lat"] - 40.41667) < 1e-4 and abs(m["gps_lon"] + 3.7) < 1e-4, f"GPS {m.get('gps_lat')},{m.get('gps_lon')}")
exp = ImageOps.exif_transpose(Image.open(os.path.join(data, "exif.jpg"))).convert("RGBA")
r = h.rq(op="render", scale=1.0, rotation=0)
img = rgba(r["file"])
from PIL import ImageChops
diff = max(max(p) for p in ImageChops.difference(img.convert("RGB"), exp.convert("RGB")).resize((8, 8)).getdata())
check(img.size == exp.size and diff < 6, f"orientation-corrected pixels match Pillow (max diff {diff})")
r = h.rq(op="render", scale=0.5)
check(r["width"] == 300 and r["height"] == 400, "render at scale 0.5")
r = h.rq(op="render", scale=1.0, rotation=90, flip_h=True)
check(r["width"] == 800 and r["height"] == 600, "view rotation 90")

# Lossless exact crop on a PNG.
h2 = H(); h2.rq(op="open", path=os.path.join(data, "plain.png"))
src = Image.open(os.path.join(data, "plain.png")).convert("RGBA")
r = h2.rq(op="save", format="png", ops=[{"op": "rotate", "degrees": 90}, {"op": "flip_h"}, {"op": "crop", "x": 37, "y": 51, "w": 123, "h": 77}])
out = Image.open(r["file"]).convert("RGBA")
want = src.transpose(Image.ROTATE_270).transpose(Image.FLIP_LEFT_RIGHT).crop((37, 51, 37 + 123, 51 + 77))
check(out.size == (123, 77) and list(out.getdata()) == list(want.getdata()), "rotate+flip+crop result is pixel-exact")
r = h2.rq(op="save", format="jpg", ops=[{"op": "crop", "x": 0, "y": 0, "w": 50, "h": 40}])
j = Image.open(r["file"])
check(j.size == (50, 40) and j.format == "JPEG" and not j.getexif(), "JPEG save has no EXIF (privacy)")
r = h2.rq(op="save", ops=[{"op": "explode"}])
check(not r["ok"], "unknown edit is refused")
bad = os.path.join(scratch, "bad.png"); open(bad, "wb").write(b"\x89PNG\r\n\x1a\nnonsense")
h3 = H(); r = h3.rq(op="open", path=bad)
check(not r["ok"] and r["error"], "damaged image gives an error message")
print("all passed" if not fails else f"{fails} FAILED"); sys.exit(1 if fails else 0)
