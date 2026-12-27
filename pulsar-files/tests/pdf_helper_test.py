#!/usr/bin/env python3
"""PDF helper end to end: protocol, render, text boxes, saved highlights re-read by other tools (qpdf, pdftoppm,
pdftotext), highlight placement on a page that has its own /Rotate, rotation save, scanned detection, password errors.
Usage: pdf_helper_test.py <pulsar-files-pdftool> <testdata dir>"""
import json, os, subprocess, sys, tempfile
from PIL import Image, ImageChops

helper, data = sys.argv[1:3]
scratch = tempfile.mkdtemp(prefix="pdftest-")
fails = 0
def check(cond, msg):
    global fails
    print(("ok:   " if cond else "FAIL: ") + msg)
    if not cond: fails += 1

class Helper:
    def __init__(self):
        env = {"PATH": os.environ["PATH"], "PULSAR_FILES_SCRATCH": scratch, "LANG": "C.UTF-8"}
        self.p = subprocess.Popen([helper], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, env=env)
        self.hello = json.loads(self.p.stdout.readline()); self.n = 0
    def rq(self, **kw):
        self.n += 1; kw["id"] = self.n
        self.p.stdin.write(json.dumps(kw) + "\n"); self.p.stdin.flush()
        r = json.loads(self.p.stdout.readline()); assert r["id"] == self.n; return r
    def close(self):
        self.rq(op="close"); self.p.wait()

def render(pdf, page=1, dpi=72):
    root = os.path.join(scratch, "x")
    subprocess.run(["pdftoppm", "-f", str(page), "-l", str(page), "-r", str(dpi), "-png", "-singlefile", pdf, root], check=True)
    return Image.open(root + ".png").convert("RGB")

h = Helper()
check(h.hello["hello"] == 1 and "edit" in h.hello["capabilities"], "hello announces capabilities")
r = h.rq(op="open", path=os.path.join(data, "text3.pdf"))
check(r["ok"] and r["pages"] == 3 and r["has_text"], "open: 3 pages, has text")
r = h.rq(op="text", page=0)
words = r["words"]
check(any(w["t"] == "sentence" for w in words), "text layer has the word 'sentence'")
line2 = [w for w in words if w["line"] == 2]
check(" ".join(w["t"] for w in line2) == "Highlight this sentence please.", "third line words in order")
rects = [[w["x"], w["y"], w["w"], w["h"]] for w in line2]
r = h.rq(op="save", ops=[{"op": "highlight", "page": 0, "rects": rects, "color": "#ffeb3b", "text": "Highlight this sentence please."}])
check(r["ok"], "save highlight")
saved = r["file"]
j = json.loads(subprocess.run(["qpdf", "--json=2", "--json-key=pages", "--json-key=qpdf", saved], capture_output=True, text=True).stdout)
objs = json.dumps(j)
check('/Subtype": "/Highlight"' in objs or '"/Subtype": "/Highlight"' in objs or "/Highlight" in objs, "qpdf finds a /Highlight annotation")
check("/QuadPoints" in objs, "annotation has /QuadPoints")
check(subprocess.run(["qpdf", "--check", saved], capture_output=True).returncode == 0, "qpdf --check passes")
txt = subprocess.run(["pdftotext", saved, "-"], capture_output=True, text=True).stdout
check("Highlight this sentence please." in txt, "pdftotext still reads the text")
a = render(os.path.join(data, "text3.pdf")); b = render(saved)
bb = ImageChops.difference(a, b).getbbox()
check(bb is not None and 55 <= bb[0] <= 70 and 170 <= bb[1] and bb[3] <= 215, f"poppler draws the highlight over line 3 ({bb})")
if bb:
    px = b.getpixel(((bb[0] + bb[2]) // 2, bb[1] + 4))
    check(px[0] > 200 and px[1] > 200 and px[2] < 150, f"highlight is yellow {px}")
h.close()

# A page that has its own /Rotate 90: highlight must land on the same word as the text layer says.
rot = os.path.join(scratch, "rot.pdf")
subprocess.run(["qpdf", "--rotate=+90:1", os.path.join(data, "text3.pdf"), rot], check=True)
h = Helper()
r = h.rq(op="open", path=rot)
check(r["page_sizes"][0] == [842, 595], "rotated page reports displayed size 842x595")
words = h.rq(op="text", page=0)["words"]
fox = [w for w in words if w["t"] == "sentence"][0]
r = h.rq(op="save", ops=[{"op": "highlight", "page": 0, "rects": [[fox["x"], fox["y"], fox["w"], fox["h"]]], "color": "#ff4081"}])
saved = r["file"]
a = render(rot); b = render(saved)
bb = ImageChops.difference(a, b).getbbox()
W, H = a.size
fx0, fy0, fx1, fy1 = fox["x"] * W, fox["y"] * H, (fox["x"] + fox["w"]) * W, (fox["y"] + fox["h"]) * H
check(bb is not None and abs(bb[0] - fx0) < 4 and abs(bb[1] - fy0) < 4 and abs(bb[2] - fx1) < 4 and abs(bb[3] - fy1) < 4,
      f"highlight on a /Rotate 90 page covers the word ({bb} vs {(round(fx0), round(fy0), round(fx1), round(fy1))})")
h.close()

# Saving a rotation.
h = Helper(); h.rq(op="open", path=os.path.join(data, "text3.pdf"))
r = h.rq(op="save", ops=[{"op": "rotate", "page": 1, "degrees": 90}])
info = subprocess.run(["pdfinfo", "-f", "1", "-l", "3", r["file"]], capture_output=True, text=True).stdout
import re
rots = dict(re.findall(r"Page\s+(\d+) rot:\s+(\d+)", info))
check(rots.get("2") == "90", "rotation saved on page 2")
check(rots.get("1") == "0" and rots.get("3") == "0", "other pages not rotated")
h.close()

# Scanned PDF has no text layer.
h = Helper()
r = h.rq(op="open", path=os.path.join(data, "scanned.pdf"))
check(r["ok"] and r["has_text"] is False, "scanned PDF reports has_text = false")
rr = h.rq(op="render", page=0, scale=2.0, format="png")
check(rr["ok"] and os.path.getsize(rr["file"]) > 1000, "scanned page renders (png for OCR)")
h.close()

# Errors are sentences, not crashes.
h = Helper()
bad = os.path.join(scratch, "bad.pdf"); open(bad, "wb").write(b"%PDF-1.4\nthis is not a pdf")
r = h.rq(op="open", path=bad)
check(not r["ok"] and r["error"], f"damaged PDF gives an error message ({r.get('error')})")
r = h.rq(op="render", page=0, scale=1)
check(not r["ok"], "requests without a document fail cleanly")
enc = os.path.join(scratch, "enc.pdf")
subprocess.run(["qpdf", "--encrypt", "secret", "owner", "256", "--", os.path.join(data, "text3.pdf"), enc], check=True)
r = h.rq(op="open", path=enc)
check(not r["ok"] and r["needs_password"], "encrypted PDF asks for a password")
r = h.rq(op="open", path=enc, password="secret")
check(r["ok"] and r["pages"] == 3, "password opens it")
h.close()
print("all passed" if not fails else f"{fails} FAILED")
sys.exit(1 if fails else 0)
