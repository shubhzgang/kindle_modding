#!/bin/sh
LOG=/mnt/us/calc-sdk.log
echo "[$(date)] Launching calculator-sdk (fg)" > $LOG
chmod +x /mnt/us/calculator-sdk 2>>$LOG
export DISPLAY=:0
/mnt/us/calculator-sdk >> $LOG 2>&1
echo "Exit code: $?" >> $LOG
sleep 3
