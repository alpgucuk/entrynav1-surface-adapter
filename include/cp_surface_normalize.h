/* cp_surface_normalize.h — M49 v0.2 descriptor-aware front-end (M53).
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * WHY THIS EXISTS (coldos96, EntryNav-Research #4, proposal 1):
 *   The existing cp_surface_sink ABI (cp_surface_sink.h) accepts ONLY RGBA8888,
 *   top-left origin, stride bytes/row, and carries no buffer length. It must stay
 *   byte-for-byte stable. This file is a SEPARATELY VERSIONED entry point layered
 *   ON TOP of that ABI: it takes a fully described input buffer (channel order,
 *   origin, geometry, stride, explicit length), validates it, normalizes it into an
 *   OWNED top-left opaque RGBA8888 buffer, and only then calls the unchanged
 *   cp_surface_sink_submit(). The cp_surface_sink vtable is NOT touched.
 *
 * FIRST CONTRACT SCOPE (M49 v0.2): frames are OPAQUE.
 *   - BGRX input: the 4th byte (X) is padding, IGNORED; A=255 is synthesized,
 *     never copied from X (proposal 2).
 *   - RGBA input: any alpha != 255 is REJECTED (proposal 2); a compositing policy
 *     for non-opaque frames is deferred to a later, explicitly versioned revision.
 *   - Only canonical VISIBLE pixels are produced; input row padding and pad bytes
 *     are never propagated (proposal 2).
 *
 * The input buffer is never retained (proposal 3): everything is copied.
 */
#ifndef CP_SURFACE_NORMALIZE_H
#define CP_SURFACE_NORMALIZE_H

#include <stddef.h>
#include <stdint.h>
#include "cp_surface_sink.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Byte[0..3] mapping of the INPUT buffer, in increasing memory address. */
typedef enum {
    CP_ORDER_RGBA = 0,   /* byte0=R byte1=G byte2=B byte3=A (alpha meaningful)   */
    CP_ORDER_BGRX = 1    /* byte0=B byte1=G byte2=R byte3=X (pad, ignored)       */
} cp_channel_order;

/* First row in memory. */
typedef enum {
    CP_ORIGIN_TOP_LEFT    = 0,
    CP_ORIGIN_BOTTOM_LEFT = 1
} cp_origin;

typedef struct {
    cp_channel_order order;
    cp_origin        origin;
    int              width;
    int              height;
    int              stride_bytes;   /* bytes per input row; must be >= 4*width  */
} cp_pixel_desc;

/* Status codes (M49 v0.2). Negative = refused/failed, nothing submitted. */
typedef enum {
    CP_NORM_OK              =  0,
    CP_NORM_EINVAL_GEOMETRY = -1,    /* width/height <= 0                          */
    CP_NORM_EINVAL_STRIDE   = -2,    /* stride_bytes < 4*width, or overflow        */
    CP_NORM_ESHORT_BUFFER   = -3,    /* buf_len < (h-1)*stride + 4*w               */
    CP_NORM_EUNSUPPORTED    = -4,    /* unknown channel order or origin            */
    CP_NORM_ENONOPAQUE      = -5,    /* RGBA input carried a non-255 alpha         */
    CP_NORM_ENOMEM          = -6,    /* owned-buffer allocation failed             */
    CP_NORM_ESINK           = -7     /* underlying cp_surface_sink_submit() failed */
} cp_norm_status;

/* Validate `d`+`buf` (length `buf_len`), normalize into an owned top-left opaque
 * RGBA8888 frame (stride = 4*width), and submit it through the EXISTING sink ABI.
 *
 * On CP_NORM_ESINK, the sink's own non-zero return is written to *sink_rc when
 * sink_rc != NULL (it is 0 for every other status). Returns a cp_norm_status.
 * The function copies everything and retains no pointer into `buf`. */
int cp_surface_submit_described(cp_surface_sink *s,
                                const cp_pixel_desc *d,
                                const uint8_t *buf, size_t buf_len,
                                int *sink_rc);

/* Human-readable name for a status, for logs. */
const char *cp_norm_status_str(int status);

#ifdef __cplusplus
}
#endif

#endif /* CP_SURFACE_NORMALIZE_H */
