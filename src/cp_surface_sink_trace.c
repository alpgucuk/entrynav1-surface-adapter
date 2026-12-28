/* cp_surface_sink_trace.c — host-runnable "trace" backend.
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Issues NO real ILM/EGL calls. It logs the EXACT sequence of ILM operations the "ilm"
 * backend performs, plus frame cadence, so the whole pipeline (core H.264 -> decode ->
 * adapter -> surface) can be exercised and verified on a MacBook without libilm, EGL, a
 * running LayerManagerService, or any BMW file. This is a dry run of the real design, not
 * a synthetic BMW UI: no menu, no artwork, no BMW/CarPlay imagery is produced.
 */
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200112L   /* clock_gettime / CLOCK_MONOTONIC under strict -std=c11 */
#endif
#include "cp_surface_sink.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct {
    long frames;
    struct timespec t0, tlast;
} trace_state;

static double now_s(void) {
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

static int tr_open(cp_surface_sink *s, const cp_surface_cfg *c) {
    trace_state *st = calloc(1, sizeof(*st));
    if (!st) return -1;
    clock_gettime(CLOCK_MONOTONIC, &st->t0);
    st->tlast = st->t0;
    s->state = st;
    int dw = c->dst_w > 0 ? c->dst_w : c->width;
    int dh = c->dst_h > 0 ? c->dst_h : c->height;
    printf("[trace] would issue the following ILM (GENIVI) client sequence:\n");
    printf("[trace]   ilm_init()\n");
    if (c->surface_id >= 0)
        printf("[trace]   (match existing surface id=%ld via notification)\n", c->surface_id);
    printf("[trace]   ilm_surfaceCreate(nativehandle=<EGL/X11 window>, w=%d, h=%d,"
           " ILM_PIXELFORMAT_RGBA_8888, &sid)\n", c->width, c->height);
    printf("[trace]   ilm_surfaceSetSourceRectangle(sid, 0, 0, %d, %d)\n", c->width, c->height);
    printf("[trace]   ilm_surfaceSetDestinationRectangle(sid, %d, %d, %d, %d)\n",
           c->dst_x, c->dst_y, dw, dh);
    if (c->layer_id >= 0)
        printf("[trace]   ilm_layerAddSurface(layer=%ld, sid)\n", c->layer_id);
    else
        printf("[trace]   ilm_layerAddSurface(layer=<UNSET>, sid)   <-- BMW layer_id not"
               " supplied; the 'ilm' backend REFUSES here (never guessed)\n");
    printf("[trace]   ilm_surfaceSetVisibility(sid, ILM_TRUE)\n");
    printf("[trace]   ilm_commitChanges()\n");
    printf("[trace] per frame: upload RGBA -> EGL/GLES2 texture, draw, eglSwapBuffers,"
           " ilm_commitChanges()\n");
    return 0;
}

static int tr_submit(cp_surface_sink *s, const uint8_t *rgba, int w, int h, int stride) {
    (void)rgba;
    trace_state *st = s->state;
    st->frames++;
    double t = now_s(), dt = t - (st->tlast.tv_sec + st->tlast.tv_nsec / 1e9);
    if (s->cfg.verbose) {
        printf("[trace] frame %ld  %dx%d stride=%d  (+%.3fs)\n", st->frames, w, h, stride, dt);
    } else if (st->frames == 1 || st->frames % 30 == 0) {
        double el = t - (st->t0.tv_sec + st->t0.tv_nsec / 1e9);
        printf("[trace] frame %ld  %dx%d  %.1f fps avg\n",
               st->frames, w, h, st->frames / (el > 0 ? el : 1));
    }
    clock_gettime(CLOCK_MONOTONIC, &st->tlast);
    return 0;
}

static void tr_close(cp_surface_sink *s) {
    trace_state *st = s->state;
    printf("[trace] teardown: ilm_surfaceSetVisibility(sid, ILM_FALSE);"
           " ilm_surfaceRemove(sid); ilm_destroy()\n");
    if (st) { printf("[trace] total frames: %ld\n", st->frames); free(st); }
    s->state = NULL;
}

const cp_surface_sink_vtbl cp_sink_trace = { "trace", tr_open, tr_submit, tr_close };
