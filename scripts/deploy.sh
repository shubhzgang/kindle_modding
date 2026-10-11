#!/usr/bin/env bash
set -euo pipefail
# Deploy built binary to jailbroken Kindle over SSH
# Usage: ./scripts/deploy.sh [kindlehf|kindlepw2] [KINDLE_IP] [helloworld|gtk-helloworld]
# Requires: jailbroken Kindle with SSH enabled (KUAL -> USBNetwork or hotfix)
# Default IP via USB is 192.168.15.244

TARGET="${1:-kindlehf}"
KINDLE_HOST="${2:-192.168.15.244}"
PROJECT="${3:-helloworld}"

SCRIPT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
PROJ_DIR="$SCRIPT_DIR/$PROJECT"
BUILDDIR="builddir-$TARGET"

BIN_CANDIDATE=""
if [[ "$PROJECT" == "helloworld" ]]; then BIN_CANDIDATE="$PROJ_DIR/$BUILDDIR/kindle-helloworld"
else BIN_CANDIDATE="$PROJ_DIR/$BUILDDIR/kindle-gtk-helloworld"
fi

if [[ ! -f "$BIN_CANDIDATE" ]]; then
  echo "[!] Binary not found: $BIN_CANDIDATE"
  echo "    Build first: ./scripts/build.sh $TARGET $PROJECT"
  exit 1
fi

echo "[*] Deploying $BIN_CANDIDATE to root@$KINDLE_HOST:/mnt/us/$PROJECT/"
echo "    Target: $TARGET, Project: $PROJECT"

# Quick connectivity check
if ! ping -c1 -W2 "$KINDLE_HOST" >/dev/null 2>&1; then
  echo "[!] Cannot ping $KINDLE_HOST - is Kindle connected via USB/network?"
  echo "    Try: ping $KINDLE_HOST"
fi

# scp and ssh
echo "[*] Copying..."
scp "$BIN_CANDIDATE" "root@$KINDLE_HOST:/mnt/us/"
echo "[*] Making executable on Kindle..."
ssh "root@$KINDLE_HOST" "chmod +x /mnt/us/$(basename "$BIN_CANDIDATE") && ls -lh /mnt/us/$(basename "$BIN_CANDIDATE") && file /mnt/us/$(basename "$BIN_CANDIDATE") || true"
echo ""
echo "[*] To run on Kindle (SSH):"
echo "    ssh root@$KINDLE_HOST /mnt/us/$(basename "$BIN_CANDIDATE")"
if [[ "$PROJECT" == "gtk-helloworld" ]]; then
  echo "    Note: GTK apps need X/awesome running. See https://kindlemodding.org/kindle-dev/gtk-tutorial/ ..."
else
  echo "    Or via KUAL: create button calling /mnt/us/$(basename "$BIN_CANDIDATE")"
fi
echo ""
echo "Optional: run remotely now? (y/N)"
read -r ans
if [[ "$ans" == "y" || "$ans" == "Y" ]]; then
  ssh "root@$KINDLE_HOST" "/mnt/us/$(basename "$BIN_CANDIDATE"); echo exit_code:\$?"
fi
