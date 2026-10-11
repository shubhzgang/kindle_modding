#!/usr/bin/env bash
set -euo pipefail

# KindleModding native helloworld - setup pipeline for Paperwhite 11th gen
# Supports: kindlehf (FW >=5.16.3, RECOMMENDED for 11th gen) and kindlepw2 (FW <5.16.3)
# Based on https://kindlemodding.org/kindle-dev/gtk-tutorial/prerequisites.html
#           https://kindlemodding.org/kindle-dev/kindle-sdk.html
#
# This script downloads prebuilt koxtoolchain (no 30-min build) and generates
# meson cross files. Full kindle-sdk (firmware sysroot) optionally requires sudo
# and loop mounts for GTK builds. Minimal console helloworld works WITHOUT sdk.

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
TARGET="${1:-kindlehf}"   # kindlehf | kindlepw2
WITH_SDK="${2:-no}"       # yes to attempt full sdk install (needs sudo)

VERSION="2026.08"
BASE_URL="https://github.com/koreader/koxtoolchain/releases/download/${VERSION}"

# Mapping target -> triplet & archive
case "$TARGET" in
  kindlehf)
    TRIPLET="arm-kindlehf-linux-gnueabihf"
    ARCHIVE="kindlehf.tar.zst"
    ;;
  kindlepw2)
    TRIPLET="arm-kindlepw2-linux-gnueabi"
    ARCHIVE="kindlepw2.tar.zst"
    ;;
  *)
    echo "Usage: $0 [kindlehf|kindlepw2] [yes|no]"
    echo "  kindlehf  = Paperwhite 11th gen on FW >=5.16.3 (RECOMMENDED, modern glibc)"
    echo "  kindlepw2 = Paperwhite 11th gen on FW <5.16.3 (legacy)"
    echo "  second arg 'yes' attempts full kindle-sdk firmware extraction (needs sudo loop mounts)"
    exit 1
    ;;
esac

TC_DIR="$HOME/x-tools/$TRIPLET"
CROSS_FILE="$TC_DIR/meson-crosscompile.txt"

echo "========================================="
echo " Kindle Paperwhite 11th gen setup"
echo " Target: $TARGET ($TRIPLET)"
echo " Version: $VERSION"
echo " TC dir: $TC_DIR"
echo " Cross file: $CROSS_FILE"
echo " With SDK: $WITH_SDK"
echo "========================================="

# Check deps
echo "[*] Checking host dependencies..."
for cmd in meson git curl tar zstd gcc pkg-config; do
  if ! command -v "$cmd" >/dev/null 2>&1; then
    echo "[!] Missing: $cmd"
    echo "    Arch: sudo pacman -S base-devel curl git meson zstd"
    echo "    Debian/Ubuntu: sudo apt-get install build-essential curl git meson zstd"
  else
    echo "  [ok] $cmd $(${cmd} --version 2>&1 | head -n1)"
  fi
done

# Handle SDK extra deps only if requested
if [[ "$WITH_SDK" == "yes" ]]; then
  for cmd in sudo mount losetup; do
    if ! command -v "$cmd" >/dev/null 2>&1; then
      echo "[!] SDK needs: $cmd"
    fi
  done
  if ! pacman -Qs libarchive >/dev/null 2>&1 && ! dpkg -l | grep -q libarchive 2>/dev/null; then
    echo "[!] For SDK you also need: libarchive, nettle, curl, sed"
  fi
fi

# Download toolchain if missing
if [[ -d "$TC_DIR" && -f "$TC_DIR/bin/$TRIPLET-gcc" ]]; then
  echo "[*] Toolchain already present at $TC_DIR"
else
  echo "[*] Downloading prebuilt toolchain $ARCHIVE ..."
  TMPDIR="$(mktemp -d)"
  trap 'rm -rf "$TMPDIR"' EXIT
  URL="$BASE_URL/$ARCHIVE"
  echo "    URL: $URL"
  echo "    Dest: $TMPDIR/$ARCHIVE"
  # Use curl with resume and progress
  if ! curl -L --progress-bar -o "$TMPDIR/$ARCHIVE" "$URL"; then
    echo "[!] Download failed - check network"
    exit 1
  fi
  echo "[*] Extracting to \$HOME (this creates ~/x-tools)..."
  mkdir -p "$HOME/x-tools"
  # .tar.zst handling: tar with --zstd or via zstd -d
  if tar --help 2>&1 | grep -q "zstd"; then
    tar --zstd -xvf "$TMPDIR/$ARCHIVE" -C "$HOME"
  else
    zstd -d -c "$TMPDIR/$ARCHIVE" | tar -xvf - -C "$HOME"
  fi
  rm -rf "$TMPDIR"
  trap - EXIT
  echo "[*] Toolchain extracted."
fi

# Verify toolchain
if [[ ! -f "$TC_DIR/bin/$TRIPLET-gcc" ]]; then
  echo "[!] Toolchain binary not found: $TC_DIR/bin/$TRIPLET-gcc"
  echo "    Contents of ~/x-tools:"
  ls -R "$HOME/x-tools" 2>&1 | head -n 100
  exit 1
fi
echo "[*] Toolchain OK: $($TC_DIR/bin/$TRIPLET-gcc --version | head -n1)"
echo "[*] File type: $(file "$TC_DIR/bin/$TRIPLET-gcc" | head -n1)"

# Generate meson cross file (same as kindle-sdk does, but without firmware sysroot)
# For minimal helloworld this is sufficient. For GTK you need full sysroot.
echo "[*] Generating meson cross file at $CROSS_FILE ..."
mkdir -p "$TC_DIR"
# Toolchain dirs are often read-only after extraction - make writable first
chmod -R u+w "$TC_DIR" 2>/dev/null || true
chmod u+w "$TC_DIR" 2>/dev/null || true
cat > "$CROSS_FILE" <<EOF
[binaries]
c = '$TC_DIR/bin/$TRIPLET-gcc'
cpp = '$TC_DIR/bin/$TRIPLET-g++'
ar = '$TC_DIR/bin/$TRIPLET-ar'
strip = '$TC_DIR/bin/$TRIPLET-strip'
pkg-config = 'pkg-config'
pkgconfig = 'pkg-config'

[built-in options]

[host_machine]
system = 'linux'
cpu_family = 'arm'
cpu = 'arm'
endian = 'little'

[properties]
sys_root = '$TC_DIR/$TRIPLET/sysroot'
pkg_config_libdir = '$TC_DIR/$TRIPLET/sysroot/usr/lib/pkgconfig'
target = 'Kindle'
kindle_platform = '$TARGET'
EOF

# Map arch string like gen-sdk.sh does
if [[ "$TARGET" == "kindlehf" ]]; then
  echo "arch = 'armhf'" >> "$CROSS_FILE"
else
  echo "arch = 'armel'" >> "$CROSS_FILE"
fi

chmod 644 "$CROSS_FILE"
cat "$CROSS_FILE"
echo "[*] Cross file ready."

# Optional full SDK (firmware libs for GTK, lipc, etc)
if [[ "$WITH_SDK" == "yes" ]]; then
  echo ""
  echo "========================================="
  echo " Attempting full kindle-sdk install..."
  echo " This needs sudo + loop mounts (may fail in containers)"
  echo "========================================="
  if [[ -d "$SCRIPT_DIR/kindle-sdk" ]]; then
    echo "[*] kindle-sdk already cloned, pulling latest..."
    git -C "$SCRIPT_DIR/kindle-sdk" pull --ff-only || true
  else
    echo "[*] Cloning https://github.com/KindleModding/kindle-sdk.git ..."
    git clone --depth=1 https://github.com/KindleModding/kindle-sdk.git "$SCRIPT_DIR/kindle-sdk"
  fi
  chmod +x "$SCRIPT_DIR/kindle-sdk/gen-sdk.sh"
  echo "[*] Running gen-sdk.sh $TARGET (this downloads firmware ~200MB + mounts)..."
  # This will run sudo mount internally; if sudo unavailable, it will error but we already have basic cross file
  if "$SCRIPT_DIR/kindle-sdk/gen-sdk.sh" "$TARGET"; then
    echo "[*] SDK installed. Cross file overwritten by SDK (with same path)."
    cat "$CROSS_FILE"
  else
    echo "[!] SDK install failed (likely sudo/loop not available)."
    echo "    For console helloworld, the basic cross file above is ENOUGH."
    echo "    For GTK builds, run this on a normal Linux desktop with sudo:"
    echo "      cd kindle-sdk && sudo ./gen-sdk.sh $TARGET"
  fi
else
  echo ""
  echo "[*] Skipping full SDK (with_sdk != yes). For console helloworld, not needed."
  echo "    To enable GTK/other libs later, re-run: $0 $TARGET yes"
fi

echo ""
echo "========================================="
echo " Setup complete!"
echo " Toolchain: $TC_DIR"
echo " Cross file: $CROSS_FILE"
echo ""
echo " Next steps:"
echo "  1. Native build test:"
echo "     cd $SCRIPT_DIR/helloworld && meson setup builddir && meson compile -C builddir && ./builddir/kindle-helloworld"
echo ""
echo "  2. Cross build (Kindle ARM):"
echo "     cd $SCRIPT_DIR/helloworld && meson setup --cross-file $CROSS_FILE builddir-$TARGET && meson compile -C builddir-$TARGET && file builddir-$TARGET/kindle-helloworld"
echo ""
echo "  3. GTK build (needs SDK):"
echo "     cd $SCRIPT_DIR/gtk-helloworld && meson setup --cross-file $CROSS_FILE builddir-$TARGET && meson compile -C builddir-$TARGET"
echo ""
echo "  4. Deploy to jailbroken Kindle (SSH):"
echo "     ./scripts/deploy.sh $TARGET 192.168.15.244"
echo "========================================="
