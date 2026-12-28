/* cp_surface_sink_ilm.c — real GENIVI/COVESA ILM client backend (guest-only).
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Calls the OPEN ILM client API (Apache-2.0 (c) BMW Car IT GmbH / NVIDIA) to place our
 * CarPlay video on a REAL HMI layer, and renders frames into a native EGL/GLES2 window
 * that ILM composites. Built ONLY where the stack exists (the ARM guest):
 *     -DHAVE_ILM   links -lilmControl -lilmClient         (GENIVI LayerManagement)
 *     -DHAVE_EGL   links -lEGL -lGLESv2 -lX11             (native surface + texture)
 * It does NOT build or run on macOS; the "trace" backend covers host testing.
 *
 * Signatures used are exactly those verified from COVESA wayland-ivi-extension headers
 * (ilm_control.h / ilm_client.h / ilm_types.h). BMW's layer_id MUST be supplied by the
 * caller; if it is unset this backend REFUSES (it never invents a layer/surface id).
 */
#include "cp_surface_sink.h"

#if defined(HAVE_ILM)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <ilm/ilm_common.h>
#include <ilm/ilm_client.h>
#include <ilm/ilm_control.h>

#if defined(HAVE_EGL)
#include <X11/Xlib.h>
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#endif

typedef struct {
    t_ilm_surface sid;
    int have_sid;
#if defined(HAVE_EGL)
    Display *xdpy;
    Window   xwin;
    EGLDisplay edpy;
    EGLSurface esurf;
    EGLContext ectx;
    GLuint tex, prog, vbo;
#endif
    int w, h;
} ilm_state;

#if defined(HAVE_EGL)
static const char *VS =
    "attribute vec2 p;varying vec2 t;"
    "void main(){t=vec2((p.x+1.0)*0.5,(1.0-p.y)*0.5);"   /* flip Y: RGBA top-left origin */
    "gl_Position=vec4(p,0.0,1.0);}";
static const char *FS =
    "precision mediump float;varying vec2 t;uniform sampler2D s;"
    "void main(){gl_FragColor=texture2D(s,t);}";

static GLuint sh(GLenum ty, const char *src) {
    GLuint o = glCreateShader(ty); glShaderSource(o, 1, &src, 0); glCompileShader(o);
    GLint ok = 0; glGetShaderiv(o, GL_COMPILE_STATUS, &ok);
    if (!ok) { char log[512]; glGetShaderInfoLog(o, sizeof log, 0, log);
               fprintf(stderr, "[ilm] shader: %s\n", log); }
    return o;
}

static int egl_make_window(ilm_state *st, int w, int h) {
    st->xdpy = XOpenDisplay(getenv("DISPLAY"));
    if (!st->xdpy) { fprintf(stderr, "[ilm] XOpenDisplay failed (need offscreen Xorg)\n"); return -1; }
    Window root = DefaultRootWindow(st->xdpy);
    XSetWindowAttributes a; memset(&a, 0, sizeof a); a.override_redirect = True;
    st->xwin = XCreateWindow(st->xdpy, root, 0, 0, w, h, 0, CopyFromParent,
                             InputOutput, CopyFromParent, CWOverrideRedirect, &a);
    XMapWindow(st->xdpy, st->xwin); XFlush(st->xdpy);

    st->edpy = eglGetDisplay((EGLNativeDisplayType)st->xdpy);
    if (!eglInitialize(st->edpy, 0, 0)) { fprintf(stderr, "[ilm] eglInitialize failed\n"); return -1; }
    eglBindAPI(EGL_OPENGL_ES_API);
    EGLint cfga[] = { EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RENDERABLE_TYPE,
                      EGL_OPENGL_ES2_BIT, EGL_RED_SIZE,8, EGL_GREEN_SIZE,8,
                      EGL_BLUE_SIZE,8, EGL_ALPHA_SIZE,8, EGL_NONE };
    EGLConfig cfg; EGLint n = 0;
    if (!eglChooseConfig(st->edpy, cfga, &cfg, 1, &n) || n < 1) {
        fprintf(stderr, "[ilm] eglChooseConfig failed\n"); return -1; }
    st->esurf = eglCreateWindowSurface(st->edpy, cfg, (EGLNativeWindowType)st->xwin, 0);
    EGLint ctxa[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
    st->ectx = eglCreateContext(st->edpy, cfg, EGL_NO_CONTEXT, ctxa);
    if (st->esurf == EGL_NO_SURFACE || st->ectx == EGL_NO_CONTEXT) {
        fprintf(stderr, "[ilm] EGL surface/context failed\n"); return -1; }
    eglMakeCurrent(st->edpy, st->esurf, st->esurf, st->ectx);

    GLuint vs = sh(GL_VERTEX_SHADER, VS), fs = sh(GL_FRAGMENT_SHADER, FS);
    st->prog = glCreateProgram();
    glAttachShader(st->prog, vs); glAttachShader(st->prog, fs);
    glBindAttribLocation(st->prog, 0, "p"); glLinkProgram(st->prog);
    glUseProgram(st->prog);
    static const GLfloat quad[] = { -1,-1, 1,-1, -1,1, 1,1 };
    glGenBuffers(1, &st->vbo); glBindBuffer(GL_ARRAY_BUFFER, st->vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof quad, quad, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0); glEnableVertexAttribArray(0);
    glGenTextures(1, &st->tex); glBindTexture(GL_TEXTURE_2D, st->tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, 0);
    glViewport(0, 0, w, h);
    return 0;
}
#endif /* HAVE_EGL */

static int il_open(cp_surface_sink *s, const cp_surface_cfg *c) {
    if (c->layer_id < 0) {
        fprintf(stderr, "[ilm] BMW layer_id not supplied (--layer-id N). Refusing: the"
                        " HMI layer id is unknown and is never guessed.\n");
        return -1;
    }
    ilm_state *st = calloc(1, sizeof(*st));
    if (!st) return -1;
    st->w = c->width; st->h = c->height; s->state = st;

    if (ilm_init() != ILM_SUCCESS) {
        fprintf(stderr, "[ilm] ilm_init failed (is LayerManagerService running?)\n");
        free(st); s->state = NULL; return -1;
    }
    t_ilm_nativehandle nh = 0;
#if defined(HAVE_EGL)
    if (egl_make_window(st, c->width, c->height) != 0) { free(st); s->state = NULL; return -1; }
    nh = (t_ilm_nativehandle)st->xwin;
#else
    fprintf(stderr, "[ilm] built without HAVE_EGL: no native surface producer.\n");
    free(st); s->state = NULL; return -1;
#endif
    if (ilm_surfaceCreate(nh, c->width, c->height,
                          ILM_PIXELFORMAT_RGBA_8888, &st->sid) != ILM_SUCCESS) {
        fprintf(stderr, "[ilm] ilm_surfaceCreate failed\n"); return -1;
    }
    st->have_sid = 1;
    int dw = c->dst_w > 0 ? c->dst_w : c->width;
    int dh = c->dst_h > 0 ? c->dst_h : c->height;
    ilm_surfaceSetSourceRectangle(st->sid, 0, 0, c->width, c->height);
    ilm_surfaceSetDestinationRectangle(st->sid, c->dst_x, c->dst_y, dw, dh);
    ilm_layerAddSurface((t_ilm_layer)c->layer_id, st->sid);
    ilm_surfaceSetVisibility(st->sid, ILM_TRUE);
    if (ilm_commitChanges() != ILM_SUCCESS)
        fprintf(stderr, "[ilm] warning: ilm_commitChanges returned non-success\n");
    printf("[ilm] surface %u added to layer %ld at (%d,%d %dx%d)\n",
           st->sid, c->layer_id, c->dst_x, c->dst_y, dw, dh);
    return 0;
}

static int il_submit(cp_surface_sink *s, const uint8_t *rgba, int w, int h, int stride) {
    ilm_state *st = s->state;
    (void)stride;
#if defined(HAVE_EGL)
    if (w != st->w || h != st->h) return -1;
    glBindTexture(GL_TEXTURE_2D, st->tex);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    eglSwapBuffers(st->edpy, st->esurf);
    ilm_commitChanges();
    return 0;
#else
    (void)rgba; (void)w; (void)h; return -1;
#endif
}

static void il_close(cp_surface_sink *s) {
    ilm_state *st = s->state;
    if (!st) return;
    if (st->have_sid) {
        ilm_surfaceSetVisibility(st->sid, ILM_FALSE);
        ilm_surfaceRemove(st->sid);
        ilm_commitChanges();
    }
#if defined(HAVE_EGL)
    if (st->edpy) {
        eglMakeCurrent(st->edpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (st->ectx) eglDestroyContext(st->edpy, st->ectx);
        if (st->esurf) eglDestroySurface(st->edpy, st->esurf);
        eglTerminate(st->edpy);
    }
    if (st->xdpy) { if (st->xwin) XDestroyWindow(st->xdpy, st->xwin); XCloseDisplay(st->xdpy); }
#endif
    ilm_destroy();
    free(st);
    s->state = NULL;
}

const cp_surface_sink_vtbl cp_sink_ilm = { "ilm", il_open, il_submit, il_close };

#endif /* HAVE_ILM */
