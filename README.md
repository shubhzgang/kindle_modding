# Kindle Paperwhite 11th Gen — Native Helloworld Pipeline

Minimal **Meson + koxtoolchain** pipeline to build a native ARM binary for your **Kindle Paperwhite 11th gen (2021)**.

Based on docs from **https://kindlemodding.org** — uses prebuilt `koxtoolchain` + optional `kindle-sdk`.

> Your 11th-gen Paperwhite is **FW >= 5.16.3** in most cases → use `kindlehf`. If your FW is `<5.16.3` (older jailbreak), use `kindlepw2`. Check on Kindle: `Settings → Device Options → Device Info`.

## Quick start (TL;DR)

```bash
# 1) One-time setup - downloads prebuilt toolchain, generates meson cross file
./setup.sh kindlehf
# (for older FW fallback): ./setup.sh kindlepw2

# 2) Build console helloworld natively (sanity test on your PC)
./scripts/build.sh native helloworld
./helloworld/builddir/kindle-helloworld
# -> Hello Kindle! Paperwhite 11th gen

# 3) Cross-compile for Kindle (ARM)
./scripts/build.sh kindlehf helloworld
file helloworld/builddir-kindlehf/kindle-helloworld
# -> ELF 32-bit LSB executable, ARM, EABI5 version 1 (SYSV)

# 4) Deploy to jailbroken Kindle (SSH over USBNetwork)
./scripts/deploy.sh kindlehf 192.168.15.244 helloworld
ssh root@192.168.15.244 /mnt/us/kindle-helloworld
```

No 30-minute toolchain build — uses `koreader/koxtoolchain` **prebuilt release** `2026.08` tarballs (~200MB).

## Prereqs

* **Jailbroken Kindle** (required to run native binaries). See [KindleModding jailbreak wizard](https://kindlemodding.org/jailbreak-wizard.html). For 11th-gen PW, typical path is **WinterBreak** / **WinterBreak2** depending on FW.
* Linux (Arch/Debian/Ubuntu) or WSL2, with:

```bash
# Arch
sudo pacman -S base-devel curl git meson zstd
# Debian/Ubuntu
sudo apt-get install build-essential curl git meson zstd file

# Optional, only for GTK SDK:
# Arch: sudo pacman -S libarchive nettle
# Debian: sudo apt-get install libarchive-dev nettle-dev
```

Host verified: Arch `meson 1.12.0`, `gcc 16.2.1`, `zstd 1.5.7`.

## Directory layout

```
.
├── setup.sh                     # downloads toolchain + writes meson-crosscompile.txt
├── helloworld/                  # minimal console app (works WITHOUT full SDK)
│   ├── src/main.c
│   ├── meson.build
│   └── meson.options
├── gtk-helloworld/              # GUI example (needs full SDK for gtk+-2.0)
│   ├── src/main.cpp
│   ├── src/include/
│   ├── meson.build
│   └── meson.options
├── scripts/
│   ├── build.sh                 # wrapper: meson setup/compile
│   └── deploy.sh                # scp + ssh to Kindle
└── toolchain/
```

## Details: Targets

| target | triplet | FW | when to use |
|--------|---------|----|-------------|
| `kindlehf` | `arm-kindlehf-linux-gnueabihf` | FW >=5.16.3 | **Default for 11th gen in 2025+**, modern glibc, `armhf` |
| `kindlepw2` | `arm-kindlepw2-linux-gnueabi` | FW <5.16.3 | Legacy, if you stayed on old FW or used `kindlepw2` jailbreak |

Both trilets are prebuilt; you can install both side-by-side in `~/x-tools/`.

## Setup script explained

`./setup.sh [kindlehf|kindlepw2] [yes|no]`

* Downloads `https://github.com/koreader/koxtoolchain/releases/download/2026.08/<archive>.tar.zst` to temp, extracts to `~/x-tools/`.
* Verifies `~/x-tools/<triplet>/bin/<triplet>-gcc` exists.
* Generates `~/x-tools/<triplet>/meson-crosscompile.txt` (same template as `kindle-sdk/gen-sdk.sh`):

```ini
[binaries]
c = '/home/you/x-tools/arm-kindlehf-linux-gnueabihf/bin/arm-kindlehf-linux-gnueabihf-gcc'
cpp = '.../arm-kindlehf-linux-gnueabihf-g++'
...

[host_machine]
system = 'linux'
cpu_family = 'arm'
endian = 'little'

[properties]
sys_root = '.../sysroot'
kindle_platform = 'kindlehf'
arch = 'armhf'
```

* If second arg is `yes`, it also clones `KindleModding/kindle-sdk` and runs `gen-sdk.sh <target>` to fetch firmware and populate `sysroot/usr/lib` + pkgconfig (needs `sudo` + loop mounts). **This is ONLY needed for GTK/lipc libs.** For plain `helloworld` you can skip it.

> Note: In restricted containers (no sudo loop mounts) the SDK step will fail — that's fine, the basic cross file still lets you build console apps.

## Building manually (without helper)

```bash
# native
cd helloworld
meson setup builddir
meson compile -C builddir

# cross (kindlehf)
CROSS="$HOME/x-tools/arm-kindlehf-linux-gnueabihf/meson-crosscompile.txt"
meson setup --cross-file "$CROSS" builddir-kindlehf
meson compile -C builddir-kindlehf
file builddir-kindlehf/kindle-helloworld   # ARM ELF

# gtk variant (after SDK)
cd ../gtk-helloworld
meson setup --cross-file "$CROSS" builddir-kindlehf
meson compile -C builddir-kindlehf
```

Important: `meson setup` fails if `builddir` already configured for other platform — use `--wipe` or delete `builddir`.

## Running on Kindle

Requires jailbreak + SSH (via USBNetwork hotfix, or KUAL extension). Default USBNetwork IP is `192.168.15.244` (check `KUAL → USBNetwork → Show IP`).

```bash
scp helloworld/builddir-kindlehf/kindle-helloworld root@192.168.15.244:/mnt/us/
ssh root@192.168.15.244 "chmod +x /mnt/us/kindle-helloworld; /mnt/us/kindle-helloworld"
# via KUAL: create a button extension pointing to /mnt/us/kindle-helloworld
```

For **KUAL/MRPI `.bin` packages** see `kpm` docs: https://kindlemodding.org/kindle-dev/kpm/creating-a-package.html

## GTK helloworld (extra)

The `gtk-helloworld` project mirrors the official tutorial: https://kindlemodding.org/kindle-dev/gtk-tutorial/setting-up.html

```cpp
gtk_window_set_title(..., "L:A_N:application_ID:org.kindlemodding.helloworld_PC:T");
```

* Needs `gtk2` dev + full SDK sysroot (`./setup.sh kindlehf yes`). The SDK overlays firmware libs into `sysroot` and provides `.pc` files.
* Link flags use `-static-libstdc++` because toolchain GCC 14 is newer than Kindle's libstdc++.
* On device, GTK apps run under Kindle’s X/awesome WM — see `kindle-considerations` page for lifecycle.

If you only want console validation, ignore GTK and use plain `helloworld`.

## Troubleshooting

* `meson: command not found` → install meson via pacman/apt or `pip install meson`.
* `cross file not found` → re-run `./setup.sh kindlehf`.
* `file ...: cannot open` → build failed; check `meson compile -v`.
* `error while loading shared libraries` on Kindle → you linked dynamically against newer glibc; either build with `kindlehf` that matches FW ≥5.16.3, or statically link where possible.
* `sudo: loop mount failed` during SDK → expected in containers/WSL without loop support; skip SDK for console apps, or run on bare Linux.

## References

* https://kindlemodding.org/kindle-dev/ — main dev hub
* https://kindlemodding.org/kindle-dev/kindle-sdk.html — SDK design (meson cross file)
* https://kindlemodding.org/kindle-dev/gtk-tutorial/prerequisites.html — deps & toolchain table
* https://github.com/koreader/koxtoolchain/releases — prebuilt toolchains
* https://github.com/KindleModding/kindle-sdk — SDK that populates sysroot from firmware
* https://github.com/uditkarode/kindle-slint-rust — Rust/Slint alternative for 11th gen (tested on same device)

## License

Samples are public domain; toolchain/SDK retain their upstream licenses.
