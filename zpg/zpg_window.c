/* SPDX-License-Identifier: GPL-3.0-or-later
 * Gets a full-screen landscape window from SurfaceFlinger with no Android framework running (Android 5.1, 32-bit ARM).
 * libgui is a private C++ interface, so its functions are called by mangled symbol name.
 * ARM convention: functions returning sp<> take the address of the return value as the first argument. */
#include <dlfcn.h>
#include <stdlib.h>
#include <unistd.h>
#include <android/native_window.h>
typedef struct { void *p; } zsp;
static ANativeWindow *zpg_win;
static int zpg_w, zpg_h;
static void (*zpg_pwr)(zsp*, int);
static zsp zpg_disp;
/* Panel power: 1 on, 0 off */
static void zpg_display(int on) { if (zpg_pwr) zpg_pwr(&zpg_disp, on ? 2 : 0); }

static ANativeWindow *zpg_window_get(int *w, int *h)
{
   void *g, *u, *b, *c, *name[4] = {0};
   zsp ps = {0}, d = {0}, sc = {0}, s = {0};
   unsigned di[64] = {0};
   int o, prect[4] = {0};
   if (zpg_win) { *w = zpg_w; *h = zpg_h; return zpg_win; }
   g = dlopen("libgui.so", RTLD_NOW); u = dlopen("libutils.so", RTLD_NOW); b = dlopen("libbinder.so", RTLD_NOW);
   if (!g || !u || !b) return NULL;
#define ZSYM(v, h, n) *(void**)&v = dlsym(h, n); if (!v) return NULL
#define ZSCC "_ZN7android21SurfaceComposerClient"
#define ZIB "RKNS_2spINS_7IBinderEEE"
   void (*self)(zsp*), (*pool)(void*), (*s8)(void*, const char*), (*inc)(void*, const void*), (*ctor)(void*);
   int (*chk)(void*), (*info)(zsp*, void*), (*lay)(void*, int), (*show)(void*);
   void (*disp)(zsp*, int), (*pwr)(zsp*, int), (*op)(void), (*cl)(int), (*surf)(zsp*, void*);
   void (*mk)(zsp*, void*, void*, unsigned, unsigned, int, unsigned);
   int (*matrix)(void*, float, float, float, float), (*pos)(void*, float, float);
   void (*stack)(zsp*, unsigned), (*proj)(zsp*, unsigned, int*, int*);
   ZSYM(self, b, "_ZN7android12ProcessState4selfEv");
   ZSYM(pool, b, "_ZN7android12ProcessState15startThreadPoolEv");
   ZSYM(s8, u, "_ZN7android7String8C1EPKc");
   ZSYM(inc, u, "_ZNK7android7RefBase9incStrongEPKv");
   ZSYM(ctor, g, ZSCC "C1Ev");
   ZSYM(chk, g, "_ZNK7android21SurfaceComposerClient9initCheckEv");
   ZSYM(disp, g, ZSCC "17getBuiltInDisplayEi");
   ZSYM(info, g, ZSCC "14getDisplayInfoE" ZIB "PNS_11DisplayInfoE");
   ZSYM(pwr, g, ZSCC "19setDisplayPowerModeE" ZIB "i");
   ZSYM(stack, g, ZSCC "20setDisplayLayerStackE" ZIB "j");
   ZSYM(proj, g, ZSCC "20setDisplayProjectionE" ZIB "jRKNS_4RectES8_");
   ZSYM(mk, g, ZSCC "13createSurfaceERKNS_7String8Ejjij");
   ZSYM(op, g, ZSCC "21openGlobalTransactionEv");
   ZSYM(cl, g, ZSCC "22closeGlobalTransactionEb");
   ZSYM(lay, g, "_ZN7android14SurfaceControl8setLayerEi");
   ZSYM(show, g, "_ZN7android14SurfaceControl4showEv");
   ZSYM(matrix, g, "_ZN7android14SurfaceControl9setMatrixEffff");
   ZSYM(pos, g, "_ZN7android14SurfaceControl11setPositionEff");
   ZSYM(surf, g, "_ZNK7android14SurfaceControl10getSurfaceEv");
   self(&ps); pool(ps.p);
   c = calloc(1, 1024); ctor(c); inc(c, &zpg_win);
   if (chk(c)) return NULL;
   disp(&d, 0);
   if (!d.p || info(&d, di)) return NULL;
   zpg_pwr = pwr; zpg_disp = d;
   zpg_display(1);
   zpg_w = di[1]; zpg_h = di[0]; /* portrait panel used sideways */
   s8(name, "zpg");
   mk(&sc, c, name, zpg_w, zpg_h, 1 /* RGBA_8888 */, 0x400 /* opaque */);
   if (!sc.p) return NULL;
   prect[2] = di[0]; prect[3] = di[1];
   op(); stack(&d, 0); proj(&d, 0, prect, prect);
   /* Without the framework, SurfaceFlinger on this device ignores the display rotation (orient stays 0),
    * so keep the display in portrait and rotate only this layer by 90 degrees:
    * x' = 720 - y, y' = x (same direction as Android landscape, orient=1) */
   matrix(sc.p, 0, 1, -1, 0); pos(sc.p, di[0], 0);
   lay(sc.p, 0x40000000); show(sc.p); cl(0);
   surf(&s, sc.p);
   if (!s.p) return NULL;
   for (o = 0; o <= 32; o += 4) /* find the ANativeWindow base inside Surface */
      if (*(int*)((char*)s.p + o) == 0x5f776e64) { zpg_win = (ANativeWindow*)((char*)s.p + o); break; }
   *w = zpg_w; *h = zpg_h;
   return zpg_win;
}
