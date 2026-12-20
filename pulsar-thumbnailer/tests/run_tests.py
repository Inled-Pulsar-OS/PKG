#!/usr/bin/env python3
"""Functional + robustness tests for pulsar-thumbnailer. Usage: run_tests.py BIN WORKDIR TESTSDIR"""
import concurrent.futures, os, resource, shutil, signal, stat, struct, subprocess, sys, tempfile, time, zlib

BIN, WORK, HERE = sys.argv[1], sys.argv[2], sys.argv[3]
S = os.path.join(WORK, "samples"); O = os.path.join(WORK, "out")
os.makedirs(O, exist_ok=True)
failures, passed, timings = [], 0, {}

ENV = dict(os.environ, PULSAR_THUMBNAILER_NO_SOFFICE="1", HOME=os.path.join(WORK, "home"))
os.makedirs(ENV["HOME"], exist_ok=True)

def check(cond, msg):
    global passed
    if cond: passed += 1
    else:
        failures.append(msg); print("  FAIL:", msg)

def run(args, env=None, timeout=40):
    t = time.time()
    p = subprocess.Popen(args, stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=env or ENV, text=True, cwd=WORK)
    try:
        out, err = p.communicate(timeout=timeout)
    except subprocess.TimeoutExpired:
        p.kill(); out, err = p.communicate(); return -999, out, err, time.time() - t
    return p.returncode, out, err, time.time() - t

def png_info(path):
    d = open(path, "rb").read()
    if d[:8] != b"\x89PNG\r\n\x1a\n": return None
    w, h, bd, ct = struct.unpack(">IIBB", d[16:26])
    return w, h, bd, ct

def stats(path):
    """(stddev 0..1, non-white ratio 0..1)"""
    sd = float(subprocess.run(["magick", path, "-alpha", "off", "-colorspace", "Gray", "-format", "%[fx:standard_deviation]", "info:"], capture_output=True, text=True).stdout or 0)
    nw = float(subprocess.run(["magick", path, "-alpha", "off", "-fuzz", "4%", "-fill", "black", "+opaque", "white", "-colorspace", "Gray", "-format", "%[fx:1-mean]", "info:"], capture_output=True, text=True).stdout or 0)
    return sd, nw

# ------------------------------------------------------------------ samples
print("generating samples ...")
r = subprocess.run([sys.executable, "-I", os.path.join(HERE, "gen_samples.py"), S], capture_output=True, text=True)
check(r.returncode == 0, "sample generation failed: " + r.stderr[-300:])
print(r.stderr.strip()[-400:] if r.stderr.strip() else "")

# name, kind, size
IMG = ["photo.jpg", "rotated.jpg", "alpha.png", "anim.gif", "img.bmp", "img.webp", "img.tiff", "img.ico", "vec.svg", "vec.svgz", "img.heic", "img.avif", "img.jxl",
       "img.psd", "img.exr", "img.hdr", "img.xcf", "img.tga", "img.pnm", "img.jp2", "truncated.jpg"]
VID = ["clip.mp4", "clip.mkv", "clip.webm", "clip.avi", "clip.mov", "clip.flv", "clip.wmv", "clip.mpg", "clip.ts", "clip.m2ts", "clip.3gp", "clip.ogv",
       "rot90.mp4", "anamorphic.mp4", "blackintro.mp4", "short.mp4", "noext_video"]
AUD = [f"{p}.{e}" for p in ("tagged", "plain") for e in ("mp3", "m4a", "flac", "ogg", "opus", "wav", "wma", "aiff", "ac3", "mka", "amr", "caf")] + \
      ["tagged.aac", "alac.m4a", "cjk.mp3", "long.mp3", "noext_audio"]
COV = ["cover.mp3", "cover.m4a", "cover.flac", "cover.ogg", "cover.opus"]
PAGE = ["doc.pdf", "damaged.pdf", "truncated.pdf", "report.docx", "report.dotx", "legacy.doc", "legacy.dot", "letter.rtf", "minutes.odt", "minutes.ott",
        "sheet.xlsx", "data.csv", "deck.pptx", "script.py"]
LOCK = ["locked.pdf", "encrypted.doc", "encrypted_pkg.docx"]
THUMB = ["withthumb.docx", "withthumb.odt", "deck.pages"]
BLANKOK = ["hugepage.pdf", "empty.docx"]   # legitimately (almost) blank pages

def generate(name, size=256):
    out = os.path.join(O, f"{name}.{size}.png")
    if os.path.exists(out): os.unlink(out)
    rc, so, se, dt = run([BIN, "-s", str(size), os.path.join(S, name), out])
    timings[name] = dt
    return rc, out, se, dt

def verify(name, size, need_var=True, page=False):
    rc, out, se, dt = generate(name, size)
    if not check(rc == 0, f"{name}: exit {rc} ({se.strip()[:120]})"): return
    info = png_info(out)
    if not check(info is not None, f"{name}: not a PNG"): return
    w, h, bd, ct = info
    check(ct == 6 and bd == 8, f"{name}: PNG is not 8-bit RGBA (ct={ct})")
    check(max(w, h) <= size, f"{name}: {w}x{h} exceeds {size}")
    check(max(w, h) >= min(size, 32) or name in ("anim.gif", "vec.svg", "vec.svgz"), f"{name}: suspiciously small {w}x{h}")
    check(dt < 15, f"{name}: took {dt:.1f}s")
    sd, nw = stats(out)
    if page: check(nw > 0.002, f"{name}: page is blank (non-white ratio {nw:.4f})")
    if need_var: check(sd > 0.01, f"{name}: uniform image (stddev {sd:.4f})")

print("images ...");  [verify(n, 256) for n in IMG]
print("video ...");   [verify(n, 256) for n in VID]
print("audio ...");   [verify(n, 256) for n in AUD + COV]
print("pages ...");   [verify(n, 256, page=True) for n in PAGE]
print("locked ...");  [verify(n, 256, page=True) for n in LOCK]
print("embedded thumbnails ..."); [verify(n, 256) for n in THUMB]
print("blank-ok pages ..."); [verify(n, 256, need_var=False) for n in BLANKOK]
print("sizes ..."); [verify(n, s, page=(n.endswith(("docx", "pdf")))) for n in ("report.docx", "legacy.doc", "doc.pdf", "clip.mp4", "tagged.mp3", "photo.jpg") for s in (128, 512)]

# embedded covers must be the cover, generated ones must not
def top_color(name):
    return subprocess.run(["magick", os.path.join(O, f"{name}.256.png"), "-format", "%[pixel:p{10,10}]", "info:"], capture_output=True, text=True).stdout
import re
def is_cover_blue(n):
    m = re.findall(r"\d+", top_color(n)); return len(m) >= 3 and int(m[0]) < 25 and int(m[2]) > 230
for n in COV: check(is_cover_blue(n), f"{n}: embedded cover not used ({top_color(n)})")

# orientation: rotated.jpg (EXIF 6) must be portrait; rot90.mp4 portrait; anamorphic wider
def dims(n): i = png_info(os.path.join(O, f"{n}.256.png")); return i[0], i[1]
check(dims("rotated.jpg")[1] > dims("rotated.jpg")[0], "EXIF orientation not applied")
check(dims("rot90.mp4")[1] > dims("rot90.mp4")[0], "video rotation metadata not applied")
w, h = dims("anamorphic.mp4"); check(w / h > 3, f"sample aspect ratio not applied ({w}x{h})")
w, h = dims("report.docx"); check(abs(w / h - 612 / 792) < 0.02, "docx page aspect should be US-Letter as declared")
w, h = dims("minutes.odt"); check(abs(w / h - 210 / 297) < 0.02, "odt page aspect should be A4")
w, h = dims("doc.pdf"); check(abs(w / h - 595 / 842) < 0.03, "pdf aspect")
# generated audio covers are deterministic and differ per tag set
a = subprocess.run(["magick", os.path.join(O, "tagged.mp3.256.png"), "-format", "%#", "info:"], capture_output=True, text=True).stdout
generate("tagged.mp3"); b = subprocess.run(["magick", os.path.join(O, "tagged.mp3.256.png"), "-format", "%#", "info:"], capture_output=True, text=True).stdout
check(a == b, "audio cover not deterministic")
c = subprocess.run(["magick", os.path.join(O, "long.mp3.256.png"), "-format", "%#", "info:"], capture_output=True, text=True).stdout
check(a != c, "different tags gave identical covers")
# video must not pick the black intro of blackintro.mp4
check(stats(os.path.join(O, "blackintro.mp4.256.png"))[0] > 0.1, "black frame chosen for blackintro.mp4")

# ------------------------------------------------------------------ robustness
print("robustness ...")
def must_fail(args, what):
    rc, so, se, dt = run(args)
    check(rc not in (0, -999) and rc < 128 and se.strip() != "", f"{what}: expected clean failure, got rc={rc} stderr={se.strip()[:80]!r}")
    check(dt < 20, f"{what}: took {dt:.1f}s")
out = os.path.join(O, "x.png")
must_fail([BIN, os.path.join(S, "empty.bin"), out], "empty file")
must_fail([BIN, os.path.join(S, "adir"), out], "directory")
must_fail([BIN, os.path.join(S, "does-not-exist.png"), out], "missing file")
for n in ("garbage.docx", "garbage.jpg", "garbage.mp3", "garbage.pdf", "truncated.docx", "truncated.doc", "truncated.mp4"):
    rc, so, se, dt = run([BIN, os.path.join(S, n), out])
    check(rc in (0, 1) and dt < 20, f"{n}: rc={rc} in {dt:.1f}s (must not crash/hang)")
must_fail([BIN], "no arguments")
must_fail([BIN, "--bogus", os.path.join(S, "photo.jpg"), out], "bad option")

# giant image: bounded time + memory
out = os.path.join(O, "giant.png")
p = subprocess.Popen([BIN, "-s", "256", os.path.join(S, "giant.png"), out], stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, env=ENV)
t = time.time(); _, status, ru = os.wait4(p.pid, 0); dt = time.time() - t
rss = ru.ru_maxrss / 1024
timings["giant.png (200 MP)"] = dt
check(os.WIFEXITED(status) and os.WEXITSTATUS(status) == 0, "200-megapixel PNG failed")
check(rss < 600, f"200-megapixel PNG used {rss:.0f} MB RSS")
check(dt < 15, f"200-megapixel PNG took {dt:.1f}s")
i = png_info(out); check(i is not None and max(i[0], i[1]) == 256, "200-megapixel PNG: wrong output size")
print(f"  giant PNG: {dt:.1f}s, {rss:.0f} MB peak RSS")

# odd file names: no shell involved
odd = os.path.join(WORK, "odd dir")
os.makedirs(odd, exist_ok=True)
pwn = "pwned_x"
for nm in ["a b.jpg", "q'uote\".jpg", "$(touch %s).jpg" % pwn, "semi;colon`touch %s`.jpg" % pwn, "-dash.jpg", "new\nline.jpg", "ünï.jpg", "colon:x.jpg"]:
    src = os.path.join(odd, nm); shutil.copy(os.path.join(S, "photo.jpg"), src)
    rc, so, se, dt = run([BIN, "--", src, out]); check(rc == 0, f"odd name {nm!r}: rc={rc} {se[:80]}")
    shutil.copy(os.path.join(S, "clip.mp4"), src + ".mp4")
    rc, so, se, dt = run([BIN, "--", src + ".mp4", out]); check(rc == 0, f"odd name video {nm!r}: rc={rc} {se[:80]}")
    shutil.copy(os.path.join(S, "report.docx"), src + ".docx")
    rc, so, se, dt = run([BIN, "--", src + ".docx", out]); check(rc == 0, f"odd name docx {nm!r}: rc={rc} {se[:80]}")
check(not os.path.exists(os.path.join(WORK, pwn)) and not os.path.exists(os.path.join(odd, pwn)), "shell injection through file name!")

# concurrency: 48 simultaneous runs on a mix of files
files = IMG[:8] + VID[:6] + AUD[:6] + PAGE[:8]
def one(i):
    n = files[i % len(files)]
    o = os.path.join(O, f"conc{i}.png")
    return n, subprocess.run([BIN, os.path.join(S, n), o], capture_output=True, env=ENV).returncode
t = time.time()
with concurrent.futures.ThreadPoolExecutor(24) as ex: res = list(ex.map(one, range(48)))
check(all(rc == 0 for _, rc in res), "concurrent runs failed: " + str([n for n, rc in res if rc]))
print(f"  48 concurrent runs: {time.time() - t:.1f}s")

# optional helper plumbing: fake LibreOffice that works / hangs
fake = os.path.join(WORK, "fakebin"); os.makedirs(fake, exist_ok=True)
pdf = os.path.join(S, "landscape.pdf")
open(os.path.join(fake, "soffice"), "w").write(f'''#!/bin/bash
for a in "$@"; do last="$a"; done
outdir=""; while [ $# -gt 0 ]; do [ "$1" = "--outdir" ] && outdir="$2"; shift; done
cp "{pdf}" "$outdir/in.pdf"
''')
os.chmod(os.path.join(fake, "soffice"), 0o755)
env2 = dict(ENV, PATH=fake + ":" + os.environ["PATH"]); env2.pop("PULSAR_THUMBNAILER_NO_SOFFICE")
rc, so, se, dt = run([BIN, os.path.join(S, "legacy.doc"), os.path.join(O, "fake.png")], env=env2)
check(rc == 0, "fake soffice path failed")
sd = subprocess.run(["magick", os.path.join(O, "fake.png"), "-format", "%[fx:w/h]", "info:"], capture_output=True, text=True).stdout
check(abs(float(sd) - 842 / 595) < 0.03, "output did not come from the soffice-produced PDF")
open(os.path.join(fake, "soffice"), "w").write('#!/bin/bash\nexec -a pt_hang_marker sleep 300\n')
rc, so, se, dt = run([BIN, os.path.join(S, "report.docx"), os.path.join(O, "hang.png")], env=env2)
timings["hanging soffice -> builtin fallback"] = dt
check(rc == 0 and dt < 21, f"hanging soffice not handled (rc={rc}, {dt:.1f}s)")
left = subprocess.run(["pgrep", "-f", "pt_hang_marker"], capture_output=True, text=True).stdout.strip()
check(left == "", "hanging soffice child left running: " + left)
print(f"  hanging soffice: fell back after {dt:.1f}s")

# ------------------------------------------------------------------ freedesktop cache
print("cache mode ...")
cache = os.path.join(WORK, "xdg"); env3 = dict(ENV, XDG_CACHE_HOME=cache)
src = os.path.join(S, "photo.jpg")
rc, so, se, dt = run([BIN, "--cache", "-s", "256", src], env=env3)
check(rc == 0 and so.strip().startswith(cache + "/thumbnails/large/") and so.strip().endswith(".png"), f"--cache output: {so!r} {se!r}")
path = so.strip()
import hashlib, urllib.parse
uri = "file://" + urllib.parse.quote(os.path.realpath(src))
check(os.path.basename(path) == hashlib.md5(uri.encode()).hexdigest() + ".png", "cache file name is not md5(URI)")
txt = subprocess.run(["magick", "identify", "-format", "%[Thumb::URI]|%[Thumb::MTime]|%[Thumb::Size]", path], capture_output=True, text=True).stdout
st = os.stat(src)
check(txt == f"{uri}|{int(st.st_mtime)}|{st.st_size}", f"tEXt chunks wrong: {txt!r}")
check(oct(os.stat(path).st_mode & 0o777) == "0o600", "cache thumbnail should be 0600")
m1 = os.stat(path).st_mtime_ns; time.sleep(0.05)
rc, so2, se, dt = run([BIN, "--cache", "-s", "256", src], env=env3)
check(rc == 0 and so2 == so and os.stat(path).st_mtime_ns == m1, "fresh thumbnail was regenerated")
for sz, d in ((100, "normal"), (128, "normal"), (300, "x-large"), (512, "x-large")):
    rc, so3, se, dt = run([BIN, "--cache", "-s", str(sz), src], env=env3)
    check(rc == 0 and f"/thumbnails/{d}/" in so3, f"--cache -s {sz} should use {d}: {so3!r}")
future = time.time() + 100; os.utime(src, (future, future))
rc, so4, se, dt = run([BIN, "--cache", "-s", "256", src], env=env3)
check(rc == 0 and os.stat(path).st_mtime_ns != m1, "stale thumbnail not regenerated after mtime change")
bad = os.path.join(S, "garbage.jpg")
rc, so5, se, dt = run([BIN, "--cache", "-s", "256", bad], env=env3)
buri = "file://" + urllib.parse.quote(os.path.realpath(bad)); h = hashlib.md5(buri.encode()).hexdigest()
fm = os.path.join(cache, "thumbnails", "fail", "pulsar-thumbnailer", h + ".png")
check(rc != 0 and os.path.exists(fm), "fail marker not written")
rc, so5, se, dt = run([BIN, "--cache", "-s", "256", os.path.join(S, "no-such")], env=env3)
check(rc != 0, "--cache on missing file should fail")

# thumbnailer entry
sys.path.insert(0, HERE)
entry = os.path.join(HERE, "..", "data", "pulsar-thumbnailer.thumbnailer")
e = open(entry).read()
check("Exec=pulsar-thumbnailer -s %s %i %o" in e and "MimeType=" in e, "thumbnailer entry malformed")
for mt in ("audio/mpeg", "audio/flac", "audio/x-wav", "audio/aac", "audio/mp4", "audio/ogg", "audio/x-ms-wma", "audio/x-aiff", "video/mp4", "video/x-matroska", "application/pdf",
           "application/vnd.openxmlformats-officedocument.wordprocessingml.document", "application/msword", "application/rtf", "application/vnd.oasis.opendocument.text",
           "image/jpeg", "image/heic", "image/avif", "image/jxl", "image/x-canon-cr2", "image/svg+xml", "text/plain", "text/markdown"):
    check(mt + ";" in e, f"thumbnailer entry lacks {mt}")

# ------------------------------------------------------------------ report
print("\ntimings (s): " + ", ".join(f"{k}={v:.2f}" for k, v in sorted(timings.items(), key=lambda x: -x[1])[:12]))
print(f"{passed} checks passed, {len(failures)} failed")
sys.exit(1 if failures else 0)
