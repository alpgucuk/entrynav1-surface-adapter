/* cp_testgen.c — deterministic 800x480 RGBA8888 test-pattern generator (conformance).
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Emits N frames of a fully specified, implementation-independent test signal to stdout
 * as raw RGBA8888 (top-left origin, tightly packed: stride == width*4, one plane). This
 * is a CONFORMANCE SIGNAL for comparing two surface-adapter implementations (ours and a
 * partner's) pixel-for-pixel. It is NOT a BMW/CarPlay UI and contains no artwork: just a
 * reproducible gradient/XOR pattern defined in test/CONFORMANCE.md.
 *
 * Pattern (0-based frame index f, pixel x in [0,w), y in [0,h)):
 *     R = (x + f)  & 0xFF
 *     G = (y + f)  & 0xFF
 *     B = (x ^ y)  & 0xFF
 *     A = 0xFF
 * Byte order in memory per pixel: R, G, B, A.
 *
 * Any implementation that follows CONFORMANCE.md produces byte-identical output and thus
 * identical per-frame hashes (see examples/cp_hash_plugin.c).
 *
 * Usage:  cp_testgen [--width 800] [--height 480] [--frames 30] [--corrupt-frame N] > frames.rgba
 *
 * --corrupt-frame N flips one bit of a single pixel on frame index N only (negative control
 * for the conformance hash: the whole-stream all_hash MUST then differ from the clean golden,
 * proving the hash is content-sensitive end to end). N < 0 (default) emits the clean signal.
 */
#define _POSIX_C_SOURCE 200112L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>

int main(int argc, char **argv) {
    int w = 800, h = 480; long frames = 30, corrupt = -1;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        #define NEXT (++i < argc ? argv[i] : "")
        if      (!strcmp(a, "--width"))  w = atoi(NEXT);
        else if (!strcmp(a, "--height")) h = atoi(NEXT);
        else if (!strcmp(a, "--frames")) frames = atol(NEXT);
        else if (!strcmp(a, "--corrupt-frame")) corrupt = atol(NEXT);
        else { fprintf(stderr, "cp_testgen: unknown arg '%s'\n", a); return 2; }
        #undef NEXT
    }
    if (w <= 0 || h <= 0 || frames < 0) { fprintf(stderr, "cp_testgen: bad geometry\n"); return 2; }

    size_t row = (size_t)w * 4;
    uint8_t *buf = malloc(row * (size_t)h);
    if (!buf) { fprintf(stderr, "cp_testgen: OOM\n"); return 1; }

    for (long f = 0; f < frames; f++) {
        for (int y = 0; y < h; y++) {
            uint8_t *p = buf + (size_t)y * row;
            for (int x = 0; x < w; x++) {
                p[0] = (uint8_t)((x + f) & 0xFF);   /* R */
                p[1] = (uint8_t)((y + f) & 0xFF);   /* G */
                p[2] = (uint8_t)((x ^ y) & 0xFF);   /* B */
                p[3] = 0xFF;                        /* A */
                p += 4;
            }
        }
        if (f == corrupt) buf[0] ^= 0x01;           /* negative control: perturb one bit */
        size_t total = row * (size_t)h, off = 0;
        while (off < total) {
            ssize_t wr = write(STDOUT_FILENO, buf + off, total - off);
            if (wr < 0) { perror("cp_testgen: write"); free(buf); return 1; }
            off += (size_t)wr;
        }
    }
    fprintf(stderr, "cp_testgen: wrote %ld frame(s) %dx%d RGBA8888 (stride=%zu)\n",
            frames, w, h, row);
    free(buf);
    return 0;
}
