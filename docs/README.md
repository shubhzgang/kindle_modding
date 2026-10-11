# Kindle Paperwhite 11th gen (5.18.5.0.1) — Saved Docs

Crawled 2026-10-11 from https://kindlemodding.org. HTML snapshots in this folder.

Your device: PW 11th gen, FW 5.18.5.0.1 → **FW >= 5.16.3 → use `kindlehf`**
(`arm-kindlehf-linux-gnueabihf`). `kindlepw2` is legacy only.

## Jailbreak (do first, before dev)

1. `jailbreak/prevent-auto-update.html` — **Fill storage to 50-90 MB free first!**
   11th gen uses MTP, so manual dummy files (not Filler.sh).
   Delete any `update*.bin`, Airplane Mode ON.
2. `jailbreak/WinterBreak2.html` — your jailbreak for new FW:
   `wb2.zip` → Kindle root → Eject → WiFi → Experimental Browser →
   `https://penguins184.xyz/wb2` → Jailbreak button.
3. `jailbreak/whats-next.html` + `jailbreak/installing-homebrew.html` —
   Hotfix, KUAL/MRPI, block OTA, KOReader, scriptlets.
4. `jailbreak/jailbreak-faq.html` — troubleshooting.
5. `models-table.html` — confirm 11th-gen PW model.

## Building apps like standalone-calculator

- `kindle-dev-index.html` — hub: native C/C++ + Meson.
- `kindle-sdk.html` — `git clone --recursive kindle-sdk && ./gen-sdk.sh kindlehf`
  Only needed for GTK/lipc. Console apps (your standalone calculator) skip it.
- `gtk-tutorial/prerequisites.html` — `kindlehf` toolchain (use prebuilt
  koreader/koxtoolchain, not 30-min build), `meson`, `gtk2`.
- `gtk-tutorial/setting-up.html` — template: `meson.build` + `meson.options`
  (`kindle_root_dir`), `dependency('gtk+-2.0')`, `-static-libstdc++`,
  `meson setup --cross-file ~/x-tools/.../meson-crosscompile.txt builddir-kindlehf`.
- `gtk-tutorial/kindle-considerations.html` + `awesome-window-manager.html` —
  Window title **must** be `L:A_N:application_ID:<reverse.dns>_PC:T`
  (your calculator already does `org.kindlemodding.calculator_PC:T`).
  Layers `A`/`D`, `PC: T/S/B/N`, `ID`, `O`, `M`, `RKB`.
- `scriptlets.html` — **easiest distribution for your use case:**
  any `.sh` in `/mnt/us/documents` shows as a book. Header:
  `#!/bin/sh / # Name: / # Author: / # Icon: / # DontUseFBInk / # UseHooks`
  Example: `documents/calc.sh -> /mnt/us/calculator-sdk`.
- `kpm/index.html` + `kpm/kpm-creating-a-package.html` — proper packages:
  `kpm-helper.py package init/pack`, `manifest.json`
  (`supported_platforms: ["kindlehf"]`), hooks
  `install.sh / launch.sh / uninstall.sh`. Use when outgrowing scriptlets.

## Suggested next apps (console-first, no SDK)

Framebuffer/input demos, todo/notes,Pomodoro timer, unit converter —
all reuse `standalone-calculator` pattern: koxtoolchain `kindlehf` + Meson
cross + scriptlet launcher. Add GTK/KUAL only later.
