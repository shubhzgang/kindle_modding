# Calculator SDK - Full SDK Based Calculator for Kindle Paperwhite 11th gen

Standalone native GTK calculator for `kindlehf` (FW >=5.16.3, 5.18.5). Uses Kindle SDK sysroot.

**Features:** Buttons 0-9, `+` `-` `C` `=` , equals, display, touch 80x60, e-ink friendly. Window hint `L:A_N:application_ID:org.kindlemodding.calculator_PC:T` for Kindle WM.

**Source:** `src/main.cpp:1` (C++17, GTK2/3 compat via `make_hbox/vbox`, `on_digit/operator/equals`)

**Build:**

```bash
# 1. Toolchain + SDK (requires sudo loop mount, ~300MB firmware)
./setup.sh kindlehf yes   # or: cd kindle-sdk && sudo ./gen-sdk.sh kindlehf
# cross file: ~/x-tools/arm-kindlehf-linux-gnueabihf/meson-crosscompile.txt

# 2. Native host test (uses gtk3 fallback, no SDK needed)
meson setup calculator-sdk/builddir calculator-sdk
meson compile -C calculator-sdk/builddir
./calculator-sdk/builddir/calculator-sdk  # or kindle-calculator

# 3. Cross Kindle ARM (requires SDK)
meson setup --cross-file ~/x-tools/arm-kindlehf-linux-gnueabihf/meson-crosscompile.txt calculator-sdk/builddir-kindlehf calculator-sdk
meson compile -C calculator-sdk/builddir-kindlehf
file builddir-kindlehf/calculator-sdk # ELF 32-bit ARM

# 4. Deploy via drive (no SSH needed) or SSH (after usbnetlite 1.2.4)
cp calculator-sdk/builddir-kindlehf/calculator-sdk /run/media/shubham/Kindle/
# run via scriptlet: documents/calc.sh -> /mnt/us/calculator-sdk
# or KUAL: create extensions/calculator
```

**Why full SDK?** `gtk+-2.0` lives in Kindle firmware (`/usr/lib/libgtk-x11-2.0.so`). The SDK extracts it to `.../sysroot/usr/lib` + `.pc` files. Without `.../sysroot/usr/lib/pkgconfig/gtk+-2.0.pc`, cross `pkg-config` fails (as seen: `Dependency gtk+-2.0 not found`). Console `helloworld` needs no SDK.

**Verified:** Native `kindle-calculator` 390K builds on host; `helloworld` cross `kindlehf` 12K ARM verified. Calculator cross will be ~400K ARM once SDK installed.
