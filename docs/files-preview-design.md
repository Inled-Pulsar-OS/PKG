# Files: preview, viewers and Applications (design)

Status: design for the work started in December 2026. The normative contract for plugins is
[files-plugins.md](files-plugins.md). This page records what the code did before, what we decided and why.

## 1. What existed (inventory, F0)

Everything lives in `pulsar-files/` (C++ over `pulsar-uikit`; `pulsar-files/AGENTS.md` explains why it is not `nautilus/`).

| Piece | Where | State before this work |
|---|---|---|
| Quick Look (Space) | `panels.cpp`, class `QuickLookView` (about 1300 lines, a centred popup) | One class draws everything: video and audio (`uikit::MediaPlayer`), images and animated images, PDF (pages from `pdftoppm -r 110`, first 100 pages, in `/tmp`), text, archives (libarchive), folders. No plugin concept: the type is a chain of `if (e.kind == ...)` in `setEntry()`. The header has a close dot and an "Open" button only. |
| Thumbnails | `preview_cache.cpp` | Shared thumbnailer plus `pdftoppm` for PDF. |
| Column preview | `views.cpp`, `PreviewPaneView` | Small preview for the Columns view. |
| MIME and "Open With" | `applications.cpp` | Desktop Entries, `mimeapps.list`, launching. Parses `.desktop` only; no package, Flatpak or uninstall knowledge. |
| Sidebar "Applications" | `main.cpp` (`applications://pulsar`) | Spawns the separate program `pulsar-apps-viewer`. |
| Demo and screenshot hooks | `main.cpp`, `UIKIT_DEMO=quicklook,...` | Used for the headless tests. |

### The "app viewer"

It is `pulsar-apps-viewer`, a 460-line GTK4/Adwaita Python script in the package **`pulsar-dmg-viewer`**
(sources in `pulsar-dmg-viewer/usr/bin/`, desktop entry `pulsar-dmg-viewer/usr/share/applications/`). It is **not** a viewer of
the system's installed programs: it lists the macOS `.app` bundles found in `~/Applications` and `/Applications`
(icon extracted from the bundle's `.icns`, name from `Info.plist`), opens them with `pulsar-appexec` (Reef runtime) and can
"uninstall" them (trash, or `pkexec rm -rf` for `/Applications`). The same package also ships `pulsar-dmg-viewer`
(opens `.dmg` images), `pulsar-appexec` and `pulsar-runtime-downloader`; those stay. Only `pulsar-apps-viewer` and its
desktop entry are retired.

## 2. Decisions

### 2.1 One implementation, two modes

A viewer is a *plugin* (see the spec). A plugin's view is a normal uikit widget that gets a `Mode`:

* `Mode::Preview`: light. Shown inside Quick Look. Only what is needed to look: pages, scroll, page indicator. No toolbar.
* `Mode::Viewer`: full. Shown in its own window. Same class, same renderer, same caches; it adds the toolbar the plugin declares,
  zoom, tools, shortcuts.

The **Maximize** button in Quick Look does not stretch the popup: it starts `pulsar-files --viewer <path>`, a **separate process
and window**, then closes the preview. Files stays usable, and a crash of the viewer cannot take the file manager down. The
viewer window is the same binary (one `main`, one packaging unit) in a different entry mode.

### 2.2 Isolation (why helper processes)

PDF and image parsers are the classic attack surface of a file manager that previews on one keypress. So:

* Parsing and rendering never run in the UI process. Each document is served by a **helper process** (poppler's
  `pdftoppm`/`pdftotext`, our `pulsar-files-pdftool` on libqpdf, our `pulsar-files-imgtool`, `tesseract`).
* Helpers start through `sandbox.cpp`: no network (seccomp filter that only lets `AF_UNIX` sockets, plus a new network
  namespace when the kernel allows it), `PR_SET_NO_NEW_PRIVS`, `RLIMIT_AS`, `RLIMIT_CPU`, `RLIMIT_FSIZE`, `RLIMIT_NOFILE`,
  a wall-clock timeout, output size caps, writes limited to a scratch directory with Landlock where the kernel has it,
  and `PDEATHSIG` so they never outlive Files.
* The UI only receives **pixels** (PNG files in the scratch directory), **word boxes** and small JSON replies.

We rejected an in-process plugin ABI (shared objects loaded into Files): a plugin bug or a hostile document would own the
user's session, and `dlopen` plugins can't be limited. We also rejected one long-lived "renderer daemon": per-document
helpers give per-document limits and crash isolation, and cost a few milliseconds at start.

### 2.3 Back ends and licences

| Need | Choice | Why |
|---|---|---|
| Render PDF pages, extract text with coordinates | `pdftoppm`, `pdftotext -bbox-layout` (poppler-utils / `poppler`), run as separate programs | Already a dependency of the thumbnailer. GPL, so it is **executed, never linked**: the Files binary carries no GPL code from poppler. |
| Write annotations and rotation | `pulsar-files-pdftool` linked to **libqpdf** (Apache-2.0 on qpdf 11+) | Standard annotations (`/Subtype /Highlight` with `/QuadPoints`), incremental-safe rewrite, no GPL. Not Python: nothing new to ship. |
| OCR | `tesseract` (Apache-2.0) + `tesseract-data-*` | Local only. TSV output gives word boxes. |
| Printing | CUPS client tools (`lp`, `lpstat`), Apache-2.0 with the CUPS exception | The system print queue; our own small dialog collects printer, copies, range, sides. |
| Image decode/crop/EXIF | `stb_image` / `stb_image_write` (public domain, vendored in `third_party/`) inside `pulsar-files-imgtool`; own bounded EXIF reader | No new library; decoding happens in the helper. |

Rejected: **MuPDF** (AGPL: not acceptable in a MIT/GPL-mixed system without making that explicit), **poppler-glib /
poppler-qt** (GPL, would be linked into the UI process), **pikepdf** (Python, MPL-2.0: a new runtime for one feature).

Note: `pulsar-files` itself is declared GPL-3.0-only in its PKGBUILD, so even poppler linking would be licence-compatible; the reason for
execution instead of linking is isolation, not licensing.

### 2.4 Text layer (one mechanism for PDF and OCR)

Both a text PDF (`pdftotext -bbox-layout`) and an OCR run (`tesseract ... tsv`) produce the same structure: a list of words with a
box, in page space normalised to 0..1, plus line and block ids. `TextLayer` (in `text_layer.cpp`) implements selection by drag,
double-click word, triple-click line, "select all", copy text, and search with highlights. It draws nothing for the text itself:
the page image stays as is, and the selection is painted over it. This is the "invisible text layer" that makes an image behave like a document.

### 2.5 OCR

* Run on demand (button, or automatically for a PDF page with no text layer), never on open.
* Rasterise (PDF page) then `tesseract` in the sandbox: 60 s CPU, 2 GiB, one thread (`OMP_THREAD_LIMIT=1`), so the UI never competes for cores.
* Languages: the user's locale first, English as a fallback, restricted to the traineddata that is installed; the user can pick another set.
* Cache: `~/.cache/pulsar-files/ocr/<sha256 of the pixels>-<langs>-<engine>.tsv`, size-capped.
* Animation: while it runs, a luminous sweep and a soft multi-colour glow on the image edge. Cheap (a handful of gradient quads, drawn only
  while analysing). With reduce motion (`uikit::reducedMotion()`) it becomes a static soft glow with a "Recognising text..." label.

### 2.6 Applications folder

"Applications" in the sidebar stops launching an external program and opens a **virtual location** `applications://` inside Files,
shown as an icon grid (reusing the Icons view look). It lists:

1. installed desktop applications (`.desktop` files, with the package that owns each),
2. Flatpak applications (when `flatpak` exists),
3. macOS `.app` bundles in `~/Applications` and `/Applications` (what the retired viewer showed).

Context menu: Open, Get Info, Show Package / Files, Uninstall, Add to Dock, Copy Path. Uninstall goes through a backend per origin
(pacman or apt through polkit, `flatpak uninstall`, trash for `.app`), behind a protected list of essential packages with the
reason shown. Backends are plain command lines behind an interface, so tests use fake backends and never touch the host.

AppInstall (the store, `appinstall-gui`) keeps **discover and install**; Files' Applications **manages what is installed**. The folder
has a "Find more in AppInstall" entry that launches it.

## 3. Phases

| Phase | Content |
|---|---|
| F0 | This inventory and design. |
| F1 | Plugin spec, sandbox runner, plugin registry (built-in plus manifests), Quick Look routes to plugins, Maximize opens a separate viewer window. |
| F2 | Image viewer: zoom, drag, rotate, flip, crop and save, metadata with the GPS privacy warning. |
| F3 | OCR with tesseract, animation, text layer selection. |
| F4 | PDF viewer: zoom, fit modes, page jump, highlights saved to the file, slides, print, rotate, search, scanned PDFs through OCR. |
| F5 | Applications folder, uninstall, retire `pulsar-apps-viewer`. |
| F6 | Packaging (Arch and Debian), translations, accessibility pass, user and developer docs. |

## 4. Implementation status (what exists and what does not)

Honest list, checked by tests and headless screenshots (light and dark). Nothing here was tried on the real Pulsar shell or with a real printer.

| Area | State |
|---|---|
| Sandbox (`sandbox.cpp`) | Done and tested: seccomp (no sockets), no-new-privs, Landlock, user and net namespace when allowed, rlimits, timeout, scrubbed environment. No PDEATHSIG for helpers (Linux ties it to the forking thread); they exit when stdin closes. |
| Plugin registry | Built-in `pdf` and `image` plugins plus scan of `*.plugin.json` manifests with clamped limits and rejection rules; a third-party helper is tested through the sandbox. `pulsar-files --list-plugins` prints them. |
| PDF plugin | Render, text layer, search, highlights saved as standard `/Highlight` annotations (re-read by qpdf, poppler), page rotation, print through CUPS `lp`, slideshow, scanned detection plus OCR. Password-protected PDFs show a message only (no prompt yet). Pages after the 64th use the default size until rendered. |
| Image plugin | PNG, JPEG, BMP, TGA (stb). Zoom, pan, rotate, flip, crop (Save a Copy or Replace Original with confirmation), EXIF panel, GPS hidden until shown. WebP, HEIC, TIFF, RAW and animated GIF/WebP are not handled by the viewer: Quick Look keeps its older code path for them. |
| OCR | tesseract child process under limits, TSV words, cache in `~/.cache`, language from the locale (`PULSAR_FILES_OCR_LANGS` or setting `ocr.languages` override). Tested on this machine only with the `afr` model (the only one installed here), with exact numeric recognition. |
| Text layer | Drag, double click word, triple click line, select all, copy, search. No "Translate" or "Search Hub" action in the context menu (not done). |
| Other previews | Text, Markdown, code, audio and video (Player), folders and archives still use the previous Quick Look code, not manifest plugins. They follow the same look and keys but are not isolated in a helper. |
| Applications | See [files-applications.md](files-applications.md). |
| Maximize | The header button starts `pulsar-files --viewer <file>` as a separate process (own window, Files stays usable). The launch itself is not exercised in the headless run (it would open a window); the viewer process is run directly. |
