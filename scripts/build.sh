#!/usr/bin/env bash
set -euo pipefail
# Unified build helper for helloworld pipeline
# Usage: ./scripts/build.sh [native|kindlehf|kindlepw2] [helloworld|gtk-helloworld]

PROJECT="${2:-helloworld}"
TARGET="${1:-native}"

SCRIPT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
PROJ_DIR="$SCRIPT_DIR/$PROJECT"

if [[ ! -d "$PROJ_DIR" ]]; then
  echo "Unknown project: $PROJECT (choose helloworld or gtk-helloworld)"
  exit 1
fi

# Resolve cross file
if [[ "$TARGET" == "native" ]]; then
  BUILDDIR="builddir"
  echo "[*] Building $PROJECT natively (x86_64)..."
  meson setup "$PROJ_DIR/$BUILDDIR" "$PROJ_DIR" --wipe 2>/dev/null || meson setup "$PROJ_DIR/$BUILDDIR" "$PROJ_DIR"
  meson compile -C "$PROJ_DIR/$BUILDDIR" -v
  echo "[*] Run: $PROJ_DIR/$BUILDDIR/kindle-${PROJECT#*-}"
  # Also try to guess binary name
  ls -lh "$PROJ_DIR/$BUILDDIR/"*helloworld* 2>&1 || true
else
  case "$TARGET" in
    kindlehf) TRIPLET="arm-kindlehf-linux-gnueabihf" ;;
    kindlepw2) TRIPLET="arm-kindlepw2-linux-gnueabi" ;;
    *) echo "TARGET must be native|kindlehf|kindlepw2"; exit 1 ;;
  esac
  CROSS_FILE="$HOME/x-tools/$TRIPLET/meson-crosscompile.txt"
  BUILDDIR="builddir-$TARGET"
  if [[ ! -f "$CROSS_FILE" ]]; then
    echo "[!] Cross file not found: $CROSS_FILE"
    echo "    Run: ./setup.sh $TARGET"
    exit 1
  fi
  echo "[*] Building $PROJECT for $TARGET ($TRIPLET)..."
  echo "    Cross file: $CROSS_FILE"
  meson setup "$PROJ_DIR/$BUILDDIR" "$PROJ_DIR" --cross-file "$CROSS_FILE" --wipe 2>/dev/null || meson setup "$PROJ_DIR/$BUILDDIR" "$PROJ_DIR" --cross-file "$CROSS_FILE"
  meson compile -C "$PROJ_DIR/$BUILDDIR" -v
  echo "[*] Output:"
  file "$PROJ_DIR/$BUILDDIR"/kindle-*
  ls -lh "$PROJ_DIR/$BUILDDIR"/kindle-*
  echo ""
  echo "Verify ARM: $(file "$PROJ_DIR/$BUILDDIR"/kindle-* | head -n1)"
fi
