#!/usr/bin/env python3
"""Generates the files the Files viewer tests use: a 3-page text PDF with known words, a rotated-page PDF, a scanned
(image only) PDF, an image with known text for OCR, and a JPEG with EXIF (camera, date, GPS).
Usage: gen_testdata.py <output dir>"""
import os, struct, sys
import cairo
from PIL import Image, ImageDraw, ImageFont

import subprocess
FONT = subprocess.run(['fc-match', '-f', '%{file}', 'DejaVu Sans'], capture_output=True, text=True).stdout
out = sys.argv[1]
os.makedirs(out, exist_ok=True)
W, H = 595, 842

def text_pdf(path, rotate=0):
    s = cairo.PDFSurface(path, W, H)
    c = cairo.Context(s)
    pages = [
        ["Pulsar Files viewer test", "The quick brown fox jumps over the lazy dog.", "Highlight this sentence please."],
        ["Second page of the document", "Invoice number 20481 total 1234.56 euros", "Thank you for your business."],
        ["Third page", "Final words: lighthouse harbour compass."],
    ]
    for lines in pages:
        c.set_source_rgb(1, 1, 1); c.paint(); c.set_source_rgb(0, 0, 0)
        c.select_font_face("DejaVu Sans", cairo.FONT_SLANT_NORMAL, cairo.FONT_WEIGHT_NORMAL)
        c.set_font_size(22)
        y = 120
        for l in lines:
            c.move_to(60, y); c.show_text(l); y += 40
        c.show_page()
    s.finish()

def scan_image(path, text_lines, size=(1240, 1754), fontsize=44):
    img = Image.new("RGB", size, "white")
    d = ImageDraw.Draw(img)
    f = ImageFont.truetype(FONT, fontsize)
    y = 180
    for l in text_lines:
        d.text((120, y), l, fill="black", font=f); y += 90
    img.save(path)

text_pdf(os.path.join(out, "text3.pdf"))
scan_image(os.path.join(out, "ocr.png"), ["The quick brown fox", "jumps over the lazy dog", "Invoice number 20481"])
scan_image(os.path.join(out, "scan.png"), ["Scanned page one", "harbour lighthouse compass"])
Image.open(os.path.join(out, "scan.png")).save(os.path.join(out, "scanned.pdf"), resolution=150.0)

# JPEG with EXIF: camera, date, orientation 6 (rotate 90 cw to display), GPS Madrid.
img = Image.new("RGB", (800, 600), (40, 90, 160))
d = ImageDraw.Draw(img); d.rectangle([100, 100, 300, 250], fill=(230, 60, 60)); d.rectangle([500, 350, 700, 500], fill=(60, 200, 90))
ex = Image.Exif()
ex[0x010F] = "PulsarCam"; ex[0x0110] = "PC-1"; ex[0x0112] = 6; ex[0x0132] = "2025:06:01 10:20:30"
sub = ex.get_ifd(0x8769); sub[0x829A] = 0.004; sub[0x829D] = 2.8; sub[0x8827] = 400; sub[0x920A] = 35.0; sub[0x9003] = "2025:06:01 10:20:30"
gps = ex.get_ifd(0x8825); gps[1] = "N"; gps[2] = (40.0, 25.0, 0.0); gps[3] = "W"; gps[4] = (3.0, 42.0, 0.0)
img.save(os.path.join(out, "exif.jpg"), exif=ex, quality=92)
img.save(os.path.join(out, "plain.png"))
print("ok")
