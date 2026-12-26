# How it works

Android's native services (SurfaceFlinger, mediaserver, vold) are started by `init` and do not depend on the Java framework to run. Everything the user sees as "Android" is started by `zygote`. Stop `zygote`, and what remains is a small Linux system with working Sony drivers.

This page covers what it takes to make that usable, on a Xperia Z1 Compact with stock Android 5.1.1 (kernel 3.4).

## Boot

Sony's `init` has a one-shot root service, `mss_update`, that runs `/system/bin/mssconfig`. On this device that file does not exist, so the name is free to use as a hook. It runs about 9 seconds after kernel start, roughly 3 seconds before SuperSU's `su.d` scripts, which serve as a fallback.

At that point SuperSU has not patched the SELinux policy yet, and `init` may not run programs from `/data`. The hook first uses SuperSU's `supolicy` to make the `init` domain permissive.

`boot.sh` then stops `zygote` and starts RetroArch at once. SD card mounting, performance settings and the volume key check run in parallel. The boot animation keeps playing until RetroArch has drawn its first frame.

| Stage | Approximate time |
|---|---|
| Kernel | 4 s |
| Recovery hook (XZDualRecovery, includes a 3 s key wait) | 4 s |
| Services and RetroArch | 5 s |
| **First frame, measured from kernel start** | **13.7–14.0 s** |

Things that went wrong:

- **Android re-optimized every app.** Stopping `zygote` right after it starts leaves `/data/dalvik-cache/arm/.booting` behind. Android counts these as failed boots and eventually wipes the cache. `boot.sh` deletes the marker.
- **Not every unused service can be stopped.** Without `qcamerasvr`, mediaserver waits for the camera and audio never starts.
- **MTP breaks adb.** With no framework to answer MTP, the PC keeps resetting the USB connection. USB is therefore set to adb only.

## Display

`zpg_window.c` asks SurfaceFlinger for a full-screen surface. On Android 5.1 that interface, `libgui`, is private C++, so the functions are looked up by mangled name with `dlsym` and called from C.

The panel is portrait. Without the framework, SurfaceFlinger on this device ignores the display rotation, so the code rotates its own layer by 90 degrees instead. For that reason, `screencap` images come out sideways.

## Stub services

mediaserver expects two binder services that normally live in the framework:

- **`permission`:** without it, a request to set the volume blocks forever.
- **`batterystats`:** without it, mediaserver waits about 5 seconds at startup.

`zpgd` registers both names by speaking the kernel binder protocol directly, and answers every call with "OK". It also sets the initial volume, reports headphones to the audio system and shuts the device down when the power button is held.

## Suspend

RetroArch blocks its main thread, which pauses the game. It then saves, stops audio, turns the panel off and enables the kernel's autosleep.

The first version turned the screen off but never really suspended: the built-in gamepad keeps the USB controller in host mode, and the controller driver (`msm_dwc3`) holds a wakelock for as long as it is. The fix is to turn host mode off through the driver's debugfs interface before sleeping, and back on after waking. The gamepad is back in about 0.6 seconds.

If the USB switch was moved during sleep, host mode is not forced back on. With a PC attached, both sides would otherwise supply power to the USB line.

Measured in a game on battery: 704.8 of 713.6 seconds asleep were spent in real suspend. With USB connected, the kernel holds its own wakelock, so only the screen turns off.

## Security

This is a design for an offline game console:

- The `permission` stub grants every request. No third-party Android apps run in this mode.
- The `init` SELinux domain is permissive while the system is up, also after switching to Android.
- RetroArch runs as root. Only load cores you trust.
