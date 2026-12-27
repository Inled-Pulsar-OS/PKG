# Preview and viewer in Files: user guide

Select a file in Files and press the **Space bar**. A preview opens over the window. Press Space or Esc to close it.

## Open the viewer in its own window

In the preview header there is a **Maximize** button (four arrows). It opens the same document in a separate window.
Files stays usable: you can keep browsing, or open a second document. Close the viewer window when you are done.
If you changed something and did not save, the window asks before it closes.

## Open With

The two viewers are listed in **Open With** (context menu, and "Other..." chooser) as **PDF Viewer** and **Image Viewer**
for the types they open. They never replace the program you already use: only if you pick one with "Always Open With"
(or in System Settings, Default Applications) does it become the default.

## Toolbar tooltips

Hover any button (also the Quick Look header) and wait a moment: a tooltip names it and shows the shortcut,
for example "Fit to Window: Width (Ctrl+2), Height (Ctrl+3), Page (Ctrl+1)". The same text is the accessible name.

## PDF documents

| What | How |
|---|---|
| Move between pages | Scroll, or the arrow keys. The pill at the bottom shows "Page 2 of 5"; click it to type a page number. |
| Zoom | Ctrl and +, Ctrl and -, Ctrl and the mouse wheel, or pinch. |
| Fit | Fit Width, Fit Height or Fit Page, in the toolbar. |
| Search | The magnifier, or Ctrl+F. Enter jumps to the next match. |
| Select and copy text | Drag. Double click selects a word, triple click a line, Ctrl+A everything, Ctrl+C copies. |
| Highlight | Select text, choose a colour, press the highlighter. **Save** (Ctrl+S) writes the highlights into the PDF as standard annotations, so other PDF programs show them too. Undo with Ctrl+Z. |
| Remove a highlight | Click it (it gets an outline), then **Del** or the **Remove Highlight** button. Highlights made by other programs can be removed too. With nothing selected, the same button offers the **Eraser** (drag over highlights; Esc leaves), **Remove All Highlights on This Page...** and **...in the Document...**, both with confirmation. |
| Undo and redo | Ctrl+Z and Ctrl+Shift+Z (or Ctrl+Y). Everything stays undoable until you press Save; **Save** really removes the annotations from the PDF. |
| Rotate pages | Ctrl+R (right) or Ctrl+L (left). It is saved only if you press Save. |
| Slideshow | The play button: full screen, arrow keys change the page, Esc leaves. |
| Print | The printer button. Choose a printer, copies and one or two sides. |

## Images

Zoom and drag to move. Rotate and flip are in the toolbar. **Crop**: drag the corners of the frame, then choose
**Save a Copy** (new file next to the original, the original is untouched) or **Replace Original**, which asks for confirmation first.
The **Info** button shows size, date, camera and exposure.

Photos can contain the place where they were taken. Files shows a warning and **hides the coordinates** until you press
**Show Location**. Think twice before sharing such a photo.

## Text recognition (OCR)

Scanned documents and photos of text have no real text inside. Press **Recognise Text** (the sparkles button, or the
button in the banner Files shows for scanned PDFs). A soft multi-colour light runs over the page and its edge glows while it works; when it ends, a last sweep lights each line of
text, leaves a thin outline until you click, and a pill counts the words ("No text found" shakes gently). With "Reduce motion" the light
does not travel: glow and outlines just fade. It draws 30 frames a second only while it moves and nothing at rest. Afterwards you can select, copy and search the text like in any other document.

* It all happens on your computer. Nothing is sent anywhere.
* The language comes from your system language. To add more languages install the matching tesseract data package
  (for example `tesseract-data-fra` on Arch, `tesseract-ocr-fra` on Debian).
* The result is remembered in `~/.cache`, so opening the same file again is immediate.
* Recognition is a best guess: check numbers that matter.

## Keyboard summary

Space: open and close the preview. Ctrl+F: search. Ctrl+S: save. Ctrl+Z / Ctrl+Shift+Z: undo / redo. Ctrl+1, Ctrl+2, Ctrl+3: fit page, width, height. Del: remove the selected highlight. Ctrl+R / Ctrl+L: rotate. F: full screen
slideshow. Esc: close or leave a mode.

## Accessibility

Everything has a keyboard shortcut and a tooltip. The OCR animation respects "Reduce motion". Text selection colours keep
contrast in light and dark appearance.

## If something does not work

* "The viewer stopped working": the helper program crashed or took too long. Try again; the file is not changed.
* PDF protected with a password: Files tells you, but cannot open it yet.
* WebP, HEIC, TIFF and RAW images open in the plain preview, without crop or OCR.
