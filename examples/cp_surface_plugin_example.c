/* cp_surface_plugin_example.c — minimal EXAMPLE of the external-adapter contract (M26).
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Demonstrates the single symbol an external compositor adapter (e.g. cemck's
 * /display.so-style code) must export so cp_ilm_adapter can drive it via
 * `--backend external --adapter <this.so>`. This example only logs; a real plugin would
 * push frames to its own compositor/shared-memory path. It receives the user-supplied
 * cp_surface_cfg (layer_id/surface_id included) and must not invent IDs itself.
 *
 * Build (macOS):
 *   cc -O2 -std=c11 -dynamiclib -I hal/entrynav1 \
 *      tools/mac/cp_surface_plugin_example.c -o build/mac/display_plugin.dylib
 * Build (Linux):  cc -O2 -std=c11 -fPIC -shared -I hal/entrynav1 ... -o display_plugin.so
 */
#include "cp_surface_sink.h"
#include <stdio.h>
#include <stdlib.h>

typedef struct { long n; } ex;

static int p_open(cp_surface_sink *s, const cp_surface_cfg *c) {
    ex *e = calloc(1, sizeof *e); if (!e) return -1; s->state = e;
    printf("[plugin-example] open %dx%d layer_id=%ld surface_id=%ld\n",
           c->width, c->height, c->layer_id, c->surface_id);
    printf("[plugin-example] (a real plugin would bind to its own compositor here)\n");
    return 0;
}
static int p_submit(cp_surface_sink *s, const uint8_t *rgba, int w, int h, int stride) {
    (void)rgba; (void)stride; ex *e = s->state; e->n++;
    if (e->n == 1 || e->n % 30 == 0)
        printf("[plugin-example] got frame %ld (%dx%d)\n", e->n, w, h);
    return 0;
}
static void p_close(cp_surface_sink *s) {
    ex *e = s->state; if (e) { printf("[plugin-example] close, %ld frames\n", e->n); free(e); }
    s->state = NULL;
}

static const cp_surface_sink_vtbl VT = { "plugin-example", p_open, p_submit, p_close };

/* The one required export. */
const cp_surface_sink_vtbl *cp_surface_sink_plugin(void) { return &VT; }
