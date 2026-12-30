# Kindle modding: agent notes

Native apps for a jailbroken Kindle Paperwhite 11th gen. The main app is the GTK
calculator in `calculator-sdk/`, opened on the Kindle by tapping `calc-sdk.sh` in the library.

State below was checked on 2026-12-30 by reading the repo and the Kindle over USB, and by
test-building the calculator. Items marked (untested) were not.

## Device

- Firmware 5.18.5.0.1, so the build target is always `kindlehf` (`kindlepw2` is for FW < 5.16.3).
- Over USB it appears as mass storage: vfat, label `Kindle`. (`docs/README.md` says MTP; that is
  not what this device does.)
- The USB drive root is `/mnt/us` on the Kindle.
- Installed homebrew: KUAL extensions, MRInstaller, KOReader v2025.08, KindleForge, usbnetlite.

## How the calculator launches

1. Any `.sh` in `/mnt/us/documents` shows up in the library as a tappable item (a "scriptlet",
   see `docs/scriptlets.html`).
2. `documents/calc-sdk.sh` runs `/mnt/us/calculator-sdk` in the foreground on `DISPLAY=:0`.
3. The binary uses the Kindle's own GTK2. Its `Exit` button ends it.

The repo copies of the launchers are `calc-sdk.sh`, `quotes.sh` and `clock.sh` in the root. If you edit one,
copy it to `documents/` on the Kindle.

To debug a launch, read `calc-sdk.log` in the drive root. It is overwritten on every launch and
should end with `Exit code: 0`.

## Files on the Kindle

| Path (from USB root) | What it is |
|---|---|
| `calculator-sdk` | The live calculator. Identical to `calculator-sdk/builddir-kindlehf/calculator-sdk` |
| `documents/calc-sdk.sh` | Its launcher. Identical to `calc-sdk.sh` in the repo root |
| `kindle-quotes`, `documents/quotes.sh`, `quotes.log` | Daily quote app, same launch pattern. Binary matches the local build, launcher matches `quotes.sh` in the repo root |
| `kindle-clock`, `documents/clock.sh`, `clock.log`, `kindle-clock.conf`, `pomodoro-stats.csv`, `habits.csv`, `habit-log.csv` | Clock app, same launch pattern. The `.conf` holds its saved settings, the `.csv` files the user's Pomodoro history and habits: do not overwrite or delete them. In `habit-log.csv` the last line for a habit and day counts |
| `koreader/plugins/calculator.koplugin/` | KOReader version. Identical to `koreader-calculator/` |
| `kindle-helloworld`, `random_number_display.sh` | Early tests |
| `documents/calculator-sdk.elf`, `documents/helloworld.elf` | Unused copies of the binaries |
| `kindle-calculator-x86_64` | PC build, cannot run on the Kindle |
| `calculator.html`, `calc.log` | Leftovers from an earlier HTML fallback |

## Repo layout

| Path | Status |
|---|---|
| `calculator-sdk/` | **Current calculator.** All code is in `src/main.cpp`. Supports `+ - = C Exit` |
| `kindle-calculator/` | Older version, same code without the `Exit` button. Never built for the Kindle |
| `kindle-quotes/` | GTK app; fetches a quote by running `curl` |
| `kindle-clock/` | GTK desk clock with month calendar, habit tracker, Pomodoro timer and stopwatch, meant to stay on. Laid out for the Kindle held sideways, right side down |
| `koreader-calculator/` | KOReader plugin in Lua |
| `helloworld/`, `gtk-helloworld/` | Minimal samples |
| `standalone-calculator/`, `toolchain/` | Empty and untracked, though `docs/README.md` mentions the first |
| `kindle-sdk/` | Upstream SDK clone, gitignored |
| `docs/` | Saved kindlemodding.org pages. Check here before searching the web |

`builddir/` is the PC build and `builddir-kindlehf/` is the Kindle build. Both are gitignored.

## Build

The toolchain (GCC 14.4) and the SDK with GTK2 are already installed in
`~/x-tools/arm-kindlehf-linux-gnueabihf/`. Do not re-run `setup.sh` unless they are missing:
it overwrites the SDK's cross file.

```bash
# For the Kindle, from the repo root
meson compile -C calculator-sdk/builddir-kindlehf
file calculator-sdk/builddir-kindlehf/calculator-sdk   # must say: ELF 32-bit ... ARM

# If builddir-kindlehf does not exist yet
meson setup --cross-file ~/x-tools/arm-kindlehf-linux-gnueabihf/meson-crosscompile.txt \
  calculator-sdk/builddir-kindlehf calculator-sdk

# For the PC, to try the UI quickly (falls back to GTK3)
meson compile -C calculator-sdk/builddir && ./calculator-sdk/builddir/calculator-sdk
```

## Deploy over USB

```bash
udisksctl mount -b /dev/disk/by-label/Kindle     # skip if already mounted
cp calculator-sdk/builddir-kindlehf/calculator-sdk "/run/media/$USER/Kindle/"
udisksctl unmount -b /dev/disk/by-label/Kindle   # flushes writes
```

Then eject or unplug the Kindle and tap `calc-sdk` in the library. The launcher only needs
copying again if it changes.

SSH (untested): usbnetlite is configured for `192.168.15.244`, port 22, with Wi-Fi SSH enabled.
Settings are in `usbnetlite/etc/config` on the Kindle; it holds a password, so do not copy it here.

## Gotchas

- `scripts/build.sh kindlehf calculator-sdk` compiles fine but then exits 2, because it looks for
  output named `kindle-*`. Use the meson commands above.
- `scripts/deploy.sh` only supports `helloworld` and `gtk-helloworld`, and needs SSH.
- The Kindle build is GTK2 and the PC build is GTK3. Code must compile on both (see `make_hbox` and
  `make_vbox`). The larger fonts are inside `#if GTK_MAJOR_VERSION >= 3`, so they do **not** apply
  on the Kindle, and the PC build is not a reliable preview of its look.
- The Kindle really has GTK 2.20 and glib 2.29. The SDK headers and `.pc` files claim newer versions,
  so a newer function can compile and then fail at link time.
- For text sizes that work on both GTK versions, use Pango markup with pixel sizes, as
  `kindle-clock/src/main.cpp` does.
- `clock.sh` sets `preventScreenSaver` on `com.lab126.powerd` to 1 while the clock runs and back to
  0 on exit. If the script is killed the Kindle may stay awake; run the clock and exit it to reset.
- Rotation: `O:R` in the window title turns the app sideways for a Kindle standing on its right side.
  `O:L` is for standing on its left side (seen on the device; the comments in the firmware's
  `lab126_orientation.lua` suggest the reverse). Without `O` an app is portrait only.
- Front light: `lipc-get-prop` / `lipc-set-prop -i` on `com.lab126.powerd`, properties `flIntensity`,
  `flMaxIntensity` and `flAuto`. The clock's alert changes it and then restores it.
- The user's habit names are private. They live only in `habits.csv` on the Kindle; keep them out of the repo.
- To preview without the device: `kindle-sdk/cache/*/firmware_1/rootfs.img` is a full Kindle 5.16.3
  filesystem. Extract it with `debugfs rdump`, unsquash `usr/java/lib/fonts.sqsh` to
  `usr/java/lib/fonts`, then chroot into it with a static `qemu-arm` under Xvfb at 1236x1648
  (1648x1236 for sideways apps).
- The window title `L:A_N:application_ID:org.kindlemodding.calculator_PC:T` is an instruction to
  the Kindle's window manager, not a label. Keep the format; see `docs/awesome-window-manager.html`.
- Keep `-static-libstdc++`: the toolchain's libstdc++ is newer than the Kindle's.
- The Kindle also holds personal books and notes. Touch only the files listed above, and leave
  `system/`, `extensions/` and `usbnetlite/` alone unless asked.
