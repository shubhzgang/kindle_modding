#!/bin/sh
# Name: Clock
LOG=/mnt/us/clock.log
echo "[$(date)] Launching kindle-clock (fg)" > $LOG
chmod +x /mnt/us/kindle-clock 2>>$LOG
export DISPLAY=:0
# Keep the Kindle awake only while the clock is open
lipc-set-prop com.lab126.powerd preventScreenSaver 1 >> $LOG 2>&1
/mnt/us/kindle-clock /mnt/us/kindle-clock.conf >> $LOG 2>&1
echo "Exit code: $?" >> $LOG
lipc-set-prop com.lab126.powerd preventScreenSaver 0 >> $LOG 2>&1
