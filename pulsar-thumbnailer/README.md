# pulsar-thumbnailer

Universal thumbnail generator for Pulsar OS. Used by Finder, by the desktop-icons extension and, through
`/usr/share/thumbnailers/pulsar-thumbnailer.thumbnailer`, by Nautilus and any freedesktop-compliant app.

## CLI contract

```
pulsar-thumbnailer [-s SIZE] INPUT OUTPUT.png
pulsar-thumbnailer --cache [-s SIZE] INPUT
```

* `-s SIZE` (default 256, clamped to 16..2048). Output is an RGBA PNG, longest side <= SIZE, aspect preserved
  (raster images are never upscaled; covers/pages/vector images are drawn at SIZE).
* Exit 0 on success; non-zero and a message on stderr on failure (callers fall back to the icon).
* Never hangs: hard 20 s internal watchdog (children are killed), decode deadline 18 s. Memory is bounded
  (`RLIMIT_AS` 6 GiB, pixel caps, streaming down-scale for huge PNGs, scaled JPEG decode). Files are opened
  read-only; external helpers are started with `posix_spawn` and argument arrays (no shell).
* `--cache`: writes into `$XDG_CACHE_HOME` / `~/.cache/thumbnails/{normal,large,x-large,xx-large}/<md5(URI)>.png`
  (128/256/512/1024 px) with `Thumb::URI`, `Thumb::MTime`, `Thumb::Size`; prints the path on stdout; reuses a fresh
  one; on failure writes `fail/pulsar-thumbnailer/<md5>.png` and exits non-zero.
* `PULSAR_THUMBNAILER_NO_SOFFICE=1` disables the LibreOffice path (used by the tests).

## What is rendered

| Kind | How |
|---|---|
| jpg png gif bmp webp tiff ico svg(z) heic heif avif jxl psd exr hdr tga pnm jp2 icns qoi ... | libjpeg (scaled decode, EXIF orientation), libpng (streaming), librsvg, libheif, libjxl, FFmpeg, gdk-pixbuf, ImageMagick for exotic ones (xcf...) |
| RAW (cr2 cr3 nef arw dng orf rw2 raf pef ...) | LibRaw: embedded JPEG preview, else half-size demosaic |
| video (anything FFmpeg opens, sniffed by content) | embedded cover, else frame at ~10 % (1 s for short clips), skipping near-black frames; rotation + SAR applied |
| audio (mp3 m4a flac ogg opus wav wma aiff aac ac3 mka caf amr ...) | embedded cover (ID3/MP4/FLAC/Vorbis/attachments), else generated tile (hash colour, note glyph, title/artist) |
| PDF | poppler first page on white; encrypted -> lock page; damaged -> Ghostscript; huge pages clamped |
| Word: docx docm dotx dotm odt ott rtf doc dot | embedded thumbnail (if large enough) -> LibreOffice (optional) -> built-in first-page renderer |
| xlsx ods csv tsv pptx odp pages numbers key | embedded thumbnail -> LibreOffice -> simple table / slide render |
| text and source code | first lines in monospace on a white page |

### Built-in Word renderer (no LibreOffice needed)

docx: styles (inheritance, doc defaults, theme fonts), numbering (bullets/decimal/letters/roman), bold/italic/
underline/strike/colour/highlight/size/super-sub, alignment, indents, spacing, page size/margins from the first
section, tables (grid, spans, header shading, table-style borders), inline images (`word/media`), page/section
breaks end page 1. odt: same feature set via `content.xml`/`styles.xml`. rtf: control words, fonts, colours,
code pages, `\u` escapes, tables, PNG/JPEG pictures. Legacy `.doc` (OLE2): own CFB reader, FIB/piece table text
extraction, direct character formatting (bold/italic/size/colour) from CHPX, tables from cell marks.

Limits without LibreOffice: no headers/footers, text boxes, shapes, charts, floating layout, WMF/EMF images, field
results that are not stored as text, paragraph-style based formatting in legacy `.doc` (headings that are bold only
through a style), multi-paragraph table cells in `.doc`, right-to-left/complex scripts shaping beyond what Pango does,
and pagination is approximate (page 1 is cut where text reaches the bottom margin).

## Dependencies

Arch: `cairo pango glib2 gdk-pixbuf2 poppler-glib librsvg libheif libjxl libraw libjpeg-turbo libpng libzip libxml2 ffmpeg`
(optional: `libreoffice-fresh ghostscript imagemagick ttf-carlito ttf-caladea ttf-liberation`).
Debian: see `DEBIAN/control`.

## Build / test

```
cmake -S . -B build -G Ninja && cmake --build build && ctest --test-dir build --output-on-failure
```
`tests/run.sh BIN [WORKDIR]` generates samples (needs ffmpeg, ImageMagick, ghostscript, python3) and asserts size
bounds, non-blank output, orientation/aspect handling, robustness (empty/truncated/garbage files, 200 MP PNG,
odd file names, concurrency, hanging helper process) and the freedesktop cache behaviour.
