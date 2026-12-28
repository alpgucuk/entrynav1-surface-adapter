/* cp_surface_sink.h — EntryNav1 CarPlay -> graphics-surface adapter interface.
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * PURPOSE (M26): connect our existing H.264 output (decoded to RGBA frames) to a
 * REAL graphics surface on the original BMW HMI, via the OPEN GENIVI / COVESA IVI
 * LayerManagement (ILM) client API. This header is our own, stable boundary; it does
 * NOT bundle any BMW/GENIVI header. The ILM client API we call in the "ilm" backend is
 * Apache-2.0 (c) BMW Car IT GmbH / NVIDIA (COVESA wayland-ivi-extension).
 *
 * MODULARITY: one interface (cp_surface_sink), several interchangeable backends:
 *   - "trace"    : host-runnable dry run. Logs the exact ILM operation sequence it would
 *                  issue and the frame cadence. Builds everywhere (no ILM/EGL needed).
 *   - "ilm"      : the real GENIVI ILM client + an EGL/GLES2 native surface. Built only
 *                  with -DHAVE_ILM (and -DHAVE_EGL for the renderer); runs where
 *                  libilmControl/libilmClient + EGL exist (the ARM guest), not on macOS.
 *   - "external" : dlopen()s a shared object that implements this same vtable, so
 *                  cemck's compositor adapter (or a future one) can plug in later
 *                  WITHOUT us guessing its internals.
 *
 * UNKNOWN BMW VALUES ARE NEVER GUESSED. The BMW layer_id (which HMI layer our CarPlay
 * surface joins) and any surface_id are supplied by the caller (CLI/env/config) or by
 * the external adapter. If a backend needs one and it was not supplied, it REFUSES with
 * a clear message instead of inventing a value.
 */
#ifndef CP_SURFACE_SINK_H
#define CP_SURFACE_SINK_H

#include <stdint.h>

typedef struct {
    int  width, height;          /* decoded frame geometry, e.g. 800x480            */
    int  dst_x, dst_y;           /* where the surface lands on the layer            */
    int  dst_w, dst_h;           /* destination size on the layer (0 => use w/h)    */
    long layer_id;               /* BMW HMI layer to add our surface to; <0 = UNSET */
    long surface_id;             /* desired/known surface id; <0 = let ILM assign   */
    const char *external_path;   /* "external" backend: path to the adapter .so     */
    int  verbose;                /* 1 => log every frame, 0 => periodic summaries   */
} cp_surface_cfg;

typedef struct cp_surface_sink cp_surface_sink;

/* Internal vtable implemented by each backend .c file. */
typedef struct {
    const char *name;
    int  (*open)  (cp_surface_sink *s, const cp_surface_cfg *cfg);
    int  (*submit)(cp_surface_sink *s, const uint8_t *rgba, int w, int h, int stride);
    void (*close) (cp_surface_sink *s);
} cp_surface_sink_vtbl;

struct cp_surface_sink {
    const cp_surface_sink_vtbl *v;
    cp_surface_cfg cfg;
    void *state;                 /* backend-private */
};

/* Open a sink by backend name ("trace" | "ilm" | "external").
 * Returns NULL if the backend is not built into this binary, or if it refused to
 * open (e.g. required layer_id missing). A message is printed on failure. */
cp_surface_sink *cp_surface_sink_open(const char *backend, const cp_surface_cfg *cfg);

/* Submit one decoded RGBA8888 frame (top-left origin, 'stride' bytes per row). */
int  cp_surface_sink_submit(cp_surface_sink *s, const uint8_t *rgba,
                            int w, int h, int stride);

void cp_surface_sink_close(cp_surface_sink *s);

#endif /* CP_SURFACE_SINK_H */
