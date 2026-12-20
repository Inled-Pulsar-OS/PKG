#!/usr/bin/env python3
"""Generate the sample corpus for the pulsar-thumbnailer test-suite (needs ffmpeg, ImageMagick, ghostscript)."""
import base64, gzip, os, struct, subprocess, sys, zipfile, zlib

out = sys.argv[1]
os.makedirs(out, exist_ok=True)
def P(n): return os.path.join(out, n)
def run(*a, check=True):
    r = subprocess.run(a, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    if check and r.returncode:
        print("WARN: failed:", " ".join(a)[:150], file=sys.stderr)
    return r.returncode == 0
def ff(*a): return run("ffmpeg", "-y", "-v", "error", *a)
def mg(*a): return run("magick", *a)

# ---------------------------------------------------------------- images
mg("-size", "640x400", "gradient:#ff6a00-#0033ff", "-gravity", "center", "-pointsize", "60", "-fill", "white", "-annotate", "0", "Pulsar", P("photo.jpg"))
jd = open(P("photo.jpg"), "rb").read()
exif = b"Exif\0\0" + b"MM\0*\0\0\0\x08" + struct.pack(">H", 1) + struct.pack(">HHI", 0x0112, 3, 1) + struct.pack(">HH", 6, 0) + b"\0\0\0\0"
open(P("rotated.jpg"), "wb").write(jd[:2] + b"\xff\xe1" + struct.pack(">H", len(exif) + 2) + exif + jd[2:])
mg("-size", "300x300", "radial-gradient:yellow-red", "-alpha", "set", "-channel", "A", "-evaluate", "multiply", "0.8", P("alpha.png"))
mg("-size", "200x120", "plasma:fractal", "-delay", "20", "-size", "200x120", "plasma:fractal", P("anim.gif"))
for ext in ("bmp", "webp", "tiff", "ico", "heic", "avif", "jxl", "psd", "hdr", "exr", "tga", "xcf", "pnm", "jp2"):
    mg(P("photo.jpg"), "-resize", "256x256" if ext == "ico" else "640x400", P("img." + ext))
open(P("vec.svg"), "w").write('<svg xmlns="http://www.w3.org/2000/svg" width="200" height="120" viewBox="0 0 200 120"><rect width="200" height="120" fill="#223"/><circle cx="60" cy="60" r="40" fill="#f80"/><text x="110" y="70" font-size="30" fill="#fff">SVG</text></svg>')
with gzip.open(P("vec.svgz"), "wb") as f: f.write(open(P("vec.svg"), "rb").read())

def giant_png(path, w=16000, h=12500):
    with open(path, "wb") as f:
        def chunk(t, d):
            f.write(struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff))
        f.write(b"\x89PNG\r\n\x1a\n")
        chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
        co = zlib.compressobj(1)
        buf = bytearray()
        row0 = b"\x00" + bytes((x * 255 // w, 80, 255 - x * 255 // w) [i % 3] for x in range(w) for i in range(3))
        for y in range(h):
            buf += co.compress(row0)
            if len(buf) > 1 << 20:
                chunk(b"IDAT", bytes(buf)); buf = bytearray()
        buf += co.flush()
        chunk(b"IDAT", bytes(buf)); chunk(b"IEND", b"")
giant_png(P("giant.png"))

# ---------------------------------------------------------------- video
src = ["-f", "lavfi", "-i", "testsrc2=size=640x360:rate=25:duration=6", "-f", "lavfi", "-i", "sine=frequency=440:duration=6"]
ff(*src, "-c:v", "libx264", "-pix_fmt", "yuv420p", "-c:a", "aac", "-shortest", P("clip.mp4"))
ff(*src, "-c:v", "libvpx", "-c:a", "libvorbis", "-shortest", P("clip.webm"))
ff(*src, "-c:v", "libx264", "-pix_fmt", "yuv420p", "-c:a", "aac", "-shortest", P("clip.mkv"))
ff(*src, "-c:v", "mpeg4", "-c:a", "mp3", "-shortest", P("clip.avi"))
ff(*src, "-c:v", "libx264", "-pix_fmt", "yuv420p", "-c:a", "aac", "-shortest", P("clip.mov"))
ff(*src, "-c:v", "flv", "-c:a", "mp3", "-shortest", P("clip.flv"))
ff(*src, "-c:v", "wmv2", "-c:a", "wmav2", "-shortest", P("clip.wmv"))
ff(*src, "-c:v", "mpeg2video", "-c:a", "mp2", "-shortest", P("clip.mpg"))
ff(*src, "-c:v", "mpeg2video", "-c:a", "mp2", "-shortest", "-f", "mpegts", P("clip.ts"))
ff(*src, "-c:v", "libx264", "-pix_fmt", "yuv420p", "-c:a", "aac", "-shortest", "-f", "mpegts", P("clip.m2ts"))
ff(*src, "-c:v", "libx264", "-pix_fmt", "yuv420p", "-c:a", "aac", "-shortest", P("clip.3gp"))
ff(*src, "-c:v", "libtheora", "-c:a", "libvorbis", "-shortest", P("clip.ogv"))
ff("-display_rotation", "90", "-i", P("clip.mp4"), "-c", "copy", P("rot90.mp4"))
ff("-f", "lavfi", "-i", "testsrc2=size=640x360:rate=25:duration=6", "-vf", "setsar=2/1", "-c:v", "libx264", "-pix_fmt", "yuv420p", P("anamorphic.mp4"))
ff("-f", "lavfi", "-i", "color=black:size=480x270:rate=25:duration=4", "-f", "lavfi", "-i", "testsrc2=size=480x270:rate=25:duration=8",
   "-filter_complex", "[0][1]concat=n=2:v=1:a=0", "-c:v", "libx264", "-pix_fmt", "yuv420p", P("blackintro.mp4"))
ff("-f", "lavfi", "-i", "testsrc2=size=480x270:rate=25:duration=1", "-c:v", "libx264", "-pix_fmt", "yuv420p", P("short.mp4"))
# extensionless video (content sniffing)
import shutil; shutil.copy(P("clip.mp4"), P("noext_video"))

# ---------------------------------------------------------------- audio
mg("-size", "500x500", "gradient:#00c6ff-#0072ff", "-gravity", "center", "-pointsize", "80", "-annotate", "0", "COVER", P("cover.png"))
mg("-size", "500x500", "gradient:#00c6ff-#0072ff", "-gravity", "center", "-pointsize", "80", "-annotate", "0", "COVER", P("cover.jpg"))
a = ["-f", "lavfi", "-i", "sine=frequency=330:duration=4"]
tags = ["-metadata", "title=Midnight City", "-metadata", "artist=M83", "-metadata", "album=Hurry Up"]
for name, codec in [("mp3", "libmp3lame"), ("m4a", "aac"), ("flac", "flac"), ("ogg", "libvorbis"), ("opus", "libopus"), ("wav", "pcm_s16le"), ("wma", "wmav2"),
                    ("aiff", "pcm_s16be"), ("ac3", "ac3"), ("mka", "libvorbis"), ("amr", "libopencore_amrnb"), ("caf", "pcm_s16le")]:
    extra = ["-ar", "8000", "-ac", "1"] if name == "amr" else []
    ff(*a, *tags, "-c:a", codec, *extra, P("tagged." + name))
    ff(*a, "-c:a", codec, *extra, P("plain." + name))
ff(*a, *tags, "-c:a", "aac", "-f", "adts", P("tagged.aac"))
ff(*a, "-c:a", "alac", P("alac.m4a"))
ff(*a, "-c:a", "libmp3lame", "-metadata", "title=\u30c6\u30b9\u30c8\u66f2 \u97f3\u697d", "-metadata", "artist=\u6b4c\u624b", P("cjk.mp3"))
ff(*a, "-c:a", "libmp3lame", "-metadata", "title=Very Long Title Of A Song That Never Ends And Wraps Several Lines", "-metadata", "artist=Some Extremely Long Artist Name Featuring Others", P("long.mp3"))
# with embedded cover art
ff(*a, "-i", P("cover.jpg"), "-map", "0:a", "-map", "1:v", "-c:a", "libmp3lame", "-c:v", "mjpeg", "-id3v2_version", "3", "-disposition:v", "attached_pic", *tags, P("cover.mp3"))
ff(*a, "-i", P("cover.jpg"), "-map", "0:a", "-map", "1:v", "-c:a", "aac", "-c:v", "mjpeg", "-disposition:v", "attached_pic", *tags, P("cover.m4a"))
ff(*a, "-i", P("cover.png"), "-map", "0:a", "-map", "1:v", "-c:a", "flac", "-c:v", "png", "-disposition:v", "attached_pic", *tags, P("cover.flac"))
# Vorbis comment METADATA_BLOCK_PICTURE (ogg / opus)
jpg = open(P("cover.jpg"), "rb").read()
mime = b"image/jpeg"
blk = struct.pack(">II", 3, len(mime)) + mime + struct.pack(">I", 0) + struct.pack(">IIIII", 500, 500, 24, 0, len(jpg)) + jpg
b64 = base64.b64encode(blk).decode()
ff(*a, *tags, "-c:a", "libvorbis", "-metadata", "METADATA_BLOCK_PICTURE=" + b64, P("cover.ogg"))
ff(*a, *tags, "-c:a", "libopus", "-metadata", "METADATA_BLOCK_PICTURE=" + b64, P("cover.opus"))
shutil.copy(P("tagged.mp3"), P("noext_audio"))

# ---------------------------------------------------------------- PDF
open(P("t.ps"), "w").write("%!PS\n/Helvetica-Bold findfont 40 scalefont setfont 72 700 moveto (Quarterly Report) show\n/Helvetica findfont 14 scalefont setfont\n72 660 moveto (This is the first page of a test PDF document.) show\n72 640 moveto (Second line of body text goes here.) show\n0 0.4 0.8 setrgbcolor 72 500 200 100 rectfill showpage\n")
run("gs", "-q", "-dSAFER", "-dBATCH", "-dNOPAUSE", "-sDEVICE=pdfwrite", "-sOutputFile=" + P("doc.pdf"), P("t.ps"))
run("gs", "-q", "-dSAFER", "-dBATCH", "-dNOPAUSE", "-sDEVICE=pdfwrite", "-sOwnerPassword=owner", "-sUserPassword=secret", "-dEncryptionR=3", "-dKeyLength=128",
    "-sOutputFile=" + P("locked.pdf"), P("t.ps"))
run("gs", "-q", "-dSAFER", "-dBATCH", "-dNOPAUSE", "-sDEVICE=pdfwrite", "-dDEVICEWIDTHPOINTS=842", "-dDEVICEHEIGHTPOINTS=595", "-dFIXEDMEDIA", "-sOutputFile=" + P("landscape.pdf"), P("t.ps"))
d = open(P("doc.pdf"), "rb").read()
open(P("truncated.pdf"), "wb").write(d[: len(d) // 2])
dm = bytearray(d); i = dm.rfind(b"startxref"); dm[i:i + 20] = b"startxref\n99999\n%%EO"
open(P("damaged.pdf"), "wb").write(bytes(dm))
huge = b"%PDF-1.4\n1 0 obj<</Type/Catalog/Pages 2 0 R>>endobj\n2 0 obj<</Type/Pages/Kids[3 0 R]/Count 1>>endobj\n3 0 obj<</Type/Page/Parent 2 0 R/MediaBox[0 0 14400 14400]>>endobj\ntrailer<</Root 1 0 R/Size 4>>\n%%EOF\n"
open(P("hugepage.pdf"), "wb").write(huge)

# ---------------------------------------------------------------- Word family
W = 'xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main" xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships" xmlns:wp="http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing" xmlns:a="http://schemas.openxmlformats.org/drawingml/2006/main" xmlns:pic="http://schemas.openxmlformats.org/drawingml/2006/picture"'
def R(t, rpr=""): return f'<w:r><w:rPr>{rpr}</w:rPr><w:t xml:space="preserve">{t}</w:t></w:r>'
def Pp(runs, ppr=""): return f'<w:p><w:pPr>{ppr}</w:pPr>{runs}</w:p>'
styles = f'''<?xml version="1.0" encoding="UTF-8" standalone="yes"?><w:styles {W}>
<w:docDefaults><w:rPrDefault><w:rPr><w:rFonts w:ascii="Calibri" w:hAnsi="Calibri"/><w:sz w:val="22"/></w:rPr></w:rPrDefault><w:pPrDefault><w:pPr><w:spacing w:after="160" w:line="259" w:lineRule="auto"/></w:pPr></w:pPrDefault></w:docDefaults>
<w:style w:type="paragraph" w:default="1" w:styleId="Normal"><w:name w:val="Normal"/></w:style>
<w:style w:type="paragraph" w:styleId="Title"><w:name w:val="Title"/><w:basedOn w:val="Normal"/><w:pPr><w:spacing w:after="120"/><w:jc w:val="center"/></w:pPr><w:rPr><w:rFonts w:ascii="Cambria" w:hAnsi="Cambria"/><w:sz w:val="56"/><w:color w:val="1F3864"/></w:rPr></w:style>
<w:style w:type="paragraph" w:styleId="Heading1"><w:name w:val="heading 1"/><w:basedOn w:val="Normal"/><w:pPr><w:keepNext/><w:spacing w:before="240" w:after="80"/></w:pPr><w:rPr><w:b/><w:sz w:val="32"/><w:color w:val="2F5496"/></w:rPr></w:style>
<w:style w:type="paragraph" w:styleId="Heading2"><w:name w:val="heading 2"/><w:basedOn w:val="Normal"/><w:pPr><w:spacing w:before="160" w:after="60"/></w:pPr><w:rPr><w:b/><w:sz w:val="26"/><w:color w:val="2F5496"/></w:rPr></w:style>
<w:style w:type="paragraph" w:styleId="ListParagraph"><w:name w:val="List Paragraph"/><w:basedOn w:val="Normal"/><w:pPr><w:ind w:left="720"/></w:pPr></w:style>
<w:style w:type="table" w:default="1" w:styleId="TableNormal"><w:name w:val="Normal Table"/></w:style>
<w:style w:type="table" w:styleId="TableGrid"><w:name w:val="Table Grid"/><w:basedOn w:val="TableNormal"/><w:tblPr><w:tblBorders><w:top w:val="single" w:sz="4"/><w:left w:val="single" w:sz="4"/><w:bottom w:val="single" w:sz="4"/><w:right w:val="single" w:sz="4"/><w:insideH w:val="single" w:sz="4"/><w:insideV w:val="single" w:sz="4"/></w:tblBorders></w:tblPr></w:style>
</w:styles>'''
numbering = f'''<?xml version="1.0" encoding="UTF-8"?><w:numbering {W}><w:abstractNum w:abstractNumId="0"><w:lvl w:ilvl="0"><w:start w:val="1"/><w:numFmt w:val="bullet"/><w:lvlText w:val="&#xF0B7;"/><w:pPr><w:ind w:left="720" w:hanging="360"/></w:pPr></w:lvl></w:abstractNum>
<w:abstractNum w:abstractNumId="1"><w:lvl w:ilvl="0"><w:start w:val="1"/><w:numFmt w:val="decimal"/><w:lvlText w:val="%1."/><w:pPr><w:ind w:left="720" w:hanging="360"/></w:pPr></w:lvl></w:abstractNum>
<w:num w:numId="1"><w:abstractNumId w:val="0"/></w:num><w:num w:numId="2"><w:abstractNumId w:val="1"/></w:num></w:numbering>'''
def cell(t, w, hdr=False): return f'<w:tc><w:tcPr><w:tcW w:w="{w}" w:type="dxa"/>{"<w:shd w:val=\"clear\" w:fill=\"D9E2F3\"/>" if hdr else ""}</w:tcPr>' + Pp(R(t, "<w:b/>" if hdr else "")) + '</w:tc>'
def row(cells, hdr=False): return '<w:tr>' + "".join(cell(c, 2400, hdr) for c in cells) + '</w:tr>'
img = '<w:r><w:drawing><wp:inline><wp:extent cx="2286000" cy="1371600"/><a:graphic><a:graphicData><pic:pic><pic:blipFill><a:blip r:embed="rId5"/></pic:blipFill></pic:pic></a:graphicData></a:graphic></wp:inline></w:drawing></w:r>'
body = (Pp(R("Project Proposal"), '<w:pStyle w:val="Title"/>') +
        Pp(R("Executive summary"), '<w:pStyle w:val="Heading1"/>') +
        Pp(R("This document describes the ") + R("Pulsar thumbnailer", "<w:b/>") + R(" and how it renders ") + R("every kind", "<w:i/>") + R(" of file, including ") + R("Word documents", '<w:u w:val="single"/><w:color w:val="C00000"/>') + R(". Page one is drawn with real fonts, colours and layout so that the cover of a document is recognisable at a glance. ") + R("Lorem ipsum dolor sit amet, consectetur adipiscing elit, sed do eiusmod tempor incididunt ut labore et dolore magna aliqua.")) +
        Pp(R("Goals"), '<w:pStyle w:val="Heading2"/>') +
        Pp(R("Fast, safe thumbnails"), '<w:pStyle w:val="ListParagraph"/><w:numPr><w:ilvl w:val="0"/><w:numId w:val="1"/></w:numPr>') +
        Pp(R("Never hang or use unbounded memory"), '<w:pStyle w:val="ListParagraph"/><w:numPr><w:ilvl w:val="0"/><w:numId w:val="1"/></w:numPr>') +
        Pp(R("Work without LibreOffice installed"), '<w:pStyle w:val="ListParagraph"/><w:numPr><w:ilvl w:val="0"/><w:numId w:val="1"/></w:numPr>') +
        Pp(R("Budget overview"), '<w:pStyle w:val="Heading2"/>') +
        '<w:tbl><w:tblPr><w:tblStyle w:val="TableGrid"/><w:tblW w:w="0" w:type="auto"/></w:tblPr><w:tblGrid><w:gridCol w:w="2400"/><w:gridCol w:w="2400"/><w:gridCol w:w="2400"/></w:tblGrid>' +
        row(["Item", "Qty", "Cost"], True) + row(["Servers", "4", "$ 8,000"]) + row(["Licences", "12", "$ 1,200"]) + '</w:tbl>' +
        Pp(R("")) + Pp(img, '<w:jc w:val="center"/>') +
        Pp(R("Closing remarks follow in the next section of this long document, which continues for several more paragraphs so that the page fills up nicely with text. ") * 6, '<w:jc w:val="both"/>') +
        '<w:sectPr><w:pgSz w:w="12240" w:h="15840"/><w:pgMar w:top="1440" w:right="1440" w:bottom="1440" w:left="1440"/></w:sectPr>')
def docx(path, body_xml, thumb=None):
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("[Content_Types].xml", '<?xml version="1.0"?><Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types"><Default Extension="xml" ContentType="application/xml"/><Default Extension="png" ContentType="image/png"/></Types>')
        z.writestr("_rels/.rels", '<?xml version="1.0"?><Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="word/document.xml"/></Relationships>')
        z.writestr("word/document.xml", f'<?xml version="1.0" encoding="UTF-8" standalone="yes"?><w:document {W}><w:body>{body_xml}</w:body></w:document>')
        z.writestr("word/styles.xml", styles); z.writestr("word/numbering.xml", numbering)
        z.writestr("word/_rels/document.xml.rels", '<?xml version="1.0"?><Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Id="rId5" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/image" Target="media/image1.png"/></Relationships>')
        z.write(P("alpha.png"), "word/media/image1.png")
        if thumb: z.write(thumb, "docProps/thumbnail.jpeg")
docx(P("report.docx"), body)
docx(P("report.dotx"), body)
docx(P("empty.docx"), Pp(R("")))
docx(P("withthumb.docx"), body, P("photo.jpg"))

def odt(path, thumb=None):
    ns = 'xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0" xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0" xmlns:style="urn:oasis:names:tc:opendocument:xmlns:style:1.0" xmlns:fo="urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0" xmlns:table="urn:oasis:names:tc:opendocument:xmlns:table:1.0" xmlns:draw="urn:oasis:names:tc:opendocument:xmlns:drawing:1.0" xmlns:xlink="http://www.w3.org/1999/xlink" xmlns:svg="urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0"'
    content = f'''<?xml version="1.0" encoding="UTF-8"?><office:document-content {ns}><office:automatic-styles>
<style:style style:name="B" style:family="text"><style:text-properties fo:font-weight="bold"/></style:style>
<style:style style:name="I" style:family="text"><style:text-properties fo:font-style="italic" fo:color="#1f6f3f"/></style:style>
<style:style style:name="Tc" style:family="table-cell"><style:table-cell-properties fo:border="0.5pt solid #000000"/></style:style>
<style:style style:name="Co" style:family="table-column"><style:table-column-properties style:column-width="5cm"/></style:style>
<text:list-style style:name="L1"><text:list-level-style-bullet text:level="1" text:bullet-char="&#8226;"/></text:list-style>
</office:automatic-styles><office:body><office:text>
<text:h text:style-name="Heading_20_1" text:outline-level="1">Meeting Minutes</text:h>
<text:p text:style-name="Standard">The committee met on <text:span text:style-name="B">Monday</text:span> and discussed <text:span text:style-name="I">three items</text:span>. Lorem ipsum dolor sit amet, consectetur adipiscing elit, sed do eiusmod tempor incididunt ut labore.</text:p>
<text:list text:style-name="L1"><text:list-item><text:p>First action item</text:p></text:list-item><text:list-item><text:p>Second action item</text:p></text:list-item></text:list>
<table:table table:name="T"><table:table-column table:style-name="Co" table:number-columns-repeated="2"/>
<table:table-row><table:table-cell table:style-name="Tc"><text:p>Name</text:p></table:table-cell><table:table-cell table:style-name="Tc"><text:p>Role</text:p></table:table-cell></table:table-row>
<table:table-row><table:table-cell table:style-name="Tc"><text:p>Ana</text:p></table:table-cell><table:table-cell table:style-name="Tc"><text:p>Chair</text:p></table:table-cell></table:table-row></table:table>
<text:p text:style-name="Standard">Closing paragraph of the minutes.</text:p></office:text></office:body></office:document-content>'''
    styles_xml = f'''<?xml version="1.0" encoding="UTF-8"?><office:document-styles {ns}><office:styles>
<style:default-style style:family="paragraph"><style:text-properties fo:font-size="12pt"/></style:default-style>
<style:style style:name="Standard" style:family="paragraph"><style:text-properties style:font-name="Liberation Serif"/></style:style>
<style:style style:name="Heading_20_1" style:family="paragraph" style:parent-style-name="Standard"><style:paragraph-properties fo:margin-top="0.4cm" fo:margin-bottom="0.2cm"/><style:text-properties fo:font-size="18pt" fo:font-weight="bold"/></style:style>
</office:styles><office:automatic-styles><style:page-layout style:name="pm1"><style:page-layout-properties fo:page-width="21cm" fo:page-height="29.7cm" fo:margin-top="2cm" fo:margin-bottom="2cm" fo:margin-left="2cm" fo:margin-right="2cm"/></style:page-layout></office:automatic-styles>
<office:master-styles><style:master-page style:name="Standard" style:page-layout-name="pm1"/></office:master-styles></office:document-styles>'''
    with zipfile.ZipFile(path, "w") as z:
        z.writestr("mimetype", "application/vnd.oasis.opendocument.text", compress_type=zipfile.ZIP_STORED)
        z.writestr("content.xml", content); z.writestr("styles.xml", styles_xml)
        z.writestr("META-INF/manifest.xml", '<?xml version="1.0"?><manifest:manifest xmlns:manifest="urn:oasis:names:tc:opendocument:xmlns:manifest:1.0"/>')
        if thumb: z.write(thumb, "Thumbnails/thumbnail.png")
odt(P("minutes.odt")); odt(P("withthumb.odt"), P("cover.png"))
shutil.copy(P("minutes.odt"), P("minutes.ott"))

rtf = r'''{\rtf1\ansi\ansicpg1252\deff0{\fonttbl{\f0\froman\fcharset0 Times New Roman;}{\f1\fswiss\fcharset0 Arial;}}{\colortbl;\red192\green0\blue0;\red0\green64\blue160;}
\paperw11906\paperh16838\margl1440\margr1440\margt1440\margb1440
\pard\qc\f1\fs44\b Annual Letter\b0\par
\pard\sa200\f0\fs24 Dear shareholders, this \b bold\b0  and \i italic\i0  and \cf1 red\cf0  text is rendered from \ul RTF\ulnone  control words. Caf\'e9 cr\u232?me and \u8364?uro: accents survive. Lorem ipsum dolor sit amet, consectetur adipiscing elit, sed do eiusmod tempor incididunt ut labore et dolore magna aliqua.\par
\pard\fi-360\li720{\pntext\f2\'b7\tab}First bullet point\par
\pard\fi-360\li720{\pntext\f2\'b7\tab}Second bullet point\par
\pard\par
\trowd\cellx3000\cellx6000\clbrdrt\brdrs\clbrdrb\brdrs\intbl Product\cell Price\cell\row
\trowd\cellx3000\cellx6000\clbrdrt\brdrs\clbrdrb\brdrs\intbl Widget\cell 12.50\cell\row
\pard Sincerely, the board.\par}'''
open(P("letter.rtf"), "w").write(rtf)

# ---- legacy .doc (hand-built OLE2 + Word 97 FIB, piece table, bold/size CHPX)
def build_doc(path, encrypted=False, text=None):
    text = text or ("Quarterly Results\rThe board is pleased to report strong growth across every region. Revenue grew by twelve percent while costs stayed flat.\r"
                    "Highlights\rNew offices opened in three countries.\rThe thumbnailer renders this legacy binary document without any office suite.\r"
                    + "More body text for the page. " * 30 + "\r")
    raw = text.encode("cp1252")
    TEXT_FC = 0x800
    wd = bytearray(8192)
    struct.pack_into("<H", wd, 0, 0xA5EC); struct.pack_into("<H", wd, 2, 0x00C1)
    struct.pack_into("<H", wd, 10, 0x0200 | (0x0100 if encrypted else 0))
    struct.pack_into("<H", wd, 32, 14)                    # csw
    pos = 34 + 28
    struct.pack_into("<H", wd, pos, 22); lw = pos + 2     # cslw
    struct.pack_into("<I", wd, lw + 12, len(raw))         # ccpText
    pos = lw + 88
    struct.pack_into("<H", wd, pos, 93); fcl = pos + 2
    clx = bytearray(b"\x02") + struct.pack("<I", 16) + struct.pack("<II", 0, len(raw)) + struct.pack("<HIH", 0, (TEXT_FC * 2) | 0x40000000, 0)
    struct.pack_into("<II", wd, fcl + 33 * 8, 0, len(clx))
    struct.pack_into("<II", wd, fcl + 12 * 8, 64, 12)
    wd[TEXT_FC:TEXT_FC + len(raw)] = raw
    # FKP page 5: title bold 20pt, 'Highlights' bold 14pt
    title_end = raw.index(b"\r") + 1
    hl = raw.index(b"Highlights"); hl_end = hl + len(b"Highlights")
    fkp = 5 * 512
    runs = [(TEXT_FC, TEXT_FC + title_end, bytes([0x35, 0x08, 1, 0x43, 0x4A, 40, 0])),
            (TEXT_FC + hl, TEXT_FC + hl_end, bytes([0x35, 0x08, 1, 0x43, 0x4A, 28, 0]))]
    wd[fkp + 511] = len(runs)
    fcs = [runs[0][0], runs[0][1], runs[1][0], runs[1][1]]
    # runs are non-contiguous: insert an empty gap run between them
    rr = [runs[0], (runs[0][1], runs[1][0], b""), runs[1]]
    wd[fkp + 511] = len(rr)
    for i, (a, b, _) in enumerate(rr): struct.pack_into("<I", wd, fkp + 4 * i, a)
    struct.pack_into("<I", wd, fkp + 4 * len(rr), rr[-1][1])
    off = 4 * (len(rr) + 1) + len(rr)
    for i, (a, b, g) in enumerate(rr):
        if not g: wd[fkp + 4 * (len(rr) + 1) + i] = 0; continue
        off += off % 2
        wd[fkp + 4 * (len(rr) + 1) + i] = off // 2
        wd[fkp + off] = len(g); wd[fkp + off + 1:fkp + off + 1 + len(g)] = g
        off += 1 + len(g)
    tbl = bytearray(4096)
    tbl[:len(clx)] = clx
    struct.pack_into("<II", tbl, 64, TEXT_FC, TEXT_FC + len(raw) + 1); struct.pack_into("<I", tbl, 72, 5)
    return write_cfb(path, {"WordDocument": bytes(wd), "1Table": bytes(tbl)})

def write_cfb(path, streams, extra_dir=()):
    SS = 512
    sec = []            # sector payloads
    fat = []
    def alloc(data):
        data = data + b"\0" * (-len(data) % SS)
        n = len(data) // SS; first = len(sec)
        for i in range(n): sec.append(data[i * SS:(i + 1) * SS]); fat.append(first + i + 1 if i < n - 1 else 0xFFFFFFFE)
        return first, n
    fat_sec = len(sec); sec.append(b""); fat.append(0xFFFFFFFD)       # sector 0 = FAT
    dir_sec = len(sec); sec.append(b""); fat.append(0xFFFFFFFE)       # sector 1 = directory
    entries = []
    for name, data in streams.items():
        data = data + b"\0" * max(0, 4096 - len(data))
        first, n = alloc(data); entries.append((name, first, len(data)))
    def ent(name, typ, start, size, left=0xFFFFFFFF, right=0xFFFFFFFF, child=0xFFFFFFFF):
        nm = name.encode("utf-16-le") + b"\0\0"
        return nm.ljust(64, b"\0") + struct.pack("<HBB", len(nm), typ, 1) + struct.pack("<III", left, right, child) + b"\0" * 16 + b"\0" * 4 + b"\0" * 16 + struct.pack("<II", start, size) + b"\0" * 4
    d = bytearray()
    d += ent("Root Entry", 5, 0xFFFFFFFE, 0, child=1 if entries else 0xFFFFFFFF)
    for i, (name, first, size) in enumerate(entries):
        d += ent(name, 2, first, size, right=i + 2 if i + 1 < len(entries) else 0xFFFFFFFF)
    d = d.ljust(512, b"\0")
    assert len(d) == 512, "too many streams for single directory sector"
    sec[dir_sec] = bytes(d)
    fb = b"".join(struct.pack("<I", x) for x in fat).ljust(512, b"\xff")
    sec[fat_sec] = fb
    hdr = bytearray(512)
    hdr[:8] = bytes([0xD0, 0xCF, 0x11, 0xE0, 0xA1, 0xB1, 0x1A, 0xE1])
    struct.pack_into("<HHHHH", hdr, 0x18, 0x3E, 3, 0xFFFE, 9, 6)
    struct.pack_into("<I", hdr, 0x2C, 1); struct.pack_into("<I", hdr, 0x30, dir_sec)
    struct.pack_into("<I", hdr, 0x38, 4096); struct.pack_into("<I", hdr, 0x3C, 0xFFFFFFFE); struct.pack_into("<I", hdr, 0x44, 0xFFFFFFFE)
    for i in range(109): struct.pack_into("<I", hdr, 0x4C + i * 4, fat_sec if i == 0 else 0xFFFFFFFF)
    open(path, "wb").write(bytes(hdr) + b"".join(sec))
build_doc(P("legacy.doc"))
build_doc(P("legacy.dot"))
build_doc(P("encrypted.doc"), encrypted=True)
write_cfb(P("encrypted_pkg.docx"), {"EncryptedPackage": b"x" * 5000, "EncryptionInfo": b"y" * 4100})

# ---- iWork, spreadsheets, slides, text
with zipfile.ZipFile(P("deck.pages"), "w") as z:
    z.writestr("Index/Document.iwa", b"x"); z.write(P("photo.jpg"), "QuickLook/Thumbnail.jpg")
S = 'xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main" xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships"'
with zipfile.ZipFile(P("sheet.xlsx"), "w") as z:
    z.writestr("xl/workbook.xml", f'<workbook {S}><sheets><sheet name="S" sheetId="1" r:id="rId1"/></sheets></workbook>')
    z.writestr("xl/_rels/workbook.xml.rels", '<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Id="rId1" Type="x" Target="worksheets/sheet1.xml"/></Relationships>')
    z.writestr("xl/sharedStrings.xml", f'<sst {S}><si><t>Region</t></si><si><t>Sales</t></si><si><t>North</t></si><si><t>South</t></si></sst>')
    z.writestr("xl/worksheets/sheet1.xml", f'<worksheet {S}><sheetData><row r="1"><c r="A1" t="s"><v>0</v></c><c r="B1" t="s"><v>1</v></c></row><row r="2"><c r="A2" t="s"><v>2</v></c><c r="B2"><v>1250.5</v></c></row><row r="3"><c r="A3" t="s"><v>3</v></c><c r="B3"><v>980</v></c></row></sheetData></worksheet>')
open(P("data.csv"), "w").write("name,age,city\nAda,36,London\nLinus,54,Portland\n\"Smith, J\",41,Berlin\n")
PS = 'xmlns:p="http://schemas.openxmlformats.org/presentationml/2006/main" xmlns:a="http://schemas.openxmlformats.org/drawingml/2006/main" xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships"'
with zipfile.ZipFile(P("deck.pptx"), "w") as z:
    z.writestr("ppt/presentation.xml", f'<p:presentation {PS}><p:sldIdLst><p:sldId id="256" r:id="rId1"/></p:sldIdLst><p:sldSz cx="12192000" cy="6858000"/></p:presentation>')
    z.writestr("ppt/_rels/presentation.xml.rels", '<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Id="rId1" Type="x" Target="slides/slide1.xml"/></Relationships>')
    z.writestr("ppt/slides/slide1.xml", f'<p:sld {PS}><p:cSld><p:spTree><p:sp><p:nvSpPr><p:cNvPr id="2" name="t"/><p:cNvSpPr/><p:nvPr><p:ph type="ctrTitle"/></p:nvPr></p:nvSpPr><p:spPr/><p:txBody><a:p><a:r><a:rPr sz="4400" b="1"/><a:t>Launch Plan</a:t></a:r></a:p></p:txBody></p:sp><p:sp><p:nvSpPr><p:cNvPr id="3" name="b"/><p:cNvSpPr/><p:nvPr><p:ph type="body"/></p:nvPr></p:nvSpPr><p:spPr/><p:txBody><a:p><a:r><a:t>Phase one: design</a:t></a:r></a:p><a:p><a:r><a:t>Phase two: build</a:t></a:r></a:p></p:txBody></p:sp></p:spTree></p:cSld></p:sld>')
open(P("script.py"), "w").write("#!/usr/bin/env python3\nimport os\n\ndef main():\n    for i in range(10):\n        print('hello', i)\n\nif __name__ == '__main__':\n    main()\n" * 3)

# ---------------------------------------------------------------- broken / odd inputs
open(P("empty.bin"), "wb").close()
for n in ("photo.jpg", "clip.mp4", "tagged.mp3", "report.docx", "legacy.doc", "doc.pdf", "img.png"):
    pass
d = open(P("photo.jpg"), "rb").read(); open(P("truncated.jpg"), "wb").write(d[: len(d) // 2])
d = open(P("clip.mp4"), "rb").read(); open(P("truncated.mp4"), "wb").write(d[: len(d) // 3])
d = open(P("report.docx"), "rb").read(); open(P("truncated.docx"), "wb").write(d[: len(d) // 2])
d = open(P("legacy.doc"), "rb").read(); open(P("truncated.doc"), "wb").write(d[:700])
open(P("garbage.docx"), "wb").write(os.urandom(5000))
open(P("garbage.jpg"), "wb").write(os.urandom(5000))
open(P("garbage.mp3"), "wb").write(os.urandom(5000))
open(P("garbage.pdf"), "wb").write(os.urandom(5000))
os.makedirs(P("adir"), exist_ok=True)
print("samples ready in", out)
