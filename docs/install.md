# Install, recover, remove

Read this page to the end before you start. It has been done on one device only.

## Before you start

1. Back up System, Data and Kernel in your recovery, and copy the backup to a PC.
2. Back up the TA partition (`/dev/block/mmcblk0p1`). It is unique to your device. Keep it private and never flash another device's copy.
3. Save the original boot animation:

   ```sh
   adb pull /system/media/bootanimation.zip bootanimation.orig.zip
   ```

4. Open the 32-bit RetroArch app once so that it unpacks its assets, then install the cores you want.
5. If your ZPG has the USB switch, set it **up**. Down connects the USB port to the gamepad and cuts off adb.

On Windows, run the commands below in Git Bash after `export MSYS_NO_PATHCONV=1`.

## Install

Build first (see the [README](../README.md#build-and-install)), then:

```sh
bash zpg/deploy.sh          # program files, to /data/zpg
bash zpg/deploy_system.sh   # boot hooks and boot animation, to /system
```

Nothing changes at boot yet, apart from the boot animation.

**Try it once.** The next boot goes into RetroArch, and the one after that goes back to Android:

```sh
adb shell 'su -c "touch /data/zpg/once"'
adb reboot
```

**Turn it on for every boot** once you are happy with it:

```sh
adb shell 'su -c "touch /data/zpg/enabled"'
```

`boot.sh` keeps all four CPU cores online and the GPU at 450 MHz or more, with thermal protection on. This suits a handheld with improved cooling. If yours has none, remove the two `perf` calls from `boot.sh` before you deploy.

## Get back to Android

Easiest first:

1. **This time only:** choose Quit in the RetroArch menu, or hold a volume key during the roughly 3 seconds the **blue** LED is on. During the green LED, volume keys open the recovery instead.
2. **Permanently, from a PC, without root:** `adb shell touch /data/local/tmp/zpg_android`. The device reboots into Android within seconds.
3. **Automatically:** two failed boots in a row turn direct boot off. A boot counts as failed if RetroArch does not stay up for 20 seconds.
4. **If the system does not come up at all:** delete `/data/zpg/boot.sh` in recovery, or restore your backup.

### Black screen, no reaction to buttons

The system may still be running.

- If adb connects, run `adb shell 'su -c "setprop ctl.start zygote"'` to start Android, or `adb reboot`.
- If adb says `offline`, run `adb kill-server` and try again.
- Otherwise, try holding the power button for more than 10 seconds, or power + volume up.

Logs are in `/data/zpg`: `boot.log`, `zpgd.log` and `ra.log`.

## Remove

Boot into Android, then put your original boot animation back and delete the files. This also deletes saves and save states made in direct boot (`/data/zpg/saves`, `/data/zpg/states`).

```sh
adb push bootanimation.orig.zip /data/local/tmp/
adb shell
su
mount -o remount,rw /system
cat /data/local/tmp/bootanimation.orig.zip > /system/media/bootanimation.zip
rm /system/bin/mssconfig /system/su.d/50zpg
mount -o remount,ro /system
rm -r /data/zpg /data/local/tmp/bootanimation.orig.zip
```
