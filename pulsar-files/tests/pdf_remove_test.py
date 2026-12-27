#!/usr/bin/env python3
"""Removing highlights in the PDF helper: the annotations already in a file (made by other readers or by an earlier
save) are listed, a view without them renders, and a save drops them for real while the rest of the PDF stays as it
was (text, pixels, links, page count). Re-read with qpdf, pdftotext and pdftoppm, the way another reader would.
Usage: pdf_remove_test.py <pulsar-files-pdftool> <testdata dir>"""
import json, os, subprocess, sys, tempfile
import cairo
from PIL import Image, ImageChops

helper, data = sys.argv[1:3]
scratch = tempfile.mkdtemp(prefix="pdfrm-")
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
    root = os.path.join(scratch, "x%d" % page)
    subprocess.run(["pdftoppm", "-f", str(page), "-l", str(page), "-r", str(dpi), "-png", "-singlefile", pdf, root], check=True)
    return Image.open(root + ".png").convert("RGB")

def text(pdf): return subprocess.run(["pdftotext", pdf, "-"], capture_output=True, text=True).stdout
def qjson(pdf): return subprocess.run(["qpdf", "--json=2", pdf], capture_output=True, text=True).stdout
def count(pdf, sub):
    j = json.loads(qjson(pdf))
    return sum(1 for k, v in j["qpdf"][1].items() if isinstance(v, dict) and json.dumps(v.get("value", "")).find('"/Subtype": "/%s"' % sub) >= 0 and '"/Type": "/Annot"' in json.dumps(v.get("value", "")))
def same(a, b): return ImageChops.difference(a, b).getbbox() is None

# A document like another reader would hand us: text, a link annotation and three highlights.
base = os.path.join(scratch, "base.pdf")
s = cairo.PDFSurface(base, 595, 842)
c = cairo.Context(s)
for lines in (["Pulsar Files viewer test", "The quick brown fox jumps over the lazy dog.", "Highlight this sentence please."],
              ["Second page of the document", "Invoice number 20481 total 1234.56 euros"]):
    c.set_source_rgb(1, 1, 1); c.paint(); c.set_source_rgb(0, 0, 0)
    c.select_font_face("DejaVu Sans"); c.set_font_size(22)
    y = 120
    for l in lines:
        c.move_to(60, y); c.show_text(l); y += 40
    if lines[0].startswith("Pulsar"):
        c.tag_begin(cairo.TAG_LINK, "rect=[60 700 200 20] uri='https://example.org/'"); c.move_to(60, 720); c.show_text("a link"); c.tag_end(cairo.TAG_LINK)
    c.show_page()
s.finish()

h = Helper()
check("remove_highlight" in h.hello["save_ops"], "hello announces remove_highlight")
h.rq(op="open", path=base)
w0 = h.rq(op="text", page=0)["words"]; w1 = h.rq(op="text", page=1)["words"]
def line_rects(words, n): return [[w["x"], w["y"], w["w"], w["h"]] for w in words if w["line"] == n]
r = h.rq(op="save", ops=[
    {"op": "highlight", "page": 0, "rects": line_rects(w0, 0), "color": "#ffeb3b", "text": "first"},
    {"op": "highlight", "page": 0, "rects": line_rects(w0, 2), "color": "#69f0ae", "text": "third"},
    {"op": "highlight", "page": 1, "rects": line_rects(w1, 1), "color": "#ff80ab", "text": "invoice"}])
hl = os.path.join(scratch, "hl.pdf"); os.replace(r["file"], hl)
check(count(hl, "Highlight") == 3 and count(hl, "Link") == 1, "fixture: three highlights and one link")
if os.environ.get("PDF_REMOVE_KEEP"):  # the viewer flow test reuses this document
    import shutil; shutil.copy(hl, os.environ["PDF_REMOVE_KEEP"])
h.close()

# Listing what is in the file.
h = Helper(); h.rq(op="open", path=hl)
r = h.rq(op="annots")
pages = {p["page"]: p["items"] for p in r["pages"]}
check(r["ok"] and sorted(pages) == [0, 1] and len(pages[0]) == 2 and len(pages[1]) == 1, "annots: 2 highlights on page 1, 1 on page 2")
first = pages[0][0]
want = line_rects(w0, 0)
check(first["color"] == "#ffeb3b" and first["text"] == "first", f"annots: colour and note ({first['color']}, {first['text']})")
check(len(first["rects"]) == len(want) and all(all(abs(x - y) < 0.01 for x, y in zip(g, w)) for g, w in zip(first["rects"], want)), "annots: one box per word, where the text is")
check(pages[0][0]["index"] != pages[0][1]["index"], "annots: every highlight has its own index")
r = h.rq(op="annots", page=1)
check(len(r["pages"]) == 1 and r["pages"][0]["page"] == 1, "annots: one page on request")

# The view without a removed highlight (what the user sees before saving).
def probe(img, rect):
    W, H = img.size
    x = int((rect[0] + rect[2] / 2) * W); y = int((rect[1] + rect[3] * 0.1) * H)
    return img.getpixel((x, y))
yel = lambda px: px[0] > 200 and px[1] > 200 and px[2] < 140
fresh = h.rq(op="render", page=0, scale=1.0, format="png"); img = Image.open(fresh["file"]).convert("RGB")
check(yel(probe(img, first["rects"][0])), "before removing: poppler draws the yellow highlight")
r = h.rq(op="apply", ops=[{"op": "remove_highlight", "page": 0, "index": first["index"]}]); check(r["ok"], "apply: removal accepted")
img = Image.open(h.rq(op="render", page=0, scale=1.0, format="png")["file"]).convert("RGB")
check(not yel(probe(img, first["rects"][0])), "after removing: the view has no highlight there")
second = pages[0][1]
check(probe(img, second["rects"][0])[0] < 200, "the other highlight (green) is still drawn")
r = h.rq(op="apply", ops=[])
img = Image.open(h.rq(op="render", page=0, scale=1.0, format="png")["file"]).convert("RGB")
check(yel(probe(img, first["rects"][0])), "undo: apply with an empty list brings it back")
h.close()

# Saving: remove one, then everything.
h = Helper(); h.rq(op="open", path=hl)
r = h.rq(op="save", ops=[{"op": "remove_highlight", "page": 0, "index": first["index"]}]); one = r["file"]
os.replace(one, os.path.join(scratch, "one.pdf")); one = os.path.join(scratch, "one.pdf")
check(count(one, "Highlight") == 2 and count(one, "Link") == 1, "save: one highlight gone, two stay, link stays")
check(subprocess.run(["qpdf", "--check", one], capture_output=True).returncode == 0, "qpdf --check passes after removing one")
r = h.rq(op="save", ops=[{"op": "remove_highlight", "page": 0, "index": i["index"]} for i in pages[0]] + [{"op": "remove_highlight", "page": 1, "index": pages[1][0]["index"]}])
gone = os.path.join(scratch, "gone.pdf"); os.replace(r["file"], gone)
check(count(gone, "Highlight") == 0, "save: no /Highlight annotation is left in the file")
check(count(gone, "Link") == 1, "save: the link annotation is untouched")
check(subprocess.run(["qpdf", "--check", gone], capture_output=True).returncode == 0, "qpdf --check passes")
check(text(gone) == text(base), "pdftotext: the text is identical to the original")
check(all(same(render(gone, p), render(base, p)) for p in (1, 2)), "pdftoppm: every page is pixel-identical to the original without highlights")
check(not same(render(hl, 1), render(gone, 1)), "(sanity) the highlighted file does render differently")
npg = lambda f: subprocess.run(["qpdf", "--show-npages", f], capture_output=True, text=True).stdout.strip()
check(npg(gone) == npg(base) == "2", "page count unchanged")
# remove_all_highlights: one page, then the whole document.
r = h.rq(op="save", ops=[{"op": "remove_all_highlights", "page": 0}]); p0 = os.path.join(scratch, "p0.pdf"); os.replace(r["file"], p0)
check(count(p0, "Highlight") == 1, "remove_all_highlights on page 1 leaves the one on page 2")
r = h.rq(op="save", ops=[{"op": "remove_all_highlights"}]); allp = os.path.join(scratch, "all.pdf"); os.replace(r["file"], allp)
check(count(allp, "Highlight") == 0 and count(allp, "Link") == 1, "remove_all_highlights on the document leaves none (and the link)")
# A stale index never removes something that is not a highlight.
r = h.rq(op="save", ops=[{"op": "remove_highlight", "page": 0, "index": k} for k in range(0, 12)]); stale = os.path.join(scratch, "stale.pdf"); os.replace(r["file"], stale)
check(count(stale, "Link") == 1 and count(stale, "Highlight") == 1, "indexes of other annotation kinds are ignored; only highlights go")
# Removing and adding in one save: the new highlight survives; saving twice does not duplicate.
ops = [{"op": "remove_highlight", "page": 1, "index": pages[1][0]["index"]},
       {"op": "highlight", "page": 1, "rects": [[0.1, 0.1, 0.3, 0.03]], "color": "#40c4ff", "text": "new"}]
r = h.rq(op="save", ops=ops); a = os.path.join(scratch, "a.pdf"); os.replace(r["file"], a)
r = h.rq(op="save", ops=ops); b = os.path.join(scratch, "b.pdf"); os.replace(r["file"], b)
check(count(a, "Highlight") == 3 and count(b, "Highlight") == 3, "remove + add in one save keeps the count, and a second save does not duplicate")
h.close()

# The file written by the removal opens again and lists nothing.
h = Helper(); h.rq(op="open", path=gone)
check(h.rq(op="annots")["pages"] == [], "reopened: no highlights are listed")
h.close()

# A page with its own /Rotate: the boxes come back in the displayed space, where the text layer is.
for deg in (90, 270):
    rot = os.path.join(scratch, "rot%d.pdf" % deg)
    subprocess.run(["qpdf", "--rotate=+%d:1" % deg, base, rot], check=True)
    h = Helper(); h.rq(op="open", path=rot)
    rw = [w for w in h.rq(op="text", page=0)["words"] if w["t"] == "sentence"][0]
    r = h.rq(op="save", ops=[{"op": "highlight", "page": 0, "rects": [[rw["x"], rw["y"], rw["w"], rw["h"]]], "color": "#ff4081"}])
    rh = os.path.join(scratch, "rh%d.pdf" % deg); os.replace(r["file"], rh)
    h.close(); h = Helper(); h.rq(op="open", path=rh)
    got = h.rq(op="annots")["pages"][0]["items"][0]["rects"][0]
    check(all(abs(a - b) < 0.01 for a, b in zip(got, [rw["x"], rw["y"], rw["w"], rw["h"]])), f"/Rotate {deg}: annots box matches the word ({[round(v, 3) for v in got]})")
    h.close()
print("all passed" if not fails else f"{fails} FAILED")
sys.exit(1 if fails else 0)
