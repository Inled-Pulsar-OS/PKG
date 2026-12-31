# Plan: idle bar and mode buttons (Idle, IdleModes)

Goal: `Idle`, `IdleModes` and the reveal between them use the theme's Liquid Glass.
Scope is visual only: no behaviour changes.
The glass to match is the shell's (dock, Control Center), drawn by `Pulsar-Liquid-Glass`.
Keep the name "Search Hub" and the icons in `data/icons/mode-*-symbolic.svg`.
Panel layout is covered by [search-hub-glass-plan.md](search-hub-glass-plan.md).

## Reference

Local images, not committed: `~/Pictures/spotlight/idle.png`, `idle-btn.png`, `search-1.webp`.

| Item | Reference |
|---|---|
| Idle | One full capsule: magnifier and placeholder, nothing else |
| IdleModes | Shorter capsule plus 4 circles: Applications, Files, Actions, Clipboard |
| Sizes | Circle diameter is about the capsule height, gap about 10 to 12 px |
| Width | Total width is the same in both states |
| Material | Bright, see-through glass, thin light rim, soft shadow |
| Text | Regular weight, dimmed, about 25 px in a 62 px capsule |
| Shortcuts | Cmd+1 to Cmd+4 ([Apple](https://support.apple.com/guide/mac-help/search-with-spotlight-mchlp1008/mac)) |
| Reveal | Pointer movement ([iDownloadBlog](https://www.idownloadblog.com/2025/08/06/how-to-use-new-spotlight-search-mac/)) |

No source found describes the reveal animation or its timing.

## Current state

| Item | Now | Gap |
|---|---|---|
| Open in `Idle`, reveal the circles | Done, commit `121e5a5a` | None |
| Sizes: 740 wide, 60 px circles, 12 px gap | Done | None |
| Pill corner radius | 22 px (`idle.css`, `shapes()`) | Full capsule |
| Glass per shape | Works in the VM, uncommitted | Darker than the dock, inner frame about 10 px inside each edge |
| Rim light | Off for all app windows | Missing |
| Light mode | CSS tint exists, extension tint is black 10% | Darker than reference |
| Buttons appearing | CSS slides, glass appears after the slide ends | Glass pops in |

## Steps

Each step ends with screenshots in the VM, light and dark, over a photo wallpaper.

### 0. Verify per-shape glass

- Log out and in, then open Search Hub and press Tab.
- Check: gaps are sharp, pill and circles have glass, the Panel has one surface.
- Commit both repos: `PKG` and `Pulsar-Liquid-Glass` (branch `feat/search-hub-shape-glass`).

### 1. Full capsule

- `data/idle.css`: `.spotlight-main` radius 999px in `.idle`.
- `src/ui/window.rs`, `shapes()`: no fixed radius for the idle pill (half the height).
- Test: the radius `shapes()` reports for each layout state.

### 2. Glass material

- Compare side by side with the dock and Control Center over the same wallpaper.
- `Pulsar-Liquid-Glass`: give the Search Hub glass the same rim light, tint, blur and saturation.
- Same values for the pill and every circle, light and dark.
- `data/idle.css`: remove fill, border and shadow that cover or double the glass.
- Keep text and icon contrast readable.
- Edit `dist/applicationManager.js` and `src/applicationManager.ts` together.
- NEVER run `npm run build` into `dist/`: `dist/` is newer than `src/`.

### 3. Reveal

- `shapes()`: report the circles during the slide, clipped to the revealed width.
- The glass of each circle and the shrinking pill follows the widgets frame by frame.
- Done when a screen recording shows the same glass at the start, middle and end.

### 4. Text and icons

- `data/idle.css`: check placeholder size, weight and dimming against `idle.png`.
- Check icon size inside the circles against `idle-btn.png`.

## Risks

- Glass over a flat background looks like plain tint: judge only over a photo.
- A new extension with an old Search Hub reads the blur inset as the radius: release both together.
- Every extension change needs a logout in the VM.
