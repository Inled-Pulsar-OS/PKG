# Pulsar OS changes to Isle

Isle is © zickrian, GPL-3.0-or-later (see `LICENSE`), https://github.com/zickrian/isle.
This directory holds the GNOME Shell extension of upstream commit `214af1e` (v1.9.0) with these changes;
the service `isled` and `isle-shelf` are built from upstream's source unchanged (see
`arch/pkgbuilds/pulsaros-isle/PKGBUILD`).

- **AI assistant removed, Sayri instead.** The ✦ button of the open island, the top-bar sparkle and the
  assistant shortcut (`voice-shortcut`) open Sayri (`sayri.desktop`, `sayri --launch-ui`). Isle's own voice
  assistant never runs (`_voiceBound` is always false); its code in `src/voice.js`, `src/chat.js`, `src/bot*.js`
  is left in place (dormant) to keep the diff to upstream small. The Settings page "Assistant" is now "Sayri".
- **FlyDrop instead of phone sharing.** The Shelf's "Phone" button (Isle's own QR/HTTP sharing) is now
  "FlyDrop": it opens FlyDrop (`es.pulsaros.FlyDrop` `SendFilesUI`) with the Shelf's files, or its send page
  if the Shelf is empty. (Upstream has no LocalSend.)
- `check-updates` defaults to off: updates come with the Pulsar OS packages.
