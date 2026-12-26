#!/system/bin/sh
# ZPG boot flow: go straight into RetroArch without starting the Android framework.
#   /data/zpg/enabled   exists: boot into RetroArch every time
#   /data/zpg/once      exists: boot into RetroArch once (for testing)
#   /data/zpg/bootfail  consecutive failed boots; at 2, disable (delete "enabled") and boot Android
# Disable from a PC (no root needed): adb shell touch /data/local/tmp/zpg_android ; it reboots into Android within seconds
# Hold a volume key during the ~3 s the blue LED is on: Android for this boot. "Quit" in the RetroArch menu: Android.
trap '' TERM HUP INT   # must not be interrupted, or nothing is left to draw a UI or handle the power key; children need kill -9
export PATH=/system/xbin:/system/bin:/sbin
D=/data/zpg; cd $D; export HOME=$D
chmod 644 boot.log
mkdir /dev/.zpg_run 2>/dev/null || exit   # of the two hooks (mssconfig, su.d), only the first one runs
log() { echo "$(cut -d' ' -f1 /proc/uptime) $*"; }
log "start ${1:-su.d}: $(cat /proc/self/attr/current) zygote=$(getprop init.svc.zygote)"
if [ -f android_once ]; then rm -f android_once bootfail; sync; log "android once"; exit; fi
if [ -f once ]; then rm once; sync; elif [ ! -f enabled ]; then log "not enabled"; exit; fi
n=$(cat bootfail 2>/dev/null); n=${n:-0}
if [ $n -ge 2 ]; then log "failed $n times, back to Android"; rm -f enabled bootfail; sync; exit; fi
echo $((n+1)) > bootfail; sync &

L=/sys/class/leds/led:rgb_blue/brightness
# Services not needed here (telephony, location, diagnostics, updates); started again when switching to Android.
# Do not stop qcamerasvr: mediaserver waits for it to set up the camera, and audio never comes up without it
UNUSED="ril-daemon loc_launcher imsqmidaemon cnd atfwd iddd credmgrd apfd scd fast-dormancy ptt_socket_app"
to_android() {
  log "to android: $1"; rm -f bootfail; echo 255 > $L   # blue LED: switching to Android
  [ -n "$W" ] && kill -9 $W
  setprop service.bootanim.exit 0; setprop ctl.start bootanim
  for s in $UNUSED; do setprop ctl.start $s; done
  touch /dev/.zpg_mtp; setprop sys.usb.config mtp,adb
  setprop ctl.start zygote
  # Let go only once Android is really up (zpgd still handles the power key meanwhile). If system_server is running,
  # wait up to 10 minutes: it may be re-optimizing apps
  i=0; m=40; while [ $i -lt $m ]; do
    sleep 1; i=$((i+1)); /system/bin/ps | /system/bin/grep -q '[c]om.android.systemui' && break
    [ $i = 35 ] && /system/bin/ps | /system/bin/grep -q '[s]ystem_server' && m=600
  done
  if [ $i -ge $m ]; then log "android did not start, rebooting"; touch android_once; sync; /system/bin/reboot; sleep 60; fi
  killall -9 zpgd; echo 0 > $L; echo zpg > /sys/power/wake_unlock; log "android up after ${i}s"; exit; }

echo zpg > /sys/power/wake_lock
# Top CPU clock and more read-ahead while booting; the system's set-governor restores ondemand after the first frame
echo performance > /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor; echo 2048 > /sys/block/mmcblk0/queue/read_ahead_kb
./zpgd daemon >> zpgd.log 2>&1 &   # must beat mediaserver, which looks for the two services this provides
[ "$1" = early ] && /system/xbin/daemonsu --auto-daemon &   # normally started by the zygote wrapper, which never runs here (su over adb needs it)
setprop ctl.stop zygote          # also works before it has started: init then skips it
run_ra() { ./retroarch --config $D/retroarch.cfg --verbose > ra.log 2>&1 & P=$!; T0=$(cut -d. -f1 /proc/uptime); log "retroarch start"; }
run_ra                           # start as early as possible; the setup below runs in parallel
( for t in 1 2 3 4 5 6 7 8; do [ -e /dev/.zpg_mtp ] && break; [ "$(getprop sys.usb.config)" = adb ] || setprop sys.usb.config adb; sleep 1; done ) &
                                 # USB: adb only (init sets the default again later, so watch for a few seconds). With no framework to answer MTP, the PC keeps resetting the connection and adb drops too
( for s in $UNUSED; do setprop ctl.stop $s; done ) &
echo 255 > $L
# The 3 s blue LED window runs alongside the rest and costs no time; a volume key kills RetroArch and goes to Android
( if ./zpgd held 3; then echo 1 > /dev/.zpg_android; for t in 1 2 3 4 5; do killall -9 retroarch; sleep 0.2; done; else echo 0 > $L; fi ) 2>/dev/null &

# Performance profile: four cores online, GPU at 450 MHz minimum, thermal protection ON.
# Chosen for a handheld with improved cooling; remove the two "perf" calls below if yours has none
perf() {
  setprop ctl.stop mpdecision
  for c in 0 1 2 3; do f=/sys/devices/system/cpu/cpu$c/online; chmod 644 $f; echo 1 > $f; chmod 444 $f; done
  echo Y > /sys/module/msm_thermal/parameters/enabled
  echo 1 > /sys/module/msm_thermal/core_control/enabled
  echo 450000000 > /sys/class/kgsl/kgsl-3d0/devfreq/min_freq
}
perf &
b=$(cat brightness 2>/dev/null); echo ${b:-200} > /sys/class/leds/lcd-backlight/brightness   # as set with Select + volume keys

# SD card: normally the framework tells vold to mount it
( i=0; while [ $i -lt 40 ]; do
    grep -q " /mnt/media_rw/sdcard1 " /proc/mounts && break
    vdc volume mount sdcard1 >/dev/null 2>&1; sleep 0.5; i=$((i+1))
  done
  grep -q " /storage/sdcard1 " /proc/mounts || setprop ctl.start fuse_sdcard1
  sleep 0.5; log "sd: $(grep sdcard1 /proc/mounts | cut -d' ' -f1-3 | tr '\n' ';')" ) &

# RetroArch stops the boot animation when it draws its first frame; this is the fallback
( sleep 5; setprop service.bootanim.exit 1; setprop ctl.stop bootanim
  # zygote may have been stopped right after starting. Android counts that as a failed boot, and after enough of them
  # it wipes the dalvik cache and re-optimizes every app
  [ "$(getprop init.svc.zygote)" = running ] || rm -f /data/dalvik-cache/arm/.booting
  setprop sys.boot_completed 1   # makes SuperSU answer su over adb. Done late so the scripts it triggers do not compete with RetroArch for CPU
  for t in 3 10 20; do sleep $t; perf; done ) &   # setting boot_completed restarts mpdecision, so apply the profile again a few times
( while :; do sleep 3; if [ -e /data/local/tmp/zpg_android ]; then
    rm -f /data/local/tmp/zpg_android enabled once bootfail; log "disabled from adb"; sync; /system/bin/reboot; fi; done ) & W=$!

quick=0
while :; do
  [ -f /dev/.zpg_android ] && to_android "volume key"
  [ -n "$P" ] || run_ra
  ( sleep 20; kill -0 $P 2>/dev/null && { rm -f $D/bootfail; sync; } ) &
  wait $P; r=$?; P=; t0=$T0; t1=$(cut -d. -f1 /proc/uptime); log "retroarch exit $r"
  [ -f /dev/.zpg_off ] && { log "power off"; rm -f bootfail; sync; /system/bin/reboot -p; sleep 60; }   # power key held (marker left by zpgd)
  [ -f /dev/.zpg_android ] && continue
  [ $r = 0 ] && to_android "quit from menu"
  [ $r = 42 ] && continue   # "Restart RetroArch" in the menu
  if [ $((t1-t0)) -lt 20 ]; then quick=$((quick+1)); else quick=0; fi
  [ $quick -ge 3 ] && { rm -f enabled; to_android "retroarch keeps crashing"; }
done
