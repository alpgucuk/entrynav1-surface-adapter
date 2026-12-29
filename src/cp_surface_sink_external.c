/* cp_surface_sink_external.c — pluggable external-adapter backend.
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Loads a shared object (cfg->external_path) that implements OUR documented contract and
 * delegates every call to it. This is the seam by which cemck's compositor adapter (his
 * /display.so-style code), or any future adapter, can be connected LATER without us
 * guessing or reimplementing its internals. We define only OUR side of the boundary.
 *
 * CONTRACT the .so must export (C linkage):
 *     const cp_surface_sink_vtbl *cp_surface_sink_plugin(void);
 * Returning a vtable whose open/submit/close implement the same semantics as the other
 * backends. The vtable's open() receives the same cp_surface_cfg (including any BMW
 * layer_id/surface_id the user supplied); the plugin — not us — owns how it reaches the
 * real compositor. We pass data through unchanged and never fabricate IDs.
 */
#include "cp_surface_sink.h"
#include <stdio.h>
#include <stdlib.h>
#include <dlfcn.h>

typedef struct {
    void *handle;
    const cp_surface_sink_vtbl *inner;
    void *inner_state;
} ext_state;

/* The plugin's own sink object; we give it a private cp_surface_sink so its state is
 * independent of ours. */
typedef const cp_surface_sink_vtbl *(*plugin_entry)(void);

static int ex_open(cp_surface_sink *s, const cp_surface_cfg *c) {
    if (!c->external_path) {
        fprintf(stderr, "[external] no adapter path (--adapter <path.so>)\n");
        return -1;
    }
    void *h = dlopen(c->external_path, RTLD_NOW | RTLD_LOCAL);
    if (!h) { fprintf(stderr, "[external] dlopen failed: %s\n", dlerror()); return -1; }
    dlerror();
    plugin_entry entry = (plugin_entry)dlsym(h, "cp_surface_sink_plugin");
    const char *e = dlerror();
    if (e || !entry) {
        fprintf(stderr, "[external] missing symbol cp_surface_sink_plugin: %s\n",
                e ? e : "(null)");
        dlclose(h); return -1;
    }
    const cp_surface_sink_vtbl *inner = entry();
    if (!inner || !inner->open || !inner->submit || !inner->close) {
        fprintf(stderr, "[external] plugin returned an incomplete vtable\n");
        dlclose(h); return -1;
    }
    ext_state *st = calloc(1, sizeof(*st));
    if (!st) { dlclose(h); return -1; }
    st->handle = h; st->inner = inner;
    s->state = st;
    printf("[external] loaded adapter '%s' (vtable '%s')\n",
           c->external_path, inner->name ? inner->name : "?");
    /* Delegate open to the plugin, reusing our sink object for its state slot. */
    void *saved = s->state; s->state = NULL;
    int rc = inner->open(s, c);
    st->inner_state = s->state;      /* whatever the plugin stored */
    s->state = saved;                /* restore our wrapper state */
    if (rc != 0) {
        /* Fail closed (coldos96, issue #4): a refusing plugin unwinds its OWN partial
         * state (like the ILM backend), so we do NOT call its close(); but wrapper-owned
         * resources — the dlopen handle and our ext_state — must still be released, and
         * s->state cleared, so the top-level open leaks neither memory nor a loader ref. */
        dlclose(st->handle);
        free(st);
        s->state = NULL;
        return rc;
    }
    return rc;
}

static int ex_submit(cp_surface_sink *s, const uint8_t *rgba, int w, int h, int stride) {
    ext_state *st = s->state;
    void *saved = s->state; s->state = st->inner_state;
    int rc = st->inner->submit(s, rgba, w, h, stride);
    st->inner_state = s->state; s->state = saved;
    return rc;
}

static void ex_close(cp_surface_sink *s) {
    ext_state *st = s->state;
    if (!st) return;
    void *saved = s->state; s->state = st->inner_state;
    st->inner->close(s);
    s->state = saved;
    if (st->handle) dlclose(st->handle);
    free(st);
    s->state = NULL;
}

const cp_surface_sink_vtbl cp_sink_external = { "external", ex_open, ex_submit, ex_close };
