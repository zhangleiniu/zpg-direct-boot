# ZPG Direct Boot

![A green ZPG handheld showing the RetroArch main menu](docs/media/front.jpg)

Boots a Sony Xperia Z1 Compact handheld straight into RetroArch, without starting the Android framework. No launcher, no apps, no `system_server`: just Sony's kernel, drivers and native services, with RetroArch on top.

The ZPG is a handheld console built from an Xperia Z1 Compact (D5503, "amami", Snapdragon 800) with a built-in gamepad. This project gives it the feel of a dedicated Linux handheld while keeping the stock Android 5.1.1 drivers, so graphics, audio and suspend all work.

> [!WARNING]
> Tested on **one device**. It needs root and modifies `/system`. The scripts and drivers are written for this exact hardware and firmware and will not work elsewhere unchanged. Make a full backup first, and use it at your own risk.

**[Watch it boot (video)](docs/media/boot.mp4)**. The wait is shortened in the video; a real boot takes about 14 seconds from kernel start.

| | |
|---|---|
| ![ZPG seen from an angle, with the ports on the bottom edge](docs/media/angle.jpg) | ![ZPG standing, with the shoulder buttons on top](docs/media/standing.jpg) |

## Features

- **Direct boot:** the RetroArch menu appears about 14 seconds after kernel start
- **Full GPU acceleration:** OpenGL ES 3.0 on the Adreno 330, about 59 fps on the 58.9 Hz panel
- **Real suspend:** a short press on the power button sleeps and wakes, even in the middle of a game
- **Hardware keys:** volume, brightness and power-off work without Android
- **Headphone detection** and a battery indicator in the menu
- **Android is still there:** choose Quit in the menu, or hold a volume key at boot
- **Fails safe:** after two failed boots in a row, it turns itself off and starts Android
- **No flashing:** the boot partition and bootloader are not touched

## Controls

| Input | Action |
|---|---|
| ✕ / ○ | Confirm / back |
| Select + △ | Open the RetroArch menu |
| Select + Start | Quit RetroArch and start Android |
| Power, short press | Sleep / wake |
| Power, hold 1.5 s | Shut down |
| Volume keys | Volume |
| Select + volume keys | Brightness |
| Hold a volume key while the blue LED is on at boot | Start Android this time |

## How it works

At boot, a hook stops `zygote` before the Android framework comes up. RetroArch then gets its window directly from SurfaceFlinger, reads the gamepad through evdev and plays audio through OpenSL ES. A small daemon, `zpgd`, stands in for the parts of the framework that the native services still expect.

The details, including the problems found along the way, are in [docs/how-it-works.md](docs/how-it-works.md). They may help if you want to do the same on another old Android device.

## Requirements

- Xperia Z1 Compact **D5503** on firmware **14.6.A.1.236** (Android 5.1.1)
- SuperSU, with BusyBox in `/system/xbin`
- A custom recovery such as XZDualRecovery, to restore a backup if needed
- The 32-bit RetroArch app (`com.retroarch.ra32`) with its cores installed; this project uses its cores and assets
- A built-in gamepad that appears as a wired Xbox 360 controller (`045e:028e`)

## Build and install

You need Bash (Git Bash on Windows), git, Node.js, `adb` and [Android NDK r27c](https://github.com/android/ndk/releases/tag/r27c).

```sh
export ANDROID_NDK=/path/to/android-ndk-r27c
bash zpg/build.sh
```

This downloads RetroArch 1.22.2, applies the patch and writes the binaries to `out/`. Then follow [docs/install.md](docs/install.md), which starts with a one-time trial boot and covers recovery and removal.

## Repository layout

| Path | Contents |
|---|---|
| `zpg/zpg_window.c`, `zpg_ctx.c` | SurfaceFlinger window and RetroArch graphics driver |
| `zpg/zpg_input.c` | Gamepad, hardware keys, brightness and sleep |
| `zpg/zpgd.c` | Daemon: stub binder services, volume, headphones, power-off |
| `zpg/boot.sh` | Boot flow and fallback to Android |
| `zpg/mssconfig`, `zpg/50zpg` | Early and fallback boot hooks |
| `zpg/retroarch-v1.22.2.patch` | Small patch that adds the drivers to RetroArch |
| `zpg/vpad.c` | Virtual gamepad for testing |

## Status

Everything listed under Features works on my device. Not yet measured: overnight battery drain in suspend.

Games, BIOS files, Sony firmware and RetroArch cores are not included, and I can't help you find them.

## Credits and license

- [RetroArch](https://github.com/libretro/RetroArch) by the libretro team
- The makers of the ZPG handheld and its original Android 5.1.1 ROM

Licensed under [GPL-3.0-or-later](LICENSE), like RetroArch. This is an independent hobby project, not affiliated with Sony or libretro.
