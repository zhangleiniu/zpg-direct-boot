#!/bin/bash
# Copies the build from out/ to /data/zpg on the device. An existing retroarch.cfg there is kept, with your saved settings.
# This does not turn direct boot on; see docs/install.md
export MSYS_NO_PATHCONV=1; cd "$(dirname "$0")/.."; T=/data/local/tmp/zpgdep
adb shell "rm -rf $T; mkdir -p $T"
adb push out/retroarch out/vpad out/zpgd zpg/retroarch.cfg zpg/boot.sh "zpg/autoconfig/zpg/ZPG Gamepad.cfg" $T/ | tail -1
adb shell "su -c 'mkdir -p /data/zpg/saves /data/zpg/states /data/zpg/autoconfig/zpg; cd $T && rm -f /data/zpg/retroarch /data/zpg/vpad /data/zpg/zpgd && cp retroarch vpad zpgd boot.sh /data/zpg/ && { [ -f /data/zpg/retroarch.cfg ] || cp retroarch.cfg /data/zpg/; } && cp *Gamepad.cfg /data/zpg/autoconfig/zpg/ && chmod 755 /data/zpg /data/zpg/retroarch /data/zpg/vpad /data/zpg/zpgd; rm -rf $T'"
