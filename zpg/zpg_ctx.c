/* SPDX-License-Identifier: GPL-3.0-or-later
 * RetroArch graphics context driver: SurfaceFlinger window + EGL */
#include "zpg_window.c"
#include <time.h>
#include <sys/system_properties.h>
#include "../retroarch/gfx/common/egl_common.h"
#include "../retroarch/frontend/frontend_driver.h"
#include "../retroarch/configuration.h"
#include "../retroarch/verbosity.h"
typedef struct { egl_ctx_data_t egl; int w, h; } zpg_ctx_t;
static bool zpg_es3;
static void zpg_ctx_destroy(void *data)
{ zpg_ctx_t *z = (zpg_ctx_t*)data; if (z) { egl_destroy(&z->egl); free(z); } }
static void *zpg_ctx_init(void *vd)
{
   EGLint n, major, minor;
   EGLint attr[] = { EGL_RENDERABLE_TYPE, zpg_es3 ? 0x40 : EGL_OPENGL_ES2_BIT, EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
      EGL_BLUE_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_RED_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE };
   zpg_ctx_t *z = (zpg_ctx_t*)calloc(1, sizeof(*z));
   if (!z) return NULL;
   frontend_driver_install_signal_handler();
   z->egl.use_hw_ctx = true;
   if (!zpg_window_get(&z->w, &z->h)) { RARCH_ERR("[ZPG] No SurfaceFlinger window.\n"); free(z); return NULL; }
   if (!egl_init_context(&z->egl, EGL_NONE, EGL_DEFAULT_DISPLAY, &major, &minor, &n, attr, NULL))
   { egl_report_error(); zpg_ctx_destroy(z); return NULL; }
   RARCH_LOG("[ZPG] %dx%d, EGL %d.%d, GLES%d.\n", z->w, z->h, major, minor, zpg_es3 ? 3 : 2);
   return z;
}
static bool zpg_ctx_set_video_mode(void *data, unsigned w, unsigned h, bool fs)
{
   zpg_ctx_t *z = (zpg_ctx_t*)data;
   EGLint ca[] = { EGL_CONTEXT_CLIENT_VERSION, zpg_es3 ? 3 : 2, EGL_NONE };
   if (!egl_create_context(&z->egl, ca) || !egl_create_surface(&z->egl, zpg_win))
   { egl_report_error(); return false; }
   return true;
}
static void zpg_ctx_size(void *data, unsigned *w, unsigned *h)
{ zpg_ctx_t *z = (zpg_ctx_t*)data; *w = z->w; *h = z->h; }
static float zpg_ctx_hz(void *data) { return 58.9f; } /* measured */
static void zpg_ctx_check(void *data, bool *quit, bool *resize, unsigned *w, unsigned *h)
{
   unsigned nw, nh; zpg_ctx_size(data, &nw, &nh);
   if (nw != *w || nh != *h) { *w = nw; *h = nh; *resize = true; }
   *quit = (bool)frontend_driver_get_signal_handler_state();
}
static void zpg_ctx_input(void *data, const char *name, input_driver_t **in, void **in_data)
{
   void *p = input_driver_init_wrap(&input_zpg, name);
   *in = p ? &input_zpg : NULL; *in_data = p;
}
static enum gfx_ctx_api zpg_ctx_api(void *data) { return GFX_CTX_OPENGL_ES_API; }
static bool zpg_ctx_bind(void *data, enum gfx_ctx_api api, unsigned major, unsigned minor)
{ if (major) zpg_es3 = major >= 3; return api == GFX_CTX_OPENGL_ES_API; }
static bool zpg_ctx_focus(void *data) { return true; }
static bool zpg_ctx_ss(void *data, bool e) { return false; }
static void zpg_ctx_swap_interval(void *data, int i) { egl_set_swap_interval(&((zpg_ctx_t*)data)->egl, i); }
static void zpg_ctx_swap(void *data)
{
   static bool shown;
   egl_swap_buffers(&((zpg_ctx_t*)data)->egl);
   if (!shown)
   { /* first frame is out: stop the boot animation only now, so there is no black gap */
      struct timespec t; shown = true; clock_gettime(CLOCK_BOOTTIME, &t);
      __system_property_set("service.bootanim.exit", "1"); __system_property_set("ctl.stop", "bootanim");
      RARCH_LOG("[ZPG] First frame at %.2f s after kernel start.\n", t.tv_sec + t.tv_nsec / 1e9);
   }
}
static void zpg_ctx_hw(void *data, bool e) { egl_bind_hw_render(&((zpg_ctx_t*)data)->egl, e); }
static uint32_t zpg_ctx_get_flags(void *data)
{ uint32_t f = 0; BIT32_SET(f, GFX_CTX_FLAGS_SHADERS_GLSL); return f; }
static void zpg_ctx_set_flags(void *data, uint32_t f) { }
const gfx_ctx_driver_t gfx_ctx_zpg = {
   zpg_ctx_init, zpg_ctx_destroy, zpg_ctx_api, zpg_ctx_bind, zpg_ctx_swap_interval, zpg_ctx_set_video_mode,
   zpg_ctx_size, zpg_ctx_hz, NULL, NULL, NULL, NULL, NULL, NULL, zpg_ctx_check, NULL, zpg_ctx_focus, zpg_ctx_ss,
   false, zpg_ctx_swap, zpg_ctx_input, egl_get_proc_address, NULL, NULL, NULL, "zpg",
   zpg_ctx_get_flags, zpg_ctx_set_flags, zpg_ctx_hw, NULL, NULL };
