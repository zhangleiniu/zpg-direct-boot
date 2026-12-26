// SPDX-License-Identifier: GPL-3.0-or-later
// ZPG daemon: takes over a few jobs the Android framework normally does.
//   zpgd held <sec>  returns 0 if a volume key is held during that time, 1 otherwise
//   zpgd daemon      stub binder services + volume setup + headphone detection + hold power to shut down
#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <linux/android/binder.h>
#define LOG(...)                                                                                                       \
   do {                                                                                                                \
      fprintf(stderr, "[zpgd] " __VA_ARGS__);                                                                          \
      fputc('\n', stderr);                                                                                             \
      fflush(stderr);                                                                                                  \
   } while (0)
#define JACK "msm8974-taiko-mtp-snd-card Headset Jack"
#define BIT(a, n) ((a)[(n) / 32] >> ((n) % 32) & 1)

static int open_input(const char *name) {
   char p[64], n[80];
   for (int i = 0; i < 20; i++) {
      snprintf(p, 64, "/dev/input/event%d", i);
      int fd = open(p, O_RDONLY | O_NONBLOCK);
      if (fd < 0)
         continue;
      n[0] = 0;
      ioctl(fd, EVIOCGNAME(79), n);
      if (!strcmp(n, name))
         return fd;
      close(fd);
   }
   return -1;
}

static int held(int sec) {
   int fd = open_input("gpio-keys");
   if (fd < 0)
      return 1;
   for (int i = 0; i < sec * 20; i++) {
      uint32_t k[KEY_MAX / 32 + 1] = {0};
      ioctl(fd, EVIOCGKEY(sizeof k), k);
      if (BIT(k, KEY_VOLUMEUP) || BIT(k, KEY_VOLUMEDOWN))
         return 0;
      usleep(50000);
   }
   return 1;
}

/* ---- Stub services. Android's "permission" service lives in the framework; without it, mediaserver blocks forever on
 * a request to set the volume. No third-party apps run in this mode, so every request is granted.
 * Speaks the kernel binder protocol directly to avoid depending on private C++ interfaces. ---- */
#define FL(a, b, c, d) (((a) << 24) | ((b) << 16) | ((c) << 8) | (d))
static size_t put16(uint8_t *b, size_t o, const char *s) {
   uint32_t n = strlen(s);
   memcpy(b + o, &n, 4);
   o += 4;
   for (uint32_t i = 0; i <= n; i++) {
      uint16_t c = i < n ? (uint8_t)s[i] : 0;
      memcpy(b + o, &c, 2);
      o += 2;
   }
   while (o & 3)
      b[o++] = 0;
   return o;
}
static int bio(int fd, void *w, size_t wn, void *r, size_t rn, size_t *got) {
   struct binder_write_read x = {0};
   x.write_buffer = (uintptr_t)w;
   x.write_size = wn;
   x.read_buffer = (uintptr_t)r;
   x.read_size = rn;
   int e = ioctl(fd, BINDER_WRITE_READ, &x);
   if (got)
      *got = x.read_consumed;
   return e;
}
static void permission_service(void) {
   int fd = open("/dev/binder", O_RDWR | O_CLOEXEC);
   if (fd < 0) {
      LOG("binder open failed");
      return;
   }
   mmap(0, 128 * 1024, PROT_READ, MAP_PRIVATE, fd, 0);
   // batterystats: mediaserver waits about 5 s for it at startup; answering "OK" to every call is enough
   static const char *const names[] = {"permission", "batterystats"};
   int cur = 0;
   static uint8_t d[256];
   size_t o;
   uint32_t zero = 0;
   static binder_size_t off;
   struct __attribute__((packed)) {
      uint32_t c;
      struct binder_transaction_data t;
   } w;
again:
   o = 4;
   memcpy(d, &zero, 4);
   o = put16(d, o, "android.os.IServiceManager");
   o = put16(d, o, names[cur]);
   off = o;
   struct flat_binder_object f;
   memset(&f, 0, sizeof f);
   f.hdr.type = BINDER_TYPE_BINDER;
   f.flags = 0x7f | FLAT_BINDER_FLAG_ACCEPTS_FDS;
   f.binder = f.cookie = cur + 1;
   memcpy(d + o, &f, sizeof f);
   o += sizeof f;
   memcpy(d + o, &zero, 4);
   o += 4;
   memset(&w, 0, sizeof w);
   w.c = BC_TRANSACTION;
   w.t.code = 3;
   w.t.data_size = o;
   w.t.offsets_size = sizeof off;
   w.t.data.ptr.buffer = (uintptr_t)d;
   w.t.data.ptr.offsets = (uintptr_t)&off;
   if (cur)
      goto send;
   static uint8_t r[1024], out[1024];
   size_t wn = 0, got;
   int entered = 0;
send:
   memcpy(out + wn, &w, sizeof w);
   wn += sizeof w;
   for (;;) {
      if (bio(fd, out, wn, r, sizeof r, &got) < 0) {
         usleep(10000);
         wn = 0;
         continue;
      }
      wn = 0;
      size_t p = 0;
      int reg = 0;
      while (p < got) {
         uint32_t c;
         memcpy(&c, r + p, 4);
         p += 4;
         uint8_t *a = r + p;
         p += _IOC_SIZE(c);
         if (c == BR_REPLY) {
            struct binder_transaction_data t;
            memcpy(&t, a, sizeof t);
            int st = (t.flags & TF_STATUS_CODE) ? *(int *)(uintptr_t)t.data.ptr.buffer : 0;
            LOG("%s service registered, status %d", names[cur], st);
            uint32_t k = BC_FREE_BUFFER;
            memcpy(out + wn, &k, 4);
            wn += 4;
            binder_uintptr_t b = t.data.ptr.buffer;
            memcpy(out + wn, &b, sizeof b);
            wn += sizeof b;
            reg = 1;
         } else if ((c == BR_DEAD_REPLY || c == BR_FAILED_REPLY) && !entered) {
            LOG("%s register failed 0x%x, retrying", names[cur], c);
            usleep(100000);
            memcpy(out + wn, &w, sizeof w);
            wn += sizeof w;
         } else if (c == BR_INCREFS || c == BR_ACQUIRE) {
            uint32_t k = c == BR_INCREFS ? BC_INCREFS_DONE : BC_ACQUIRE_DONE;
            memcpy(out + wn, &k, 4);
            wn += 4;
            memcpy(out + wn, a, sizeof(struct binder_ptr_cookie));
            wn += sizeof(struct binder_ptr_cookie);
         } else if (c == BR_TRANSACTION) {
            struct binder_transaction_data t;
            memcpy(&t, a, sizeof t);
            uint32_t k = BC_FREE_BUFFER;
            memcpy(out + wn, &k, 4);
            wn += 4;
            binder_uintptr_t b = t.data.ptr.buffer;
            memcpy(out + wn, &b, sizeof b);
            wn += sizeof b;
            if (!(t.flags & TF_ONE_WAY)) {
               static uint32_t yes[2] = {0, 1};
               struct binder_transaction_data y;
               memset(&y, 0, sizeof y);
               y.data_size = 8;
               y.data.ptr.buffer = (uintptr_t)yes;
               y.data.ptr.offsets = (uintptr_t)yes;
               k = BC_REPLY;
               memcpy(out + wn, &k, 4);
               wn += 4;
               memcpy(out + wn, &y, sizeof y);
               wn += sizeof y;
            }
         }
      }
      if (reg && !entered && cur < 1) {
         cur++;
         goto again;
      }
      if (reg && !entered) {
         uint32_t k = BC_ENTER_LOOPER;
         memcpy(out + wn, &k, 4);
         wn += 4;
         entered = 1;
      }
   }
}

/* ---- Audio ---- */
enum { SPK = 2, HEADSET = 4, HEADPHONE = 8, DEF = 0x40000000 };
static int (*initv)(int, int, int);
static int (*setv)(int, int, unsigned);
static int (*conn)(unsigned, int, const char *);
static int audio_init(void) {
   void *h = dlopen("libmedia.so", RTLD_NOW);
   if (!h) {
      LOG("%s", dlerror());
      return -1;
   }
   *(void **)&initv = dlsym(h, "_ZN7android11AudioSystem16initStreamVolumeE19audio_stream_type_tii");
   *(void **)&setv = dlsym(h, "_ZN7android11AudioSystem20setStreamVolumeIndexE19audio_stream_type_tij");
   *(void **)&conn = dlsym(h, "_ZN7android11AudioSystem24setDeviceConnectionStateEj24audio_policy_dev_state_tPKc");
   if (!initv || !setv || !conn) {
      LOG("audio symbols missing");
      return -1;
   }
   int r = 0;
   for (int s = 0; s < 10; s++)
      r |= initv(s, 0, 15); // same as the Android settings on this device: speaker 11, headphones 8
   int a = setv(3, 11, DEF), b = setv(3, 11, SPK), c = setv(3, 8, HEADSET), d = setv(3, 8, HEADPHONE);
   LOG("audio init %d, volume %d %d %d %d", r, a, b, c, d);
   return 0;
}

static void put(const char *f, const char *s) {
   int fd = open(f, O_WRONLY);
   if (fd < 0)
      return;
   write(fd, s, strlen(s));
   close(fd);
}
static void daemon_main(void) {
   if (!fork()) {
      permission_service();
      _exit(1);
   }
   usleep(300000);
   int aok = !audio_init();
   int pw = open_input("qpnp_pon"), jk = open_input(JACK);
   if (pw >= 0)
      ioctl(pw, _IOW('E', 0x91, int), 1);
   LOG("power fd %d, jack fd %d", pw, jk);
   unsigned plugged = 0;
   struct timespec t;
   double down = 0;
   struct pollfd p[2] = {{pw, POLLIN}, {jk, POLLIN}};
   for (int tries = 0;;) {
      if (jk < 0 && tries < 60) {
         jk = open_input(JACK);
         p[1].fd = jk;
         tries++;
         if (jk >= 0)
            LOG("jack fd %d after %d tries", jk, tries);
      } // the sound card shows up after this program starts
      uint32_t sw = 0;
      if (jk >= 0)
         ioctl(jk, EVIOCGSW(sizeof sw), &sw);
      unsigned dev = (sw >> SW_HEADPHONE_INSERT & 1) ? ((sw >> SW_MICROPHONE_INSERT & 1) ? HEADSET : HEADPHONE) : 0;
      if (aok && dev != plugged) {
         if (plugged)
            conn(plugged, 0, "");
         if (dev)
            conn(dev, 1, "");
         LOG("headphone %u -> %u", plugged, dev);
         plugged = dev;
      }
      poll(p, 2, down ? 100 : jk < 0 && tries < 60 ? 500 : -1);
      struct input_event e;
      clock_gettime(CLOCK_MONOTONIC, &t);
      double n = t.tv_sec + t.tv_nsec / 1e9;
      while (jk >= 0 && read(jk, &e, sizeof e) == sizeof e)
         ;
      while (pw >= 0 && read(pw, &e, sizeof e) == sizeof e)
         if (e.type == EV_KEY && e.code == KEY_POWER) {
            down = e.value ? (down ? down : n) : 0;
            put(e.value ? "/sys/power/wake_lock" : "/sys/power/wake_unlock", "zpgd");
         } // no suspend while the key is held, so the 1.5 s can elapse
      if (down && n - down > 1.5) {
         LOG("power held: shutting down");
         system("echo 0 > /sys/class/leds/lcd-backlight/brightness; echo 1 > /dev/.zpg_off; killall retroarch; sleep "
                "6; sync; /system/bin/reboot -p");
         pause();
      }
   }
}
int main(int c, char **v) {
   if (c > 2 && !strcmp(v[1], "held"))
      return held(atoi(v[2]));
   if (c > 1 && !strcmp(v[1], "daemon")) {
      daemon_main();
   }
   fprintf(stderr, "zpgd held <sec> | daemon\n");
   return 2;
}
