// SPDX-License-Identifier: GPL-3.0-or-later
// Virtual gamepad for testing (uinput, same ID as the built-in pad). Usage: vpad key:hold_ms ... ; "wait:ms" pauses
#include <fcntl.h>
#include <linux/uinput.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
static int fd;
static void ev(int t, int c, int v) {
   struct input_event e = {0};
   e.type = t;
   e.code = c;
   e.value = v;
   write(fd, &e, sizeof e);
   e.type = 0;
   e.code = 0;
   e.value = 0;
   write(fd, &e, sizeof e);
}
int main(int n, char **a) {
   static const struct {
      const char *s;
      int t, c, v;
   } k[] = {{"a", 1, 0x130, 1},      {"b", 1, 0x131, 1},     {"x", 1, 0x133, 1},  {"y", 1, 0x134, 1},
            {"l1", 1, 0x136, 1},     {"r1", 1, 0x137, 1},    {"l2", 1, 0x13d, 1}, {"r2", 1, 0x13e, 1},
            {"select", 1, 0x13a, 1}, {"start", 1, 0x13b, 1}, {"up", 3, 0x11, -1}, {"down", 3, 0x11, 1},
            {"left", 3, 0x10, -1},   {"right", 3, 0x10, 1}};
   int N = sizeof k / sizeof *k;
   fd = open("/dev/uinput", O_WRONLY);
   if (fd < 0) {
      perror("uinput");
      return 1;
   }
   ioctl(fd, UI_SET_EVBIT, EV_KEY);
   ioctl(fd, UI_SET_EVBIT, EV_ABS);
   for (int i = 0; i < N; i++)
      ioctl(fd, k[i].t == 1 ? UI_SET_KEYBIT : UI_SET_ABSBIT, k[i].c);
   ioctl(fd, UI_SET_ABSBIT, 0);
   ioctl(fd, UI_SET_ABSBIT, 1);
   struct uinput_user_dev u = {0};
   strcpy(u.name, "zpg virtual pad");
   u.id.bustype = 3;
   u.id.vendor = 0x45e;
   u.id.product = 0x28e;
   for (int i = 0; i < 2; i++) {
      u.absmin[i] = -32768;
      u.absmax[i] = 32767;
      u.absmin[16 + i] = -1;
      u.absmax[16 + i] = 1;
   }
   write(fd, &u, sizeof u);
   if (ioctl(fd, UI_DEV_CREATE)) {
      perror("create");
      return 1;
   }
   sleep(1);
   for (int i = 1; i < n; i++) {
      char *c = strchr(a[i], ':');
      int ms = c ? atoi(c + 1) : 120;
      if (c)
         *c = 0;
      for (int j = 0; j < N; j++)
         if (!strcmp(a[i], k[j].s)) {
            ev(k[j].t, k[j].c, k[j].v);
            usleep(ms * 1000);
            ev(k[j].t, k[j].c, 0);
            ms = 250;
         }
      usleep(ms * 1000);
   }
   ioctl(fd, UI_DEV_DESTROY);
   return 0;
}
