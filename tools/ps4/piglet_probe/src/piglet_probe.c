/*
 * piglet_probe.c -- what the PS4's OpenGL ES 2 (Piglet) can do for the
 * port's renderer, src/runtime/render/rgl_gles2.c. Port tooling, not in the
 * binary, and not the game: a homebrew app that opens Piglet, tries to
 * compile the renderer's own two shaders (rgl_gles2_shaders.h) at run time,
 * draws with them into a small framebuffer and reads the pixels back, and
 * shows each result as a coloured bar.
 *
 *   bar  1  Piglet's module loaded
 *   bar  2  an EGL context and window surface
 *   bar  3  GL_SHADER_COMPILER is true (the driver says it compiles GLSL)
 *   bar  4  the vertex shader compiles
 *   bar  5  the fragment shader compiles
 *   bar  6  a shader compiler module loaded (only tried if 4 or 5 failed)
 *   bar  7  both compile after it (only tried if 6 passed)
 *   bar  8  the program links
 *   bar  9  drawing with it gives the right pixels: MODULATE, REPLACE, the
 *           alpha test's discard, a 2x2 texture's texels where they belong
 *   bar 10  a framebuffer with a depth buffer is complete
 *   bar 11  a 3x5 texture (sides not powers of two), clamped, draws
 *   bar 12  the system's precompiled shader table was found
 *
 *   green passed, red failed, grey not tried. A small white square marks
 *   bar 1. The background is dark green when the renderer can work as it
 *   is (bars 8 and 9 green), dark red when it cannot.
 *
 * Everything is also written to a log, to each of these that can be opened:
 * a USB stick's root (umk3_piglet_probe.txt), /data/, /download0/. The log
 * has the GL strings and extensions, every shader compiler message, and the
 * names of the precompiled shaders (the fallback if run-time compiling is
 * not possible: see docs/PS4-PORT.md).
 *
 * The same file builds on Linux against Mesa's EGL and OpenGL ES 2 (a
 * pbuffer, no window), where it checks itself and exits with the number of
 * failures. It has not been run on a PS4 by the person who wrote it: the
 * console's results are what it is for.
 *
 *   PS4:    make (tools/ps4/piglet_probe/Makefile, the OpenOrbis toolchain)
 *   Linux:  cc -o piglet_probe tools/ps4/piglet_probe/src/piglet_probe.c
 *              -Isrc/runtime/render -lEGL -lGLESv2
 *           xvfb-run -a ./piglet_probe [log path]
 */
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef UMK3_PS4
#  include <stdbool.h>
#  include <orbis/libkernel.h>
#  include <orbis/Pigletv2VSH.h>        /* GLES2 and EGL, Piglet's platform */
#else
#  include <EGL/egl.h>
#  include <GLES2/gl2.h>
#  include <GLES2/gl2ext.h>
#endif

#include "rgl_gles2_shaders.h"

#ifndef GL_DEPTH_COMPONENT24_OES
#  define GL_DEPTH_COMPONENT24_OES 0x81A6
#endif

#ifdef UMK3_PS4
#  define SCREEN_W 1920
#  define SCREEN_H 1080
#else
#  define SCREEN_W 640
#  define SCREEN_H 360
#endif

enum {
    T_MODULE, T_CONTEXT, T_HAS_COMPILER, T_VS, T_FS, T_SHACC, T_SHACC_COMPILE,
    T_LINK, T_DRAW, T_FBO_DEPTH, T_NPOT, T_PRECOMPILED, T_COUNT
};
static const char *const k_name[T_COUNT] = {
    "Piglet module", "EGL context", "GL_SHADER_COMPILER", "vertex shader compiles",
    "fragment shader compiles", "shader compiler module", "compiles after the module",
    "program links", "draws the right pixels", "framebuffer with depth",
    "3x5 texture draws", "precompiled shader table",
};
enum { R_SKIP, R_PASS, R_FAIL };
static int R[T_COUNT];

/* ------------------------------------------------------------------ log */

static FILE *g_logs[8];
static int g_nlogs;

static void log_open(const char *path)
{
    FILE *f;
    if (g_nlogs >= (int)(sizeof g_logs / sizeof g_logs[0]))
        return;
    f = fopen(path, "w");
    if (f)
        g_logs[g_nlogs++] = f;
    printf("log %s: %s\n", path, f ? "open" : "could not open");
}

static void say(const char *fmt, ...)
{
    static char buf[16384];
    va_list ap;
    int i;

    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    fputs(buf, stdout);
    fflush(stdout);
    for (i = 0; i < g_nlogs; i++) {
        fputs(buf, g_logs[i]);
        fflush(g_logs[i]);              /* written before any step that may crash */
    }
}

static const char *res_name(int r) { return r == R_PASS ? "PASS" : r == R_FAIL ? "FAIL" : "not tried"; }

/* ------------------------------------------------------- the platform */

static EGLDisplay g_dpy = EGL_NO_DISPLAY;
static EGLSurface g_surf = EGL_NO_SURFACE;
static EGLContext g_ctx = EGL_NO_CONTEXT;

#ifdef UMK3_PS4
/* the system's table of precompiled shaders, as the toolchain's Piglet
 * sample declares it (libScePrecompiledShaders) */
typedef struct {
    char *ident;
    unsigned char hash[16];
    uint64_t len;
    unsigned char *code;
} ShaderBlob;
extern ShaderBlob scePrecompiledShaderEntries[];

static OrbisPglWindow g_win = { 0, SCREEN_W, SCREEN_H, 0 };

static int load_module(const char *name)
{
    char path[256];
    int start_ret = 0;
    int32_t h;

    snprintf(path, sizeof path, "/%s/common/lib/%s", sceKernelGetFsSandboxRandomWord(), name);
    say("loading %s\n", path);
    h = (int32_t)sceKernelLoadStartModule(path, 0, NULL, 0, NULL, &start_ret);
    say("  -> 0x%08x (module_start returned %d)\n", (unsigned)h, start_ret);
    return h >= 0;
}

static int platform_open(void)
{
    OrbisPglConfig cfg;

    R[T_MODULE] = load_module("libScePigletv2VSH.sprx") ? R_PASS : R_FAIL;
    if (R[T_MODULE] != R_PASS)
        return 0;
    if (!load_module("libScePrecompiledShaders.sprx"))
        say("the precompiled shaders' module did not load\n");

    /* as the toolchain's Piglet sample sets it up */
    memset(&cfg, 0, sizeof cfg);
    cfg.size = sizeof cfg;
    cfg.flags = ORBIS_PGL_FLAGS_USE_COMPOSITE_EXT | ORBIS_PGL_FLAGS_USE_FLEXIBLE_MEMORY | 0x60;
    cfg.processOrder = 1;
    cfg.systemSharedMemorySize = 250 * 1024 * 1024;
    cfg.videoSharedMemorySize = 512 * 1024 * 1024;
    cfg.maxMappedFlexibleMemory = 170 * 1024 * 1024;
    cfg.drawCommandBufferSize = 1 * 1024 * 1024;
    cfg.lcueResourceBufferSize = 1 * 1024 * 1024;
    cfg.dbgPosCmd_0x40 = SCREEN_W;
    cfg.dbgPosCmd_0x44 = SCREEN_H;
    cfg.dbgPosCmd_0x48 = 0;
    cfg.dbgPosCmd_0x4C = 0;
    cfg.unk_0x5C = 2;
    if (!scePigletSetConfigurationVSH(&cfg)) {
        say("scePigletSetConfigurationVSH failed\n");
        return 0;
    }
    return 1;
}

static int platform_surface(EGLConfig config)
{
    static const EGLint attrs[] = { EGL_RENDER_BUFFER, EGL_BACK_BUFFER, EGL_NONE };
    g_surf = eglCreateWindowSurface(g_dpy, config, &g_win, attrs);
    return g_surf != EGL_NO_SURFACE;
}

static EGLint platform_surface_bit(void) { return EGL_WINDOW_BIT; }

static void platform_sleep_frame(void) { sceKernelUsleep(16000); }

#else

static int platform_open(void)
{
    R[T_MODULE] = R_PASS;               /* nothing to load: libGLESv2 is linked */
    return 1;
}

static int platform_surface(EGLConfig config)
{
    const EGLint attrs[] = { EGL_WIDTH, SCREEN_W, EGL_HEIGHT, SCREEN_H, EGL_NONE };
    g_surf = eglCreatePbufferSurface(g_dpy, config, attrs);
    return g_surf != EGL_NO_SURFACE;
}

static EGLint platform_surface_bit(void) { return EGL_PBUFFER_BIT; }

static void platform_sleep_frame(void) { }

#endif

static int context_open(void)
{
    const EGLint attrs[] = {
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
        EGL_DEPTH_SIZE, 0, EGL_STENCIL_SIZE, 0,
        EGL_SAMPLE_BUFFERS, 0, EGL_SAMPLES, 0,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
        EGL_SURFACE_TYPE, platform_surface_bit(),
        EGL_NONE,
    };
    static const EGLint ctx_attrs[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
    EGLConfig config;
    EGLint major = 0, minor = 0, n = 0;

    g_dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (g_dpy == EGL_NO_DISPLAY) { say("eglGetDisplay failed\n"); return 0; }
    if (!eglInitialize(g_dpy, &major, &minor)) { say("eglInitialize: 0x%x\n", eglGetError()); return 0; }
    say("EGL %d.%d\n", major, minor);
    if (!eglBindAPI(EGL_OPENGL_ES_API)) { say("eglBindAPI: 0x%x\n", eglGetError()); return 0; }
    if (!eglChooseConfig(g_dpy, attrs, &config, 1, &n) || n < 1) {
        say("eglChooseConfig: 0x%x, %d configs\n", eglGetError(), n);
        return 0;
    }
    if (!platform_surface(config)) { say("the surface: 0x%x\n", eglGetError()); return 0; }
    g_ctx = eglCreateContext(g_dpy, config, EGL_NO_CONTEXT, ctx_attrs);
    if (g_ctx == EGL_NO_CONTEXT) { say("eglCreateContext: 0x%x\n", eglGetError()); return 0; }
    if (!eglMakeCurrent(g_dpy, g_surf, g_surf, g_ctx)) { say("eglMakeCurrent: 0x%x\n", eglGetError()); return 0; }
    eglSwapInterval(g_dpy, 1);
    return 1;
}

/* ------------------------------------------------------------- shaders */

static GLuint compile(GLenum type, const char *src, const char *what)
{
    GLuint s;
    GLint ok = 0, len = 0;
    char log[4096];

    say("compiling the %s shader...\n", what);
    s = glCreateShader(type);
    if (!s) {
        say("  glCreateShader: 0 (GL error 0x%x)\n", glGetError());
        return 0;
    }
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    glGetShaderiv(s, GL_INFO_LOG_LENGTH, &len);
    log[0] = 0;
    if (len > 1)
        glGetShaderInfoLog(s, sizeof log, NULL, log);
    say("  %s (GL error 0x%x)%s%s\n", ok ? "compiled" : "did NOT compile", glGetError(),
        log[0] ? "; log: " : "", log);
    if (!ok) {
        glDeleteShader(s);
        return 0;
    }
    return s;
}

static GLuint link(GLuint vs, GLuint fs)
{
    GLuint p = glCreateProgram();
    GLint ok = 0;
    char log[4096];

    glAttachShader(p, vs);
    glAttachShader(p, fs);
    glBindAttribLocation(p, 0, "a_pos");          /* as rgl_gles2.c */
    glBindAttribLocation(p, 1, "a_col");
    glBindAttribLocation(p, 2, "a_uv");
    glLinkProgram(p);
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    log[0] = 0;
    glGetProgramInfoLog(p, sizeof log, NULL, log);
    say("linking: %s%s%s\n", ok ? "linked" : "did NOT link", log[0] ? "; log: " : "", log);
    if (!ok) {
        glDeleteProgram(p);
        return 0;
    }
    return p;
}

/* ------------------------------------------------------------- drawing */

typedef struct {
    float x, y, z, w;
    unsigned char rgba[4];
    float u, v;
} vtx;

static GLuint g_vbo;
static GLint u_mode, u_afunc, u_aref, u_tex;

/* a quad in clip space, texture 0..1 over it; mode and the alpha test as
 * rgl_gles2.c sets them (afunc: GL's enum less 0x200, plus one; 0 none) */
static void quad(float x0, float y0, float x1, float y1, const unsigned char c[4],
                 float mode, float afunc, float aref)
{
    vtx q[6];
    const float k[6][4] = { { x0, y0, 0, 0 }, { x1, y0, 1, 0 }, { x1, y1, 1, 1 },
                            { x0, y0, 0, 0 }, { x1, y1, 1, 1 }, { x0, y1, 0, 1 } };
    int i;

    for (i = 0; i < 6; i++) {
        q[i].x = k[i][0];
        q[i].y = k[i][1];
        q[i].z = 0.0f;
        q[i].w = 1.0f;
        memcpy(q[i].rgba, c, 4);
        q[i].u = k[i][2];
        q[i].v = k[i][3];
    }
    glUniform1f(u_mode, mode);
    glUniform1f(u_afunc, afunc);
    glUniform1f(u_aref, aref);
    glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof q, q, GL_STREAM_DRAW);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(vtx), (const void *)offsetof(vtx, x));
    glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(vtx), (const void *)offsetof(vtx, rgba));
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(vtx), (const void *)offsetof(vtx, u));
    glDrawArrays(GL_TRIANGLES, 0, 6);
}

static GLuint texture(int w, int h, const unsigned char *px)
{
    GLuint t;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return t;
}

/* a 64x64 framebuffer with a colour texture, and a depth buffer if asked */
static GLuint target(GLuint *color, GLuint *depth, GLenum depth_fmt)
{
    GLuint fb;
    GLenum st;

    *color = texture(64, 64, NULL);
    glGenFramebuffers(1, &fb);
    glBindFramebuffer(GL_FRAMEBUFFER, fb);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, *color, 0);
    if (depth) {
        glGenRenderbuffers(1, depth);
        glBindRenderbuffer(GL_RENDERBUFFER, *depth);
        glRenderbufferStorage(GL_RENDERBUFFER, depth_fmt, 64, 64);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, *depth);
    }
    st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    say("framebuffer 64x64%s: status 0x%x (%s)\n", depth ? " with depth" : "", st,
        st == GL_FRAMEBUFFER_COMPLETE ? "complete" : "NOT complete");
    return st == GL_FRAMEBUFFER_COMPLETE ? fb : 0;
}

static int expect(const char *what, int x, int y, int r, int g, int b)
{
    unsigned char p[4] = { 0, 0, 0, 0 };
    int ok;

    glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
    ok = abs(p[0] - r) <= 3 && abs(p[1] - g) <= 3 && abs(p[2] - b) <= 3;
    say("  %s %-38s at %2d,%2d: %3d %3d %3d, want %3d %3d %3d\n", ok ? "ok  " : "FAIL",
        what, x, y, p[0], p[1], p[2], r, g, b);
    return ok;
}

static int draw_test(GLuint prog)
{
    static const unsigned char white[4] = { 255, 255, 255, 255 };
    static const unsigned char texels[16] = { 255, 0, 0, 255, 0, 255, 0, 255,
                                              0, 0, 255, 255, 255, 255, 255, 255 };
    static const unsigned char red40[4] = { 255, 0, 0, 102 }, red60[4] = { 255, 0, 0, 153 };
    GLuint fb, color, t1, t2;
    int ok = 1;

    say("drawing with the renderer's shaders:\n");
    fb = target(&color, NULL, 0);
    if (!fb)
        return 0;
    glViewport(0, 0, 64, 64);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST);
    glClearColor(0, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(prog);
    glUniform1i(u_tex, 0);
    glActiveTexture(GL_TEXTURE0);

    /* the bottom half: MODULATE with a white texel, so the vertex colour;
     * the alpha test GREATER 0.5 drops the left (alpha 0.4), keeps the
     * right (0.6) */
    t1 = texture(1, 1, white);
    quad(-1, -1, 0, 0, red40, 1.0f, (float)(0x204 - 0x200 + 1), 0.5f);
    quad(0, -1, 1, 0, red60, 1.0f, (float)(0x204 - 0x200 + 1), 0.5f);
    /* the top half: REPLACE with a 2x2 texture, t = 0 its first row */
    t2 = texture(2, 2, texels);
    quad(-1, 0, 1, 1, white, 2.0f, 0.0f, 0.0f);
    glFinish();

    ok &= expect("alpha 0.4 dropped by the alpha test", 16, 16, 0, 0, 255);
    ok &= expect("alpha 0.6 kept, the vertex colour", 48, 16, 255, 0, 0);
    ok &= expect("REPLACE: texel 0 (red), lower left", 16, 40, 255, 0, 0);
    ok &= expect("REPLACE: texel 1 (green), lower right", 48, 40, 0, 255, 0);
    ok &= expect("REPLACE: texel 2 (blue), upper left", 16, 56, 0, 0, 255);
    ok &= expect("REPLACE: texel 3 (white), upper right", 48, 56, 255, 255, 255);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fb);
    glDeleteTextures(1, &color);
    glDeleteTextures(1, &t1);
    glDeleteTextures(1, &t2);
    return ok;
}

static int npot_test(GLuint prog)
{
    static unsigned char px[3 * 5 * 4];
    static const unsigned char white[4] = { 255, 255, 255, 255 };
    GLuint fb, color, t;
    int i, ok;

    say("a 3x5 texture, clamped, no mipmaps:\n");
    for (i = 0; i < 15; i++) {
        px[i * 4 + 0] = 0; px[i * 4 + 1] = 255; px[i * 4 + 2] = 255; px[i * 4 + 3] = 255;
    }
    fb = target(&color, NULL, 0);
    if (!fb)
        return 0;
    glViewport(0, 0, 64, 64);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(prog);
    t = texture(3, 5, px);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    quad(-1, -1, 1, 1, white, 1.0f, 0.0f, 0.0f);
    glFinish();
    ok = expect("the 3x5 texture's cyan", 32, 32, 0, 255, 255);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fb);
    glDeleteTextures(1, &color);
    glDeleteTextures(1, &t);
    return ok;
}

/* ---------------------------------------------------------- the screen */

static void bar_color(int r, float c[3])
{
    c[0] = r == R_FAIL ? 0.9f : r == R_PASS ? 0.1f : 0.45f;
    c[1] = r == R_PASS ? 0.85f : r == R_FAIL ? 0.1f : 0.45f;
    c[2] = r == R_SKIP ? 0.45f : 0.1f;
}

static int g_good;                      /* the renderer can work as it is */

#define BAR_W  (SCREEN_W / 16)
#define BAR_GAP (SCREEN_W / 64)
#define BAR_X(i) (SCREEN_W / 32 + (i) * (BAR_W + BAR_GAP))
#define BAR_Y  (SCREEN_H * 4 / 10)
#define BAR_H  (SCREEN_H * 3 / 10)

/* clears alone, so it shows even when no shader can be made */
static void draw_bars(void)
{
    int i;
    float c[3];

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, SCREEN_W, SCREEN_H);
    glDisable(GL_SCISSOR_TEST);
    glColorMask(1, 1, 1, 1);
    if (g_good)
        glClearColor(0.0f, 0.22f, 0.0f, 1.0f);
    else
        glClearColor(0.3f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_SCISSOR_TEST);
    for (i = 0; i < T_COUNT; i++) {
        bar_color(R[i], c);
        glScissor(BAR_X(i), BAR_Y, BAR_W, BAR_H);
        glClearColor(c[0], c[1], c[2], 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
    }
    glScissor(BAR_X(0) + BAR_W / 4, BAR_Y - BAR_W, BAR_W / 2, BAR_W / 2);   /* bar 1's mark */
    glClearColor(1, 1, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);
}

/* ------------------------------------------------------------------ main */

static void gl_info(void)
{
    GLboolean compiler = GL_FALSE;
    GLint n = 0, maxtex = 0, i;
    GLint fmts[16];

    say("GL_VENDOR    %s\n", (const char *)glGetString(GL_VENDOR));
    say("GL_RENDERER  %s\n", (const char *)glGetString(GL_RENDERER));
    say("GL_VERSION   %s\n", (const char *)glGetString(GL_VERSION));
    say("GLSL         %s\n", (const char *)glGetString(GL_SHADING_LANGUAGE_VERSION));
    say("extensions   %s\n", (const char *)glGetString(GL_EXTENSIONS));
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxtex);
    say("max texture  %d\n", maxtex);
    glGetBooleanv(GL_SHADER_COMPILER, &compiler);
    say("GL_SHADER_COMPILER %s\n", compiler ? "true" : "false");
    R[T_HAS_COMPILER] = compiler ? R_PASS : R_FAIL;
    glGetIntegerv(GL_NUM_SHADER_BINARY_FORMATS, &n);
    say("shader binary formats: %d", n);
    if (n > 16)
        n = 16;
    if (n > 0) {
        glGetIntegerv(GL_SHADER_BINARY_FORMATS, fmts);
        for (i = 0; i < n; i++)
            say(" 0x%x", fmts[i]);
    }
    say("\n");
}

static void precompiled_list(void)
{
#ifdef UMK3_PS4
    ShaderBlob *e;
    int n = 0;

    say("the system's precompiled shaders (libScePrecompiledShaders):\n");
    for (e = scePrecompiledShaderEntries; e && e->ident; e++, n++)
        say("  %-48s %6llu bytes\n", e->ident, (unsigned long long)e->len);
    say("%d precompiled shaders\n", n);
    R[T_PRECOMPILED] = n > 0 ? R_PASS : R_FAIL;
#endif
}

int main(int argc, char **argv)
{
    GLuint vs = 0, fs = 0, prog = 0;
    int i, fails = 0;

#ifdef UMK3_PS4
    (void)argc; (void)argv;
    log_open("/usb0/umk3_piglet_probe.txt");
    log_open("/mnt/usb0/umk3_piglet_probe.txt");
    log_open("/data/umk3_piglet_probe.txt");
    log_open("/download0/umk3_piglet_probe.txt");
#else
    log_open(argc > 1 ? argv[1] : "umk3_piglet_probe.txt");
#endif
    say("UMK3 Piglet probe: can the port's OpenGL ES 2 renderer work here?\n");

    if (!platform_open() || !context_open()) {
        R[T_CONTEXT] = R[T_MODULE] == R_PASS ? R_FAIL : R_SKIP;
        say("no GL context: nothing more can be tried\n");
        goto report;                    /* no screen either: the log has it */
    }
    R[T_CONTEXT] = R_PASS;
    gl_info();

    vs = compile(GL_VERTEX_SHADER, rgl_gles2_vs, "vertex");
    fs = compile(GL_FRAGMENT_SHADER, rgl_gles2_fs, "fragment");
    R[T_VS] = vs ? R_PASS : R_FAIL;
    R[T_FS] = fs ? R_PASS : R_FAIL;
#ifdef UMK3_PS4
    if (!vs || !fs) {
        /* a shader compiler in a module of its own, if the firmware has
         * one; the name is a guess, and a missing module only fails */
        R[T_SHACC] = load_module("libSceShaccVSH.sprx") ? R_PASS : R_FAIL;
        if (R[T_SHACC] == R_PASS) {
            if (!vs)
                vs = compile(GL_VERTEX_SHADER, rgl_gles2_vs, "vertex");
            if (!fs)
                fs = compile(GL_FRAGMENT_SHADER, rgl_gles2_fs, "fragment");
            R[T_SHACC_COMPILE] = vs && fs ? R_PASS : R_FAIL;
        }
    }
#endif
    if (vs && fs) {
        prog = link(vs, fs);
        R[T_LINK] = prog ? R_PASS : R_FAIL;
    }
    if (prog) {
        u_mode = glGetUniformLocation(prog, "u_mode");
        u_afunc = glGetUniformLocation(prog, "u_afunc");
        u_aref = glGetUniformLocation(prog, "u_aref");
        u_tex = glGetUniformLocation(prog, "u_tex");
        glGenBuffers(1, &g_vbo);
        R[T_DRAW] = draw_test(prog) ? R_PASS : R_FAIL;
        R[T_NPOT] = npot_test(prog) ? R_PASS : R_FAIL;
    }
    {
        const char *ext = (const char *)glGetString(GL_EXTENSIONS);
        GLenum fmt = ext && strstr(ext, "GL_OES_depth24") ? GL_DEPTH_COMPONENT24_OES : GL_DEPTH_COMPONENT16;
        GLuint color, depth, fb;
        say("depth format: %s\n", fmt == GL_DEPTH_COMPONENT16 ? "16-bit" : "24-bit");
        fb = target(&color, &depth, fmt);
        R[T_FBO_DEPTH] = fb ? R_PASS : R_FAIL;
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        if (fb)
            glDeleteFramebuffers(1, &fb);
        glDeleteTextures(1, &color);
        glDeleteRenderbuffers(1, &depth);
    }
    precompiled_list();
    g_good = R[T_LINK] == R_PASS && R[T_DRAW] == R_PASS;

report:
    say("\nresults (bar: result):\n");
    for (i = 0; i < T_COUNT; i++) {
        say("  %2d  %-28s %s\n", i + 1, k_name[i], res_name(R[i]));
        fails += R[i] == R_FAIL;
    }
    say("%d failed; the renderer as it is: %s\n", fails,
        g_good ? "CAN work here" : "CANNOT work here as it is");
    if (R[T_CONTEXT] != R_PASS) {
#ifdef UMK3_PS4
        for (;;)
            sceKernelUsleep(1000000);   /* close it with the PS button */
#else
        return 100;
#endif
    }

#ifdef UMK3_PS4
    for (;;) {                          /* the bars until it is closed (PS button) */
        draw_bars();
        eglSwapBuffers(g_dpy, g_surf);
        platform_sleep_frame();
    }
#else
    /* Linux: the bars drawn once and read back, so the screen's own code
     * is checked too */
    draw_bars();
    glFinish();
    {
        int bad = 0;
        say("the screen, read back:\n");
        for (i = 0; i < T_COUNT; i++) {
            float c[3];
            char what[64];
            bar_color(R[i], c);
            snprintf(what, sizeof what, "bar %d (%s)", i + 1, res_name(R[i]));
            bad += !expect(what, BAR_X(i) + BAR_W / 2, BAR_Y + BAR_H / 2,
                           (int)(c[0] * 255 + 0.5f), (int)(c[1] * 255 + 0.5f), (int)(c[2] * 255 + 0.5f));
        }
        bad += !expect("bar 1's mark", BAR_X(0) + BAR_W / 2, BAR_Y - BAR_W + BAR_W / 4, 255, 255, 255);
        bad += !expect("the background", 4, 4, g_good ? 0 : 77, g_good ? 56 : 0, 0);
        platform_sleep_frame();
        eglSwapBuffers(g_dpy, g_surf);
        say("%d failed, %d wrong on the screen\n", fails, bad);
        return fails + bad;
    }
#endif
}
