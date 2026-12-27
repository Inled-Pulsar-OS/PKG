# Files plugins: open and preview contract (version 1)

Normative. "MUST", "SHOULD" and "MAY" have their usual meaning. Design rationale is in
[files-preview-design.md](files-preview-design.md); a gentler tutorial is in
`pulsar-files/docs/plugin-developers.md`.

## 1. What a plugin is

A plugin tells Files how to **preview** and/or **open in a viewer** a set of file types. It has two parts:

1. a **manifest** (`<id>.plugin.json`) that declares types, capabilities, toolbar, shortcuts and limits;
2. a **provider**: either a built-in one compiled into Files (the internal plugins) or a **helper program** that
   Files starts in a sandbox for each document and talks to over a pipe.

A plugin never draws in Files' window and never runs inside the Files process. It produces pixels (page images), words with
boxes (text layer), metadata and small replies. Files draws, scrolls, zooms, selects and animates. That is what makes one
implementation serve both modes (section 6).

## 2. Manifest

Location: `/usr/share/pulsar-files/plugins/*.plugin.json` (system, installed by packages) and
`~/.local/share/pulsar-files/plugins/*.plugin.json` (user). User plugins can't replace a system plugin with the same `id`.

```json
{
  "api": 1,
  "id": "es.example.epub",
  "name": "EPUB reader",
  "version": "1.0.0",
  "mime": ["application/epub+zip"],
  "extensions": ["epub"],
  "capabilities": ["preview", "viewer"],
  "provider": { "type": "helper", "exec": "libexec/epub-helper" },
  "priority": 50,
  "limits": { "timeout_ms": 20000, "memory_mb": 1024, "cpu_s": 30, "max_file_mb": 512, "max_pages": 2000 },
  "toolbar": [
    { "id": "zoom-in",  "label": "Zoom In",  "icon": "zoom-in",  "shortcut": "Ctrl+Plus",  "group": "view" },
    { "id": "search",   "label": "Search",   "icon": "magnifier","shortcut": "Ctrl+F",     "group": "tools", "needs": "text" }
  ]
}
```

| Field | Rule |
|---|---|
| `api` | MUST be `1`. A manifest with a higher number is ignored and logged. |
| `id` | Reverse-DNS, `[a-z0-9.-]`, unique. |
| `mime`, `extensions` | At least one. MIME types are matched on the type Files detects (content first, name second). `type/*` wildcards are allowed. `inode/directory` is a valid type (folder preview). |
| `capabilities` | Any of `preview`, `viewer`, `edit`, `ocr`, `text`, `print`. See 3. |
| `provider.type` | `builtin` (only for plugins shipped with Files; value in `provider.name`) or `helper`. |
| `provider.exec` | Path relative to the manifest's directory's parent (the plugin prefix), no `..`. MUST be an absolute-path-free, executable regular file owned by root (system) or the user (user plugins). |
| `priority` | Higher wins when several plugins claim a type. Built-ins use 0 to 100; third parties SHOULD use 1 to 49 unless the user chooses otherwise in Files > Settings. |
| `limits` | Upper bounds the plugin asks for. Files clamps them to its own maximum (timeout 120 s, 4096 MiB, 120 s CPU, 4 GiB file). Missing values take the defaults: 15 s, 1024 MiB, 20 s CPU, 256 MiB file, 500 pages. |
| `toolbar` | Actions shown in viewer mode (section 6). Optional. |

Unknown fields MUST be ignored. A malformed manifest disables only that plugin.

## 3. Capabilities

| Capability | Meaning | Required requests |
|---|---|---|
| `preview` | Quick Look can show it (light mode). | `open`, `render` |
| `viewer` | It can fill its own window: zoom, tools, toolbar. | `open`, `render` |
| `text` | It provides a text layer, so selection, copy and search work. | `text` |
| `ocr` | Files MAY run OCR on its rendered pages (needs `tesseract`). The plugin does nothing; the capability only says that pages are images of text. | `render` |
| `edit` | It can save changes (annotations, rotation, crop). | `annots` | `{}` | `{pages:[{page,items:[{index,rects:[[x,y,w,h]...],color,text}]}]}`: the /Highlight annotations already in the file (page-normalised rects; `index` = position in the page's /Annots). |
| `apply` | `ops` (only `remove_highlight` matters) | `render_path` is set so later `render` calls draw the page without those highlights (empty list restores the original). |
| `save` |
| `print` | Pages can go to the printer. Files prints from a PDF the plugin exports. | `export-pdf` |

A plugin MUST NOT claim a capability it can't serve: Files shows the buttons that match the capabilities.

## 4. Helper protocol

The helper is started as `exec --pulsar-files-api=1`, with **stdin/stdout as the channel** (stderr goes to the log, at most 64 KiB kept).

* UTF-8 JSON, **one object per line**, at most 1 MiB per line. Anything else closes the session.
* Files sends requests `{ "id": <int>, "op": "...", ... }`; the helper replies with exactly one `{ "id": <same>, "ok": true, ... }` or
  `{ "id": ..., "ok": false, "error": "text for the user, one sentence" }`. Requests are answered in order.
* The helper's first line MUST be `{"hello": 1, "capabilities": [...], "name": "..."}`. Files waits for it for at most 5 s.
* Pixels and big data are never inlined: the helper writes a file **inside the scratch directory** (`$PULSAR_FILES_SCRATCH`)
  and names it in the reply. Files reads only files in that directory and ignores any other path.

| `op` | Request fields | Reply fields |
|---|---|---|
| `open` | `path`, `password` (optional) | `pages` (count), `page_sizes` (`[[w,h],...]`, in points, first 64 only plus `default_size`), `title`, `metadata` (flat string map), `needs_password` (bool), `has_text` (bool) |
| `render` | `page` (0-based), `scale` (1.0 = 72 dpi), `rotation` (0, 90, 180, 270), `max_pixels` | `file`, `format` (`"rgba"`: a raw `PFRG` file, see below, preferred because Files then needs no image decoder; or `"png"`, used for OCR), `width`, `height` |
| `text` | `page` | `words`: `[{"t":"word","x":0..1,"y":0..1,"w":0..1,"h":0..1,"line":n,"block":n}]`; boxes are relative to the **unrotated** page, top left origin |
| `save` | `ops`: list of `{"op":"highlight","page":n,"rects":[[x,y,w,h]...],"color":"#ffeb3b"}`, `{"op":"rotate","page":n,"degrees":90}`, `{"op":"crop","x":..,"y":..,"w":..,"h":..}` (plugin-defined set, declared in `save_ops` of `hello`; the PDF helper also takes `{"op":"remove_highlight","page":n,"index":i}` and `{"op":"remove_all_highlights","page":n}`, which delete only /Highlight annotations and their /Popup) | `file` (the new document, written in scratch). Files verifies it, then replaces the original atomically. |
| `export-pdf` | same `ops` as `save` (optional) | `file` (a PDF for printing, with pending edits applied) |
| `export-png` | same `ops` as `save` | `file` (image helper only: the edited image as PNG, for "Save a Copy") |
| `close` | none | `{}`; the helper exits. |

**`PFRG` raw pixel file**: 4 bytes `PFRG`, `uint32` width, `uint32` height (little endian), then `width*height*4` bytes of straight RGBA. Files checks that the size matches and
the pixel count is under the limit before reading, so no image decoder runs in the UI process.

Files sends `close` when the viewer or preview is dismissed, waits 2 s, then `SIGKILL`.

## 5. Sandbox (what Files enforces, not what the plugin may assume it has)

Files starts every helper like this and a plugin MUST work under it:

* **No network**: only `AF_UNIX` sockets; where the kernel allows it, also a new network namespace.
* `PR_SET_NO_NEW_PRIVS`; no `setuid` programs work.
* **Writes only in the scratch directory** (a fresh `0700` directory under `$XDG_RUNTIME_DIR`, removed on close) where Landlock exists
  (Linux 5.13+). Reading the document and system libraries is allowed.
* Resource limits from `limits` (`RLIMIT_AS`, `RLIMIT_CPU`, `RLIMIT_FSIZE`, `RLIMIT_NOFILE=64`, `RLIMIT_NPROC` for no forks beyond the helper's own children).
* Wall-clock timeout per request (`timeout_ms`): the helper is killed and the user sees "This file can't be previewed".
* Environment cleared except `PATH`, `LANG`, `PULSAR_FILES_SCRATCH`, `HOME` set to the scratch directory.
* Dies with Files (`PR_SET_PDEATHSIG`).

A crash, timeout or protocol violation shows an error placeholder; it never closes Files or the viewer window.
Passwords are never stored or logged.

## 6. Modes and toolbar

The same plugin serves two modes:

| | Preview | Viewer |
|---|---|---|
| Where | Inside Files, Quick Look (Space) | Own window (`pulsar-files --viewer <file>`), started by the **Maximize** button of the preview |
| UI | Content only, scroll, page indicator | Toolbar, zoom, fit modes, tools, shortcuts, status |
| Cost | At most the first 5 pages rendered at 110 dpi | Pages rendered when visible, at the zoom level |
| Process | Helper of Files | A new Files process, its own helper |

Files draws a standard toolbar from the plugin's `toolbar` plus the buttons its capabilities imply:

| Action `id` | Builds in | Notes |
|---|---|---|
| `zoom-in`, `zoom-out`, `zoom-fit-width`, `zoom-fit-height`, `zoom-fit-page`, `zoom-actual` | Files | `Ctrl+Plus`, `Ctrl+Minus`, `Ctrl+0`, and so on |
| `rotate-left`, `rotate-right` | Files (view); saved through `save` if `edit` | `Ctrl+L`, `Ctrl+R` |
| `search` | Files, needs `text` | `Ctrl+F` |
| `ocr` | Files, needs `ocr` | |
| `print` | Files, needs `print` | `Ctrl+P` |
| `slideshow` | Files | `F5` or `Ctrl+Alt+P`; arrows move, Escape leaves |
| custom id | plugin | Reported to the helper as `{"op":"action","id":...}`; only `save` ops can change the file |

Each action has `id`, `label` (English, translated by the Files catalogue or the plugin's own `po/`), `icon` (a Files icon name),
`shortcut`, `group` (`view`, `tools`, `file`) and an optional `needs` (`text`, `edit`, `ocr`).

## 7. Accessibility

* Every toolbar action has an accessible name (`label`) and a tooltip with its shortcut; keyboard: `Tab` moves between tools, `Enter`/`Space` activates.
* Viewers MUST be fully usable without a pointer: zoom, page change and search have shortcuts; the text layer is reachable through search.
* Colours: highlight colours are always paired with a name ("Yellow"), not only a swatch. Contrast follows the theme in light and dark.
* Motion: animations (OCR sweep, slide transitions) are replaced by static states when the desktop asks for reduced motion.
* Text that was recognised by OCR is marked "recognised text" in the status line because it can contain mistakes.

## 8. Resource limits (summary)

Per request: `timeout_ms`; per helper: memory, CPU, file size, open files, pages. Files also caps: a PNG reply at 64 MP, a text reply at 200 000 words,
a scratch directory at 1 GiB, three helpers at once for previews and one per viewer window. Limits that are hit are reported as errors to the user, never ignored.

## 9. Packaging and installing a third-party plugin

A plugin is an ordinary package (or a folder in the user's home) with this layout:

```
/usr/share/pulsar-files/plugins/es.example.epub.plugin.json
/usr/lib/pulsar-files/plugins/es.example.epub/libexec/epub-helper     (helper, 0755, root)
/usr/share/pulsar-files/plugins/es.example.epub/po/...                (optional translations)
```

`provider.exec` is relative to `/usr/lib/pulsar-files/plugins/<id>/` (system) or `~/.local/lib/pulsar-files/plugins/<id>/` (user).
Arch: a normal PKGBUILD that `depends=('pulsar-files>=<version with api 1>')`. Debian: `Depends: pulsar-files (>= ...)`. Nothing to register:
Files rescans the folders when it starts and when a viewer opens. `pulsar-files --list-plugins` prints what it found and why a manifest was rejected.
Installing a plugin does not change the default application of the file type: the plugin only decides what Space and the viewer show.

## 10. Internal plugins and their state

| Plugin id | Types | Capabilities | Provider |
|---|---|---|---|
| `es.inled.files.text` | `text/*`, code, `application/json`, ... | preview, viewer (planned), text | builtin |
| `es.inled.files.markdown` | `text/markdown` | preview | builtin (shows source until a renderer exists) |
| `es.inled.files.code` | source files | preview | builtin |
| `es.inled.files.image` | `image/*` | preview, viewer, edit, ocr, text | helper `pulsar-files-imgtool` |
| `es.inled.files.pdf` | `application/pdf` | preview, viewer, edit, text, ocr, print | helper `pulsar-files-pdftool` (libqpdf) with `pdftoppm` / `pdftotext` |
| `es.inled.files.media` | audio, video | preview | builtin, uses Player's `uikit::MediaPlayer` |
| `es.inled.files.folder` | `inode/directory` | preview | builtin |
| `es.inled.files.archive` | zip, tar, 7z, ... | preview | builtin (libarchive) |

The exact implementation status of each row is in the "Implementation status" section of
[files-preview-design.md](files-preview-design.md).

## Open With: the viewers as applications

Files ships `pulsar-files-viewer-pdf.desktop` and `pulsar-files-viewer-image.desktop` (`Exec=pulsar-files --viewer %f`, `NoDisplay` false so GIO,
GNOME and Files' own list show them). Their `MimeType=` equals the plugin MIME lists (a test checks it). `X-Pulsar-ExactTypesOnly=true` keeps
Files from suggesting them as "similar" for other types or in "Other Applications". No `mimeapps.list` default is installed: until the user
chooses one, the first application listed for the type (`g_app_info_get_all_for_type` order) may still decide the default in other desktops.
