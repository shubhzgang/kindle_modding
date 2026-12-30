#!/bin/sh
# Name: Daily Quote
# Author: you
LOG=/mnt/us/quotes.log
echo "[$(date)] Launching kindle-quotes (fg)" > $LOG
chmod +x /mnt/us/kindle-quotes 2>>$LOG
export DISPLAY=:0
/mnt/us/kindle-quotes >> $LOG 2>&1
echo "Exit code: $?" >> $LOG
sleep 3
