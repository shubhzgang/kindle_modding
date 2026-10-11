#!/bin/sh
# Bounded random number display for Kindle Paperwhite 11th gen (kindlehf)
# Fetches 3 times from https://aisenseapi.com/services/v1/random_number/1/100
# Refresh interval: 10s, bounded to 3 iterations (30s total)
# Works both on host (x86_64) and on Kindle (ARM, via scriptlet or SSH)
# Display: tries eips/fbink for e-ink, always echo + log to /mnt/us/rand.log

API="https://aisenseapi.com/services/v1/random_number/1/100"
LOG_HOST="./rand.log"
LOG_KINDLE="/mnt/us/rand.log"
COUNT=3
INTERVAL=10

# Detect Kindle vs host
if [ -d /mnt/us ] && [ -f /etc/hosts ]; then
  LOG="$LOG_KINDLE"
  IS_KINDLE=1
else
  LOG="$LOG_HOST"
  IS_KINDLE=0
fi

# Choose http client
if command -v curl >/dev/null 2>&1; then
  FETCH="curl -s --connect-timeout 5 --max-time 8 $API"
elif command -v wget >/dev/null 2>&1; then
  FETCH="wget -qO- --timeout=8 $API"
else
  FETCH=""
fi

# Clear previous log
: > "$LOG" 2>/dev/null || true

# Helper: show on e-ink if available
show_eink() {
  TXT="$1"
  # Method 1: eips (stock)
  if command -v eips >/dev/null 2>&1; then
    eips -c 2>/dev/null || true
    eips 10 10 "$TXT" 2>/dev/null || eips 5 10 "$TXT" 2>/dev/null || true
  fi
  # Method 2: fbink (KOReader)
  if [ -x /mnt/us/koreader/fbink ] 2>/dev/null; then
    /mnt/us/koreader/fbink -c 2>/dev/null || true
    /mnt/us/koreader/fbink -q -y -10 -x 10 "$TXT" 2>/dev/null || true
  fi
  # Always also print to stdout
  echo "$TXT"
}

# Initial clear
if [ "$IS_KINDLE" = 1 ]; then
  show_eink "Random demo: 3x 10s"
  echo "[Kindle] Starting 3x fetch from $API" | tee -a "$LOG"
else
  echo "[Host] Starting 3x fetch from $API" | tee -a "$LOG"
fi

i=1
while [ $i -le $COUNT ]; do
  TS=$(date "+%H:%M:%S")
  # Fetch
  if [ -n "$FETCH" ]; then
    JSON=$(eval $FETCH 2>/dev/null)
    # Parse {"random_number":82,...}
    NUM=$(echo "$JSON" | grep -o '"random_number":[0-9]*' | cut -d: -f2)
    if [ -z "$NUM" ]; then
      # fallback sed
      NUM=$(echo "$JSON" | sed -n 's/.*"random_number":\([0-9][0-9]*\).*/\1/p')
    fi
  else
    JSON=""
    NUM=""
  fi

  # Fallback if API failed or no network
  if [ -z "$NUM" ]; then
    # Use shell RANDOM (0-32767) modulo 100 +1
    NUM=$(( (RANDOM % 100) + 1 ))
    JSON="(fallback RANDOM, api failed or no curl/wget)"
  fi

  MSG="[$i/$COUNT $TS] Random: $NUM"
  echo "$MSG" | tee -a "$LOG"
  echo "  raw: $JSON" >> "$LOG"

  if [ "$IS_KINDLE" = 1 ]; then
    show_eink "$MSG"
  else
    # host also shows via echo
    :
  fi

  if [ $i -lt $COUNT ]; then
    sleep $INTERVAL
  fi
  i=$((i+1))
done

echo "Done 3 iterations. Log: $LOG" | tee -a "$LOG"
if [ "$IS_KINDLE" = 1 ]; then
  show_eink "Done! Check /mnt/us/rand.log"
fi

# For scriptlet tap, pause briefly so user sees final screen before return to Home
if [ "$IS_KINDLE" = 1 ]; then
  sleep 3
fi
