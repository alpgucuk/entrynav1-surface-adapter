/* cp_surface_normalize.c — M49 v0.2 descriptor-aware front-end (M53).
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * See cp_surface_normalize.h. Implements bounds-checked validation (coldos96 #3),
 * unambiguous alpha handling (coldos96 #2) and origin/channel normalization, then
 * submits through the UNCHANGED cp_surface_sink ABI (coldos96 #1).
 *
 * No colour-space conversion happens here: this is an RGB(A)->RGBA interchange step
 * only (coldos96 #4 — YUV matrix/range stay with the decoder, not this boundary).
 */
#include "cp_surface_normalize.h"

#include <stdlib.h>
#include <string.h>

const char *cp_norm_status_str(int status) {
    switch (status) {
        case CP_NORM_OK:              return "ok";
        case CP_NORM_EINVAL_GEOMETRY: return "invalid geometry (width/height <= 0)";
        case CP_NORM_EINVAL_STRIDE:   return "invalid stride (< 4*width or overflow)";
        case CP_NORM_ESHORT_BUFFER:   return "input buffer shorter than geometry requires";
        case CP_NORM_EUNSUPPORTED:    return "unsupported channel order or origin";
        case CP_NORM_ENONOPAQUE:      return "RGBA input carried a non-opaque alpha (v0.2 rejects)";
        case CP_NORM_ENOMEM:          return "out of memory";
        case CP_NORM_ESINK:           return "underlying surface sink rejected the frame";
        default:                      return "unknown";
    }
}

int cp_surface_submit_described(cp_surface_sink *s,
                                const cp_pixel_desc *d,
                                const uint8_t *buf, size_t buf_len,
                                int *sink_rc) {
    if (sink_rc) *sink_rc = 0;
    if (!s || !d || !buf) return CP_NORM_EINVAL_GEOMETRY;

    /* ---- geometry (coldos96 #3) ---- */
    if (d->width <= 0 || d->height <= 0) return CP_NORM_EINVAL_GEOMETRY;
    if (d->order != CP_ORDER_RGBA && d->order != CP_ORDER_BGRX) return CP_NORM_EUNSUPPORTED;
    if (d->origin != CP_ORIGIN_TOP_LEFT && d->origin != CP_ORIGIN_BOTTOM_LEFT) return CP_NORM_EUNSUPPORTED;

    /* Promote to size_t for all arithmetic; guard every multiply/add against overflow. */
    const size_t w = (size_t)d->width;
    const size_t h = (size_t)d->height;

    /* 4*w must not overflow size_t, and stride must cover one canonical row. */
    if (w > (SIZE_MAX / 4u)) return CP_NORM_EINVAL_STRIDE;
    const size_t row_visible = w * 4u;             /* canonical bytes per row */
    if (d->stride_bytes <= 0) return CP_NORM_EINVAL_STRIDE;
    const size_t stride = (size_t)d->stride_bytes;
    if (stride < row_visible) return CP_NORM_EINVAL_STRIDE;

    /* Minimum readable input length = (h-1)*stride + row_visible, overflow-checked. */
    if (h - 1u > (SIZE_MAX - row_visible) / stride) return CP_NORM_ESHORT_BUFFER; /* (h-1)*stride overflow */
    const size_t need = (h - 1u) * stride + row_visible;
    if (buf_len < need) return CP_NORM_ESHORT_BUFFER;

    /* Owned destination: canonical, tightly packed, top-left. */
    if (h > (SIZE_MAX / row_visible)) return CP_NORM_ENOMEM; /* w*h*4 overflow */
    const size_t dst_len = row_visible * h;
    uint8_t *dst = (uint8_t *)malloc(dst_len);
    if (!dst) return CP_NORM_ENOMEM;

    /* ---- normalize: order + origin + opaque alpha (coldos96 #2) ---- */
    for (size_t y = 0; y < h; ++y) {
        /* source row for this top-left destination row y */
        const size_t src_y = (d->origin == CP_ORIGIN_TOP_LEFT) ? y : (h - 1u - y);
        const uint8_t *src = buf + src_y * stride;
        uint8_t       *out = dst + y * row_visible;
        if (d->order == CP_ORDER_RGBA) {
            for (size_t x = 0; x < w; ++x) {
                const uint8_t *p = src + x * 4u;
                if (p[3] != 0xFF) {            /* reject non-opaque (v0.2) */
                    free(dst);
                    return CP_NORM_ENONOPAQUE;
                }
                uint8_t *o = out + x * 4u;
                o[0] = p[0]; o[1] = p[1]; o[2] = p[2]; o[3] = 0xFF;
            }
        } else { /* CP_ORDER_BGRX: byte0=B byte1=G byte2=R byte3=X(pad, ignored) */
            for (size_t x = 0; x < w; ++x) {
                const uint8_t *p = src + x * 4u;
                uint8_t *o = out + x * 4u;
                o[0] = p[2];                   /* R <- byte2 */
                o[1] = p[1];                   /* G <- byte1 */
                o[2] = p[0];                   /* B <- byte0 */
                o[3] = 0xFF;                   /* synthesize opaque A; never copy X */
            }
        }
    }

    /* ---- submit through the UNCHANGED sink ABI ---- */
    int rc = cp_surface_sink_submit(s, dst, d->width, d->height, (int)row_visible);
    free(dst);                                 /* no retained pointer */
    if (rc != 0) {
        if (sink_rc) *sink_rc = rc;
        return CP_NORM_ESINK;
    }
    return CP_NORM_OK;
}

/* ------------------------------------------------------------------ *
 * Optional one-shot build+behaviour check (NOT a synthetic test suite).
 * Compile with -DCP_NORMALIZE_SELFTEST to get a main() that runs ONE
 * asymmetric frame (3x2, padded BGRX bottom-up -> tight RGBA top-down)
 * through a capture sink and confirms the exact expected bytes, plus the
 * refusal paths. Mirrors the single-frame evidence rule (coldos96 #6).
 * ------------------------------------------------------------------ */
#ifdef CP_NORMALIZE_SELFTEST
#include <stdio.h>

static uint8_t g_cap[3 * 2 * 4];
static int     g_cap_ok;
static int cap_open(cp_surface_sink *s, const cp_surface_cfg *c){(void)s;(void)c;return 0;}
static int cap_submit(cp_surface_sink *s, const uint8_t *rgba, int w, int h, int st){
    (void)s; if (w!=3||h!=2||st!=12) return -1; memcpy(g_cap, rgba, sizeof g_cap); g_cap_ok=1; return 0;
}
static void cap_close(cp_surface_sink *s){(void)s;}
static const cp_surface_sink_vtbl cap_vtbl = {"capture", cap_open, cap_submit, cap_close};

/* Standalone definition so the self-check links without the full dispatcher
 * (the production definition lives in cp_ilm_adapter_en1.c). */
int cp_surface_sink_submit(cp_surface_sink *s, const uint8_t *rgba, int w, int h, int st){
    return s->v->submit(s, rgba, w, h, st);
}

int main(void){
    cp_surface_sink s; memset(&s,0,sizeof s); s.v=&cap_vtbl;

    /* 3x2 BGRX, stride 16 (4 px of padding at row end), BOTTOM-UP.
     * Row order in memory: bottom row first. Distinct per-pixel values. */
    uint8_t in[2*16];
    memset(in,0,sizeof in);
    /* memory row 0 = image BOTTOM row (y=1): pixels (B,G,R,X) */
    uint8_t bottom[3][4]={{10,11,12,0xAA},{13,14,15,0xBB},{16,17,18,0xCC}};
    /* memory row 1 = image TOP row (y=0) */
    uint8_t top[3][4]   ={{20,21,22,0x00},{23,24,25,0x7F},{26,27,28,0xFF}};
    for(int x=0;x<3;x++){memcpy(in+0*16+x*4,bottom[x],4);memcpy(in+1*16+x*4,top[x],4);}

    cp_pixel_desc d={CP_ORDER_BGRX,CP_ORIGIN_BOTTOM_LEFT,3,2,16};
    int sink_rc=0;
    int rc=cp_surface_submit_described(&s,&d,in,sizeof in,&sink_rc);
    if(rc!=CP_NORM_OK||!g_cap_ok){printf("FAIL main convert rc=%d (%s)\n",rc,cp_norm_status_str(rc));return 1;}
    /* Expected top-left RGBA: dst row0 = image top row, R<-byte2,G<-byte1,B<-byte0,A=255 */
    uint8_t exp[2*12]={
        /* top row (y=0): top[]={B,G,R,X} -> R,G,B,255 */
        22,21,20,255, 25,24,23,255, 28,27,26,255,
        /* bottom row (y=1): bottom[] -> R,G,B,255 (X=0xAA/BB/CC NOT copied) */
        12,11,10,255, 15,14,13,255, 18,17,16,255
    };
    if(memcmp(g_cap,exp,sizeof exp)!=0){printf("FAIL byte mismatch\n");return 1;}

    /* refusals */
    cp_pixel_desc bad_stride={CP_ORDER_BGRX,CP_ORIGIN_TOP_LEFT,3,2,8};
    if(cp_surface_submit_described(&s,&bad_stride,in,sizeof in,&sink_rc)!=CP_NORM_EINVAL_STRIDE){printf("FAIL stride\n");return 1;}
    cp_pixel_desc ok_desc={CP_ORDER_RGBA,CP_ORIGIN_TOP_LEFT,3,2,12};
    if(cp_surface_submit_described(&s,&ok_desc,in,12,&sink_rc)!=CP_NORM_ESHORT_BUFFER){printf("FAIL short\n");return 1;}
    /* RGBA with a non-opaque alpha must be refused */
    uint8_t rg[2*12]; memset(rg,0xFF,sizeof rg); rg[3]=0x10;
    if(cp_surface_submit_described(&s,&ok_desc,rg,sizeof rg,&sink_rc)!=CP_NORM_ENONOPAQUE){printf("FAIL nonopaque\n");return 1;}

    printf("cp_surface_normalize self-check: PASS (1 asymmetric frame + 3 refusals)\n");
    return 0;
}
#endif /* CP_NORMALIZE_SELFTEST */
