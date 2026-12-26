#!/bin/bash
# Installs three files on /system: the early boot hook (/system/bin/mssconfig), the fallback hook (/system/su.d/50zpg)
# and the boot animation. Only needed once, or after changing them. Back up your boot animation first; see docs/install.md
export MSYS_NO_PATHCONV=1; cd "$(dirname "$0")/.."; T=/data/local/tmp/zpgsys
# Stop unless this is a D5503 on firmware 14.6.A.1.236 whose mssconfig is missing or already ours
c=$(adb shell 'getprop ro.build.description; if [ ! -e /system/bin/mssconfig ]; then echo hook-free; elif grep -q /data/zpg /system/bin/mssconfig; then echo hook-ours; else echo hook-taken; fi' | tr -d '\r')
case "$c" in *D5503*14.6.A.1.236*hook-free*|*D5503*14.6.A.1.236*hook-ours*) ;; *) echo "Unexpected device or existing /system/bin/mssconfig, nothing installed:"; echo "$c"; exit 1;; esac
mkdir -p out
node zpg/bootanim/pack.js "$PWD/out/bootanimation.zip" 2>/dev/null || node zpg/bootanim/pack.js "$(cygpath -m "$PWD")/out/bootanimation.zip" || exit 1
adb shell "rm -rf $T; mkdir -p $T"; adb push zpg/mssconfig zpg/50zpg out/bootanimation.zip $T/ | tail -1
adb shell "su -mm -c 'mount -o remount,rw /system && cat $T/mssconfig > /system/bin/mssconfig && cat $T/50zpg > /system/su.d/50zpg && cat $T/bootanimation.zip > /system/media/bootanimation.zip; chmod 755 /system/bin/mssconfig /system/su.d/50zpg; chmod 644 /system/media/bootanimation.zip; sync; mount -o remount,ro /system; rm -rf $T; ls -lZ /system/bin/mssconfig /system/su.d/50zpg /system/media/bootanimation.zip; grep \" /system \" /proc/mounts'"
