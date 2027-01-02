/* cp_ilm_adapter_en1.c — EntryNav1 CarPlay -> graphics-surface adapter (M26).
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Reads decoded RGBA8888 frames (our H.264 output, decoded upstream by ffmpeg/
 * VideoToolbox) from a file/FIFO/stdin/TCP source and submits them to a surface sink:
 *   --backend trace     dry run of the ILM sequence (host-runnable; default)
 *   --backend ilm       real GENIVI ILM client (guest only; needs -DHAVE_ILM at build)
 *   --backend external  dlopen cemck's / a future adapter (--adapter path.so)
 *
 * Decode is kept OUTSIDE this program on purpose (modular): the real unit uses the
 * proprietary NVIDIA OMX decoder, the Mac uses VideoToolbox/ffmpeg. See the wiring
 * script tools/mac/cp_ilm_adapter.sh. BMW layer_id/surface_id are inputs, never guessed.
 */
#define _POSIX_C_SOURCE 200112L
#include "cp_surface_sink.h"
#include "cp_surface_normalize.h"   /* M53: optional descriptor-aware input (M49 v0.2) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

/* ---- backend registry ---- */
extern const cp_surface_sink_vtbl cp_sink_trace;
extern const cp_surface_sink_vtbl cp_sink_external;
#ifdef HAVE_ILM
extern const cp_surface_sink_vtbl cp_sink_ilm;
#endif
static const cp_surface_sink_vtbl *const backends[] = {
    &cp_sink_trace, &cp_sink_external,
#ifdef HAVE_ILM
    &cp_sink_ilm,
#endif
    NULL
};

cp_surface_sink *cp_surface_sink_open(const char *name, const cp_surface_cfg *cfg) {
    for (int i = 0; backends[i]; i++) if (!strcmp(name, backends[i]->name)) {
        cp_surface_sink *s = calloc(1, sizeof *s);
        if (!s) return NULL;
        s->v = backends[i]; s->cfg = *cfg;
        if (s->v->open(s, cfg) != 0) { free(s); return NULL; }
        return s;
    }
    fprintf(stderr, "adapter: backend '%s' not available in this build.\n", name);
    fprintf(stderr, "adapter: built-in backends:");
    for (int i = 0; backends[i]; i++) fprintf(stderr, " %s", backends[i]->name);
#ifndef HAVE_ILM
    fprintf(stderr, "  (ilm not built: rebuild with -DHAVE_ILM on the ARM guest)");
#endif
    fprintf(stderr, "\n");
    return NULL;
}
int  cp_surface_sink_submit(cp_surface_sink *s, const uint8_t *rgba, int w, int h, int st) {
    return s->v->submit(s, rgba, w, h, st);
}
void cp_surface_sink_close(cp_surface_sink *s) { if (s) { s->v->close(s); free(s); } }

/* ---- source ---- */
static int open_source(const char *spec) {
    if (!spec || !strcmp(spec, "-")) return STDIN_FILENO;
    if (!strncmp(spec, "tcp:", 4)) {
        int port = atoi(spec + 4);
        int ls = socket(AF_INET, SOCK_STREAM, 0);
        int one = 1; setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
        struct sockaddr_in a; memset(&a, 0, sizeof a);
        a.sin_family = AF_INET; a.sin_port = htons(port);
        a.sin_addr.s_addr = htonl(0x7f000001);   /* 127.0.0.1 (INADDR_LOOPBACK) */
        if (bind(ls, (struct sockaddr *)&a, sizeof a) || listen(ls, 1)) {
            perror("adapter: bind/listen"); return -1; }
        fprintf(stderr, "adapter: waiting for RGBA frames on tcp 127.0.0.1:%d ...\n", port);
        int fd = accept(ls, 0, 0); close(ls);
        return fd;
    }
    int fd = open(spec, O_RDONLY);           /* regular file or FIFO */
    if (fd < 0) perror("adapter: open source");
    return fd;
}

/* 1 = full frame read; 0 = clean EOF at a frame boundary; -1 = read error;
 * -2 = truncated frame (stream ended mid-frame — treated as an error). */
static int read_full(int fd, uint8_t *buf, size_t n) {
    size_t got = 0;
    while (got < n) {
        ssize_t r = read(fd, buf + got, n - got);
        if (r == 0) return got ? -2 : 0;     /* partial frame vs clean EOF */
        if (r < 0) { if (errno == EINTR) continue; return -1; }
        got += (size_t)r;
    }
    return 1;
}

static void banner(const cp_surface_cfg *c, const char *backend) {
    fprintf(stderr, "== EntryNav1 CarPlay -> graphics-surface adapter (M26) ==\n");
    fprintf(stderr, "backend=%s  %dx%d  layer_id=%s  surface_id=%s\n",
            backend, c->width, c->height,
            c->layer_id >= 0 ? "set" : "UNSET", c->surface_id >= 0 ? "set" : "auto");
    fprintf(stderr, "MISSING for a REAL EntryNav1 HMI run (not provided here):\n");
#ifndef HAVE_ILM
    fprintf(stderr, "  - libilmControl/libilmClient + a running LayerManagerService"
                    " (ARM guest; rebuild with -DHAVE_ILM -DHAVE_EGL)\n");
#endif
    fprintf(stderr, "  - the BMW HMI layer_id/surface_id for the CarPlay layer (unknown;"
                    " supply via --layer-id/--surface-id; never guessed)\n");
    fprintf(stderr, "  - real decoder: NVIDIA OMX on the unit (here decode is upstream,"
                    " VideoToolbox/ffmpeg)\n");
    fprintf(stderr, "  - MFi authentication for a live iPhone session (unchanged; not"
                    " bypassed)\n");
}

int main(int argc, char **argv) {
    cp_surface_cfg c; memset(&c, 0, sizeof c);
    c.width = 800; c.height = 480; c.layer_id = -1; c.surface_id = -1;
    const char *backend = "trace", *source = "-";
    const char *in_format = NULL, *in_origin = "top";  /* M53: NULL => legacy RGBA path */
    long maxframes = -1;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        #define NEXT (++i < argc ? argv[i] : "")
        if      (!strcmp(a, "--backend"))    backend = NEXT;
        else if (!strcmp(a, "--source"))     source = NEXT;
        else if (!strcmp(a, "--width"))      c.width = atoi(NEXT);
        else if (!strcmp(a, "--height"))     c.height = atoi(NEXT);
        else if (!strcmp(a, "--layer-id"))   c.layer_id = atol(NEXT);
        else if (!strcmp(a, "--surface-id")) c.surface_id = atol(NEXT);
        else if (!strcmp(a, "--adapter"))    c.external_path = NEXT;
        else if (!strcmp(a, "--dst")) {      /* x,y,w,h */
            sscanf(NEXT, "%d,%d,%d,%d", &c.dst_x, &c.dst_y, &c.dst_w, &c.dst_h);
        }
        else if (!strcmp(a, "--in-format"))  in_format = NEXT;   /* rgba | bgrx */
        else if (!strcmp(a, "--in-origin"))  in_origin = NEXT;   /* top | bottom */
        else if (!strcmp(a, "--frames"))     maxframes = atol(NEXT);
        else if (!strcmp(a, "--verbose"))    c.verbose = 1;
        else { fprintf(stderr, "adapter: unknown arg '%s'\n", a); return 2; }
        #undef NEXT
    }

    banner(&c, backend);

    int fd = open_source(source);
    if (fd < 0) return 1;

    cp_surface_sink *sink = cp_surface_sink_open(backend, &c);
    if (!sink) { if (fd > 2) close(fd); return 1; }

    size_t fb = (size_t)c.width * c.height * 4;
    uint8_t *frame = malloc(fb);
    if (!frame) { cp_surface_sink_close(sink); return 1; }

    /* M53: optional descriptor-aware input (M49 v0.2). When --in-format is given,
     * each tightly packed (stride = 4*w) input frame is validated + normalized into
     * an owned top-left opaque RGBA buffer before the UNCHANGED sink ABI is called. */
    cp_pixel_desc desc;
    int use_desc = (in_format != NULL);
    if (use_desc) {
        if      (!strcmp(in_format, "rgba")) desc.order = CP_ORDER_RGBA;
        else if (!strcmp(in_format, "bgrx")) desc.order = CP_ORDER_BGRX;
        else { fprintf(stderr, "adapter: --in-format must be rgba|bgrx\n");
               free(frame); cp_surface_sink_close(sink); return 2; }
        if      (!strcmp(in_origin, "top"))    desc.origin = CP_ORIGIN_TOP_LEFT;
        else if (!strcmp(in_origin, "bottom")) desc.origin = CP_ORIGIN_BOTTOM_LEFT;
        else { fprintf(stderr, "adapter: --in-origin must be top|bottom\n");
               free(frame); cp_surface_sink_close(sink); return 2; }
        desc.width = c.width; desc.height = c.height; desc.stride_bytes = c.width * 4;
        fprintf(stderr, "adapter: descriptor input %s/%s -> normalized top-left opaque RGBA\n",
                in_format, in_origin);
    }

    /* --frames is a CAP (process at most N). A truncated final frame or a submit/read
     * error is reported with a non-zero exit; a clean EOF at a frame boundary is normal.
     * Exact-count expectations are asserted by the conformance runner, not here. */
    long n = 0;
    int rc = 0;
    for (;;) {
        int r = read_full(fd, frame, fb);
        if (r == 0) break;                   /* clean EOF at a frame boundary */
        if (r < 0) {                         /* -1 read error, -2 truncated frame */
            fprintf(stderr, "adapter: %s at frame %ld\n",
                    r == -2 ? "truncated/incomplete frame" : "read error", n);
            rc = 1; break;
        }
        if (use_desc) {
            int src_rc = 0;
            int ns = cp_surface_submit_described(sink, &desc, frame, fb, &src_rc);
            if (ns != CP_NORM_OK) {
                fprintf(stderr, "adapter: frame %ld rejected: %s%s\n", n,
                        cp_norm_status_str(ns),
                        ns == CP_NORM_ESINK ? "" : " (nothing submitted)");
                rc = 1; break;
            }
        } else if (cp_surface_sink_submit(sink, frame, c.width, c.height, c.width * 4) != 0) {
            fprintf(stderr, "adapter: submit failed at frame %ld\n", n); rc = 1; break;
        }
        if (++n == maxframes) break;
    }
    fprintf(stderr, "adapter: %ld frame(s) processed; closing.%s\n",
            n, rc ? " (error)" : "");

    free(frame);
    cp_surface_sink_close(sink);
    if (fd > 2) close(fd);
    return rc;
}
