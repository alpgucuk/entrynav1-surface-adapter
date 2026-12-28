/* cp_hash_plugin.c — conformance hashing plugin (external-adapter contract).
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * An external backend plugin (loaded via `cp_ilm_adapter --backend external --adapter
 * <this.so>`) that, for every submitted frame, records a comparable manifest line:
 *
 *     frame=<n> w=<w> h=<h> stride=<stride> format=RGBA8888 fnv1a64=<16 hex>
 *
 * and a final summary:  frames=<N> all_hash=<16 hex> (hash over every per-frame hash).
 *
 * This drives the REAL adapter plugin seam — the same seam a partner compositor adapter
 * (e.g. EntryNavLab's) plugs into — so the two implementations can be compared on frame
 * count, per-pixel hash, stride and colour format for one identical 800x480 input.
 *
 * HASH (see test/CONFORMANCE.md): FNV-1a 64-bit over the TIGHTLY-PACKED pixels only
 * (w*4 bytes per row; any stride padding is excluded), rows top-to-bottom. This makes the
 * hash independent of a buffer's stride, so adapters using different row padding still
 * agree when the visible pixels match.
 *
 * Output goes to the file named by env CP_HASH_OUT, else to stderr.
 *
 * Build (macOS):
 *   cc -O2 -std=c11 -dynamiclib -I../include cp_hash_plugin.c -o ../../build/cp_hash_plugin.dylib
 * Build (Linux/ARM):
 *   cc -O2 -std=c11 -fPIC -shared -I../include cp_hash_plugin.c -o cp_hash_plugin.so
 */
#include "cp_surface_sink.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>

#define FNV64_OFFSET 1469598103934665603ULL
#define FNV64_PRIME  1099511628211ULL

typedef struct {
    FILE *out;
    long  n;
    uint64_t all;   /* FNV-1a over the sequence of per-frame hashes (8 bytes each, LE) */
} hs;

static uint64_t fnv1a_bytes(uint64_t h, const uint8_t *p, size_t n) {
    for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= FNV64_PRIME; }
    return h;
}

static int h_open(cp_surface_sink *s, const cp_surface_cfg *c) {
    (void)c;
    hs *e = calloc(1, sizeof *e); if (!e) return -1;
    const char *path = getenv("CP_HASH_OUT");
    e->out = (path && *path) ? fopen(path, "w") : stderr;
    if (!e->out) { perror("cp_hash_plugin: fopen"); free(e); return -1; }
    e->all = FNV64_OFFSET;
    s->state = e;
    fprintf(e->out, "# cp_hash_plugin manifest; fnv1a64 over packed RGBA8888 (w*4 per row)\n");
    fflush(e->out);
    return 0;
}

static int h_submit(cp_surface_sink *s, const uint8_t *rgba, int w, int h, int stride) {
    hs *e = s->state;
    uint64_t fh = FNV64_OFFSET;
    size_t packed = (size_t)w * 4;
    for (int y = 0; y < h; y++)
        fh = fnv1a_bytes(fh, rgba + (size_t)y * stride, packed);
    fprintf(e->out, "frame=%ld w=%d h=%d stride=%d format=RGBA8888 fnv1a64=%016llx\n",
            e->n, w, h, stride, (unsigned long long)fh);
    /* fold this frame's hash (little-endian 8 bytes) into the running total */
    uint8_t le[8];
    for (int i = 0; i < 8; i++) le[i] = (uint8_t)(fh >> (8 * i));
    e->all = fnv1a_bytes(e->all, le, 8);
    e->n++;
    fflush(e->out);
    return 0;
}

static void h_close(cp_surface_sink *s) {
    hs *e = s->state;
    if (e) {
        fprintf(e->out, "frames=%ld all_hash=%016llx\n",
                e->n, (unsigned long long)e->all);
        fflush(e->out);
        if (e->out != stderr) fclose(e->out);
        free(e);
    }
    s->state = NULL;
}

static const cp_surface_sink_vtbl VT = { "hash", h_open, h_submit, h_close };

const cp_surface_sink_vtbl *cp_surface_sink_plugin(void) { return &VT; }
