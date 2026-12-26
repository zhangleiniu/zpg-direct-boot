/* SPDX-License-Identifier: GPL-3.0-or-later
 * RetroArch input driver: reads the built-in gamepad through evdev (the kernel has no joydev).
 * Also handles the side keys: volume, Select + volume for brightness, short power press for sleep/wake
 * (zpgd handles holding power to shut down).
 * Buttons: 0 A, 1 B, 2 X, 3 Y, 4 L1, 5 R1, 6 L2, 7 R2, 8 Select, 9 Start, 12-15 up/down/left/right; axes 0/1 = left stick */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <time.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include "../retroarch/input/input_driver.h"
#include "../retroarch/tasks/tasks_internal.h"
#include "../retroarch/verbosity.h"
#include "../retroarch/command.h"
#include "../retroarch/configuration.h"
#include "../retroarch/gfx/gfx_widgets.h"
#include "../retroarch/menu/menu_driver.h"
#define ZPG_NBTN 16
#define ZPG_NAME "ZPG Gamepad"
static int zpg_fd = -1, zpg_ino = -1, zpg_vol = -1, zpg_pow = -1; /* gamepad, inotify, volume keys, power key */
static uint32_t zpg_btn;
static int zpg_vkey; static bool zpg_vbl; static double zpg_vnext; /* held volume key, adjusting brightness?, next repeat time */
static int16_t zpg_axes[2];

static int zpg_key_open(const char *name)
{
   int i, fd; char p[64], n[64];
   for (i = 0; i < 16; i++)
   {
      snprintf(p, sizeof(p), "/dev/input/event%d", i);
      if ((fd = open(p, O_RDONLY | O_NONBLOCK)) < 0) continue;
      n[0] = 0; ioctl(fd, EVIOCGNAME(sizeof(n) - 1), n);
      if (!strcmp(n, name)) return fd;
      close(fd);
   }
   return -1;
}

/* ---- Brightness ---- */
#define ZPG_BL "/sys/class/leds/lcd-backlight/brightness"
#define ZPG_BL_SAVE "/data/zpg/brightness"
static int zpg_get(const char *f)
{ char b[16] = {0}; int fd = open(f, O_RDONLY); if (fd < 0) return -1; read(fd, b, 15); close(fd); return atoi(b); }
static void zpg_put(const char *f, const char *s)
{ int fd = open(f, O_WRONLY | O_CREAT | O_TRUNC, 0644); if (fd < 0) return; write(fd, s, strlen(s)); close(fd); }
static void zpg_brightness(int dir)
{
   static const uint8_t lv[] = { 4, 10, 20, 35, 55, 80, 115, 155, 200, 255 };
   char s[64]; int i, best = 0, cur = zpg_get(ZPG_BL); size_t n;
   for (i = 1; i < 10; i++) if (abs(lv[i] - cur) < abs(lv[best] - cur)) best = i;
   best += dir; if (best < 0) best = 0; if (best > 9) best = 9;
   snprintf(s, sizeof(s), "%d", lv[best]); zpg_put(ZPG_BL, s); zpg_put(ZPG_BL_SAVE, s);
   n = snprintf(s, sizeof(s), "Brightness %d/10", best + 1);
   /* the progress widget updates in place; normal messages queue up and lag behind while the key is held */
   if (dispwidget_get_ptr()->active) gfx_widget_set_progress_message(s, 1000, 1, (best + 1) * 10);
   else runloop_msg_queue_push(s, n, 1, 60, true, NULL, MESSAGE_QUEUE_ICON_DEFAULT, MESSAGE_QUEUE_CATEGORY_INFO);
}

/* ---- Sleep ----
 * Blocks the main thread, which pauses the game. Stops audio, turns the panel off, then enables kernel autosleep.
 * With USB or a charger attached the kernel holds its own wakelock, so only the screen goes off; real suspend needs battery power.
 * With the switch down, the built-in gamepad keeps the USB controller in host mode, holding a wakelock,
 * so host mode has to be turned off before sleeping. */
static void zpg_display(int on);
static bool zpg_pad_find(void);
#define ZPG_USB "/sys/kernel/debug/msm_dwc3/" /* stock kernel debug interface that can simulate USB role changes */
/* Interrupt count of the switch (USB ID line), to tell whether it was moved during sleep */
static int zpg_id_irqs(void)
{
   char l[256]; int n = -1; FILE *f = fopen("/proc/interrupts", "r");
   while (f && fgets(l, sizeof(l), f))
      if (strstr(l, "dwc3_msm_pmic_id"))
      {
         char *p = strchr(l, ':') + 1, *e; long v;
         for (n = 0; v = strtol(p, &e, 10), e != p; p = e) n += v;
      }
   if (f) fclose(f);
   return n;
}
static double zpg_now(int clk) { struct timespec t; clock_gettime(clk, &t); return t.tv_sec + t.tv_nsec / 1e9; }
static void zpg_sleep(void)
{
   struct input_event ev; char s[16]; bool wake = false;
   int i, irqs = zpg_id_irqs(), bl = zpg_get(ZPG_BL);
   bool host = irqs >= 0 && !access("/sys/bus/usb/devices/usb1", F_OK), pad = zpg_fd >= 0;
   /* BOOTTIME includes suspended time, MONOTONIC does not; the difference is the time really suspended */
   double b = zpg_now(CLOCK_BOOTTIME), m = zpg_now(CLOCK_MONOTONIC);
   command_event(CMD_EVENT_SAVE_FILES, NULL);
   command_event(CMD_EVENT_AUDIO_STOP, NULL);
   zpg_put(ZPG_BL, "0"); zpg_display(0);
   if (host)
   {
      if (pad) { close(zpg_fd); zpg_fd = -1; zpg_btn = 0; zpg_axes[0] = zpg_axes[1] = 0; }
      zpg_put(ZPG_USB "connect", "false"); /* same as moving the switch up: gamepad loses power, controller enters low power and drops its wakelock */
   }
   sync();
   zpg_put("/sys/power/autosleep", "mem");
   zpg_put("/sys/power/wake_unlock", "zpg");
   while (!wake && !frontend_driver_get_signal_handler_state())
   {
      struct pollfd p = { zpg_pow, POLLIN, 0 };
      if (poll(&p, 1, -1) < 0 && errno != EINTR) break;
      zpg_put("/sys/power/wake_lock", "zpg"); /* take the lock before reading the key, or we could be suspended right after */
      while (read(zpg_pow, &ev, sizeof(ev)) == (int)sizeof(ev))
         if (ev.type == EV_KEY && ev.code == KEY_POWER && ev.value == 1) wake = true;
      if (!wake) zpg_put("/sys/power/wake_unlock", "zpg");
   }
   zpg_put("/sys/power/wake_lock", "zpg");
   zpg_put("/sys/power/autosleep", "off");
   b = zpg_now(CLOCK_BOOTTIME) - b; m = zpg_now(CLOCK_MONOTONIC) - m;
   if (host)
   {
      /* If the switch moved, the kernel has already followed it. Do not force host mode then:
       * with a PC attached, both sides would drive power onto the USB line */
      host = zpg_id_irqs() == irqs;
      if (host) { zpg_put(ZPG_USB "bsv", "N"); zpg_put(ZPG_USB "id", "N"); zpg_put(ZPG_USB "connect", "true"); }
   }
   if (wake)
   {
      zpg_display(1);
      usleep(60000); /* let the panel show a picture before the backlight comes on */
      snprintf(s, sizeof(s), "%d", bl > 0 ? bl : 200); zpg_put(ZPG_BL, s);
      while (zpg_vol >= 0 && read(zpg_vol, &ev, sizeof(ev)) == (int)sizeof(ev)); /* drop volume presses made while asleep */
      zpg_vkey = 0;
      menu_state_get_ptr()->powerstate_last_time_us = 0; /* re-read the battery level now */
      /* resume the game once the gamepad is back; if it never returns, treat it as unplugged */
      for (i = 0; pad && !zpg_pad_find() && i < 50; i++) usleep(50000);
      if (pad && zpg_fd < 0) input_autoconfigure_disconnect(0, ZPG_NAME);
      command_event(CMD_EVENT_AUDIO_START, NULL);
   }
   RARCH_LOG("[ZPG] Slept %.1f s, suspended %.1f s; usb host %s, gamepad %s.\n", b, b - m,
         host ? "restored" : "untouched", zpg_fd >= 0 ? "ok" : "none");
}
static void zpg_power_poll(void)
{
   static double down; struct input_event ev; bool go = false;
   while (zpg_pow >= 0 && read(zpg_pow, &ev, sizeof(ev)) == (int)sizeof(ev))
   {
      if (ev.type != EV_KEY || ev.code != KEY_POWER) continue;
      if (ev.value == 1) down = ev.time.tv_sec + ev.time.tv_usec / 1e6;
      else if (!ev.value)
      { /* the release of the wake-up press has no matching down, so it does not sleep again */
         if (down > 0 && ev.time.tv_sec + ev.time.tv_usec / 1e6 - down < 1.2) go = true;
         down = 0;
      }
   }
   if (go) zpg_sleep();
}
/* ---- Volume keys ----
 * The kernel's gpio-keys sends no auto-repeat (no EV_REP), so repeating while held is done here.
 * Whether Select is down at the moment of the press decides between brightness and volume for that whole press. */
static void zpg_vol_step(void)
{
   if (zpg_vbl) zpg_brightness(zpg_vkey == KEY_VOLUMEUP ? 1 : -1);
   else command_event(zpg_vkey == KEY_VOLUMEUP ? CMD_EVENT_VOLUME_UP : CMD_EVENT_VOLUME_DOWN, NULL);
}
static void zpg_vol_poll(void)
{
   struct input_event ev;
   while (zpg_vol >= 0 && read(zpg_vol, &ev, sizeof(ev)) == (int)sizeof(ev))
   {
      if (ev.type != EV_KEY || (ev.code != KEY_VOLUMEUP && ev.code != KEY_VOLUMEDOWN)) continue;
      if (ev.value == 1)
      {
         zpg_vkey = ev.code; zpg_vbl = zpg_btn >> 8 & 1;
         zpg_vol_step(); zpg_vnext = zpg_now(CLOCK_MONOTONIC) + 0.4;
      }
      else if (!ev.value && ev.code == zpg_vkey) zpg_vkey = 0;
   }
   if (zpg_vkey && zpg_now(CLOCK_MONOTONIC) >= zpg_vnext)
   {
      /* holding volume up stops at 0 dB (100%); above that sound can clip, so it takes single presses */
      if (zpg_vbl || zpg_vkey != KEY_VOLUMEUP || config_get_ptr()->floats.audio_volume < 0.0f) zpg_vol_step();
      zpg_vnext = zpg_now(CLOCK_MONOTONIC) + (zpg_vbl ? 0.2 : 0.06);
   }
}
static bool zpg_pad_find(void)
{
   struct dirent *e; DIR *d;
   if (zpg_fd >= 0) return true;
   if (!(d = opendir("/dev/input"))) return false;
   while (zpg_fd < 0 && (e = readdir(d)))
   {
      char p[300]; struct input_id id = {0}; int fd;
      if (strncmp(e->d_name, "event", 5)) continue;
      snprintf(p, sizeof(p), "/dev/input/%s", e->d_name);
      if ((fd = open(p, O_RDONLY | O_NONBLOCK)) < 0) continue;
      if (!ioctl(fd, EVIOCGID, &id) && id.vendor == 0x045e && id.product == 0x028e)
      {
         zpg_fd = fd; zpg_btn = 0; zpg_axes[0] = zpg_axes[1] = 0;
         RARCH_LOG("[ZPG] Gamepad at %s.\n", p);
      }
      else close(fd);
   }
   closedir(d);
   return zpg_fd >= 0;
}
static void zpg_pad_scan(void)
{
   if (zpg_fd < 0 && zpg_pad_find()) input_autoconfigure_connect(ZPG_NAME, NULL, NULL, "zpg", 0, 0x045e, 0x028e);
}
static void zpg_pad_gone(void)
{
   close(zpg_fd); zpg_fd = -1; zpg_btn = 0; zpg_axes[0] = zpg_axes[1] = 0;
   RARCH_LOG("[ZPG] Gamepad gone.\n");
   input_autoconfigure_disconnect(0, ZPG_NAME);
}
static void zpg_set(int b, int v) { if (v) zpg_btn |= 1u << b; else zpg_btn &= ~(1u << b); }
static void zpg_joypad_poll(void)
{
   struct input_event ev; char buf[2048]; int r;
   if (zpg_ino >= 0 && read(zpg_ino, buf, sizeof(buf)) > 0) zpg_pad_scan();
   zpg_vol_poll();
   zpg_power_poll();
   if (zpg_fd < 0) return;
   while ((r = read(zpg_fd, &ev, sizeof(ev))) == (int)sizeof(ev))
   {
      if (ev.type == EV_KEY)
      {
         static const struct { uint16_t c, b; } m[] = { {0x130,0},{0x131,1},{0x133,2},{0x134,3},{0x136,4},{0x137,5},
            {0x13d,6},{0x13e,7},{0x13a,8},{0x13b,9} };
         size_t i;
         for (i = 0; i < sizeof(m) / sizeof(*m); i++) if (m[i].c == ev.code) zpg_set(m[i].b, ev.value);
      }
      else if (ev.type == EV_ABS)
      {
         if (ev.code == ABS_HAT0Y) { zpg_set(12, ev.value < 0); zpg_set(13, ev.value > 0); }
         else if (ev.code == ABS_HAT0X) { zpg_set(14, ev.value < 0); zpg_set(15, ev.value > 0); }
         else if (ev.code <= ABS_Y) zpg_axes[ev.code] = ev.value < -32767 ? -32767 : ev.value > 32767 ? 32767 : ev.value;
      }
   }
   if (r < 0 && errno == ENODEV) zpg_pad_gone();
}
static void *zpg_joypad_init(void *data)
{
   if (zpg_ino < 0 && (zpg_ino = inotify_init()) >= 0)
   {
      fcntl(zpg_ino, F_SETFL, O_NONBLOCK);
      inotify_add_watch(zpg_ino, "/dev/input", IN_CREATE | IN_ATTRIB);
   }
   if (zpg_vol < 0) zpg_vol = zpg_key_open("gpio-keys");
   if (zpg_pow < 0 && (zpg_pow = zpg_key_open("qpnp_pon")) >= 0)
      ioctl(zpg_pow, _IOW('E', 0x91, int), 1); /* EVIOCSSUSPENDBLOCK: no suspend until the key event has been read */
   zpg_pad_scan();
   return (void*)-1;
}
static void zpg_joypad_destroy(void)
{
   if (zpg_fd >= 0) close(zpg_fd);
   if (zpg_ino >= 0) close(zpg_ino);
   if (zpg_vol >= 0) close(zpg_vol);
   if (zpg_pow >= 0) close(zpg_pow);
   zpg_fd = zpg_ino = zpg_vol = zpg_pow = -1; zpg_btn = 0; zpg_axes[0] = zpg_axes[1] = 0;
}
static bool zpg_joypad_query(unsigned p) { return p == 0 && zpg_fd >= 0; }
static int32_t zpg_joypad_button(unsigned p, uint16_t k) { return p == 0 && k < ZPG_NBTN && (zpg_btn >> k & 1); }
static void zpg_joypad_buttons(unsigned p, input_bits_t *s)
{ uint32_t b[1] = { p == 0 ? zpg_btn : 0 }; BIT256_CLEAR_ALL_PTR(s); BITS_COPY16_PTR(s, b[0]); }
static int16_t zpg_joypad_axis(unsigned p, uint32_t a)
{
   if (p) return 0;
   if (AXIS_NEG_GET(a) < 2) { int16_t v = zpg_axes[AXIS_NEG_GET(a)]; return v < 0 ? v : 0; }
   if (AXIS_POS_GET(a) < 2) { int16_t v = zpg_axes[AXIS_POS_GET(a)]; return v > 0 ? v : 0; }
   return 0;
}
static int16_t zpg_joypad_state(rarch_joypad_info_t *ji, const struct retro_keybind *binds, unsigned port)
{
   int i; int16_t ret = 0;
   for (i = 0; ji->joy_idx == 0 && i < RARCH_FIRST_CUSTOM_BIND; i++)
   {
      const uint64_t k = binds[i].joykey != NO_BTN ? binds[i].joykey : ji->auto_binds[i].joykey;
      const uint32_t a = binds[i].joyaxis != AXIS_NONE ? binds[i].joyaxis : ji->auto_binds[i].joyaxis;
      if ((uint16_t)k != NO_BTN && zpg_joypad_button(0, (uint16_t)k)) ret |= 1 << i;
      else if (a != AXIS_NONE && (float)abs(zpg_joypad_axis(0, a)) / 0x8000 > ji->axis_threshold) ret |= 1 << i;
   }
   return ret;
}
static const char *zpg_joypad_name(unsigned p) { return p == 0 && zpg_fd >= 0 ? ZPG_NAME : NULL; }
input_device_driver_t zpg_joypad = { zpg_joypad_init, zpg_joypad_query, zpg_joypad_destroy, zpg_joypad_button,
   zpg_joypad_state, zpg_joypad_buttons, zpg_joypad_axis, zpg_joypad_poll, NULL, NULL, NULL, NULL, zpg_joypad_name, "zpg" };

static void *zpg_input_init(const char *j) { return (void*)-1; }
static void zpg_input_free(void *d) { }
static uint64_t zpg_input_caps(void *d) { return (1 << RETRO_DEVICE_JOYPAD) | (1 << RETRO_DEVICE_ANALOG); }
input_driver_t input_zpg = { zpg_input_init, NULL, NULL, zpg_input_free, NULL, NULL, zpg_input_caps, "zpg", NULL, NULL, NULL };
