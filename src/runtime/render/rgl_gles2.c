/*
 * rgl_gles2.c -- OpenGL ES 2.0, the backend for systems with no desktop
 * OpenGL and no Vulkan: the PS4's homebrew GL (Piglet), WebGL, phones.
 * Port, not in the binary.
 *
 * rgl_ff.c keeps the fixed function and hands over each draw as clip-space
 * vertices and a state key (rgl.h's backend interface); here they become
 * one small GLSL ES 1.00 program, the texture environment (MODULATE /
 * REPLACE) and the alpha test in its fragment shader, and plain ES 2 state
 * for the rest. ES 2 keeps OpenGL's conventions -- clip space z from -w to
 * w, a lower-left origin for the window, framebuffers and glReadPixels,
 * textures' first row at t = 0 -- so the rectangles and vertices go through
 * as rgl_ff.c gives them; Vulkan's and Direct3D 12's flips are not needed.
 *
 * What ES 2 does not have:
 *
 *   glBlitFramebuffer    a quad drawn from the source's colour texture (a
 *                        window source copied out first); flips and
 *                        scaling come with the quad
 *   multisampling        render targets are single-sampled, and
 *                        max_samples is 1, so the 3D resolution's
 *                        antialiasing is off
 *   NPOT textures        without GL_OES_texture_npot, a texture whose size
 *                        is not a power of two is clamped and not mipmapped
 *   ENHANCED LIGHTING    shadow maps, dynamic lights, ambient occlusion, RTX
 *                        and PHOTO MODE's pass: their hooks are NULL, which
 *                        rgl_ff.c takes as "this backend has none"
 *
 * No GL header is used and nothing is linked: every entry point comes from
 * rgl_gles2_proc, which the platform sets before rgl_open (sdl_gl.c from
 * SDL_GL_GetProcAddress; a console from its own GL library). The names are
 * kept in a table of pointers, so they never meet rgl_front.c's global
 * glX functions, which are the game's.
 */
#include <stdio.h>
#include <stdlib.h>
#include <stddef.h>
#include <string.h>
#include "rgl.h"

#if defined(_WIN32) && !defined(_WIN64)
#  define APIENTRY_ __stdcall
#else
#  define APIENTRY_
#endif

typedef unsigned int  GLenum, GLbitfield, GLuint;
typedef int           GLint, GLsizei;
typedef unsigned char GLboolean, GLubyte;
typedef float         GLfloat, GLclampf;
typedef char          GLchar;
typedef ptrdiff_t     GLsizeiptr_;

#define GL_ZERO 0
#define GL_ONE 1
#define GL_SRC_COLOR 0x0300
#define GL_ONE_MINUS_SRC_COLOR 0x0301
#define GL_SRC_ALPHA 0x0302
#define GL_ONE_MINUS_SRC_ALPHA 0x0303
#define GL_DST_ALPHA 0x0304
#define GL_ONE_MINUS_DST_ALPHA 0x0305
#define GL_DST_COLOR 0x0306
#define GL_ONE_MINUS_DST_COLOR 0x0307
#define GL_LINES 0x0001
#define GL_TRIANGLES 0x0004
#define GL_FRONT 0x0404
#define GL_BACK 0x0405
#define GL_CCW 0x0901
#define GL_CULL_FACE 0x0B44
#define GL_DEPTH_TEST 0x0B71
#define GL_BLEND 0x0BE2
#define GL_SCISSOR_TEST 0x0C11
#define GL_LESS 0x0201
#define GL_UNPACK_ALIGNMENT 0x0CF5
#define GL_PACK_ALIGNMENT 0x0D05
#define GL_MAX_TEXTURE_SIZE 0x0D33
#define GL_TEXTURE_2D 0x0DE1
#define GL_UNSIGNED_BYTE 0x1401
#define GL_FLOAT 0x1406
#define GL_RGBA 0x1908
#define GL_RENDERER 0x1F01
#define GL_EXTENSIONS 0x1F03
#define GL_NEAREST 0x2600
#define GL_LINEAR 0x2601
#define GL_NEAREST_MIPMAP_NEAREST 0x2700
#define GL_LINEAR_MIPMAP_NEAREST 0x2701
#define GL_NEAREST_MIPMAP_LINEAR 0x2702
#define GL_LINEAR_MIPMAP_LINEAR 0x2703
#define GL_TEXTURE_MAG_FILTER 0x2800
#define GL_TEXTURE_MIN_FILTER 0x2801
#define GL_TEXTURE_WRAP_S 0x2802
#define GL_TEXTURE_WRAP_T 0x2803
#define GL_REPEAT 0x2901
#define GL_CLAMP_TO_EDGE 0x812F
#define GL_TEXTURE_MAX_ANISOTROPY 0x84FE
#define GL_TEXTURE0 0x84C0
#define GL_ARRAY_BUFFER 0x8892
#define GL_STREAM_DRAW 0x88E0
#define GL_FRAGMENT_SHADER 0x8B30
#define GL_VERTEX_SHADER 0x8B31
#define GL_COMPILE_STATUS 0x8B81
#define GL_LINK_STATUS 0x8B82
#define GL_FRAMEBUFFER 0x8D40
#define GL_RENDERBUFFER 0x8D41
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#define GL_COLOR_ATTACHMENT0 0x8CE0
#define GL_DEPTH_ATTACHMENT 0x8D00
#define GL_DEPTH_COMPONENT16 0x81A5
#define GL_DEPTH_COMPONENT24 0x81A6     /* GL_OES_depth24 */
#define GL_COLOR_BUFFER_BIT 0x00004000
#define GL_DEPTH_BUFFER_BIT 0x00000100

/* every entry point used, fetched by name at open */
#define GLES2_FUNCS(X)                                                              \
    X(void, ActiveTexture, (GLenum t))                                              \
    X(void, AttachShader, (GLuint p, GLuint s))                                     \
    X(void, BindAttribLocation, (GLuint p, GLuint i, const GLchar *n))              \
    X(void, BindBuffer, (GLenum t, GLuint b))                                       \
    X(void, BindFramebuffer, (GLenum t, GLuint f))                                  \
    X(void, BindRenderbuffer, (GLenum t, GLuint r))                                 \
    X(void, BindTexture, (GLenum t, GLuint x))                                      \
    X(void, BlendFunc, (GLenum s, GLenum d))                                        \
    X(void, BufferData, (GLenum t, GLsizeiptr_ n, const void *d, GLenum u))         \
    X(GLenum, CheckFramebufferStatus, (GLenum t))                                   \
    X(void, Clear, (GLbitfield m))                                                  \
    X(void, ClearColor, (GLclampf r, GLclampf g, GLclampf b, GLclampf a))           \
    X(void, ClearDepthf, (GLclampf d))                                              \
    X(void, ColorMask, (GLboolean r, GLboolean g, GLboolean b, GLboolean a))        \
    X(void, CompileShader, (GLuint s))                                              \
    X(void, CopyTexImage2D, (GLenum t, GLint l, GLenum f, GLint x, GLint y,         \
                             GLsizei w, GLsizei h, GLint b))                        \
    X(GLuint, CreateProgram, (void))                                                \
    X(GLuint, CreateShader, (GLenum t))                                             \
    X(void, CullFace, (GLenum m))                                                   \
    X(void, DeleteBuffers, (GLsizei n, const GLuint *b))                            \
    X(void, DeleteFramebuffers, (GLsizei n, const GLuint *f))                       \
    X(void, DeleteProgram, (GLuint p))                                              \
    X(void, DeleteRenderbuffers, (GLsizei n, const GLuint *r))                      \
    X(void, DeleteShader, (GLuint s))                                               \
    X(void, DeleteTextures, (GLsizei n, const GLuint *t))                           \
    X(void, DepthFunc, (GLenum f))                                                  \
    X(void, DepthMask, (GLboolean f))                                               \
    X(void, Disable, (GLenum c))                                                    \
    X(void, DrawArrays, (GLenum m, GLint f, GLsizei n))                             \
    X(void, Enable, (GLenum c))                                                     \
    X(void, EnableVertexAttribArray, (GLuint i))                                    \
    X(void, Finish, (void))                                                         \
    X(void, FramebufferRenderbuffer, (GLenum t, GLenum a, GLenum rt, GLuint r))     \
    X(void, FramebufferTexture2D, (GLenum t, GLenum a, GLenum tt, GLuint x, GLint l)) \
    X(void, FrontFace, (GLenum m))                                                  \
    X(void, GenBuffers, (GLsizei n, GLuint *b))                                     \
    X(void, GenFramebuffers, (GLsizei n, GLuint *f))                                \
    X(void, GenRenderbuffers, (GLsizei n, GLuint *r))                               \
    X(void, GenTextures, (GLsizei n, GLuint *t))                                    \
    X(void, GenerateMipmap, (GLenum t))                                             \
    X(void, GetIntegerv, (GLenum p, GLint *v))                                      \
    X(void, GetProgramInfoLog, (GLuint p, GLsizei n, GLsizei *l, GLchar *s))        \
    X(void, GetProgramiv, (GLuint p, GLenum e, GLint *v))                           \
    X(void, GetShaderInfoLog, (GLuint s, GLsizei n, GLsizei *l, GLchar *t))         \
    X(void, GetShaderiv, (GLuint s, GLenum e, GLint *v))                            \
    X(const GLubyte *, GetString, (GLenum n))                                       \
    X(GLint, GetUniformLocation, (GLuint p, const GLchar *n))                       \
    X(void, LineWidth, (GLfloat w))                                                 \
    X(void, LinkProgram, (GLuint p))                                                \
    X(void, PixelStorei, (GLenum p, GLint v))                                       \
    X(void, ReadPixels, (GLint x, GLint y, GLsizei w, GLsizei h, GLenum f,          \
                         GLenum t, void *p))                                        \
    X(void, RenderbufferStorage, (GLenum t, GLenum f, GLsizei w, GLsizei h))        \
    X(void, Scissor, (GLint x, GLint y, GLsizei w, GLsizei h))                      \
    X(void, ShaderSource, (GLuint s, GLsizei n, const GLchar *const *t,             \
                           const GLint *l))                                         \
    X(void, TexImage2D, (GLenum t, GLint l, GLint i, GLsizei w, GLsizei h,          \
                         GLint b, GLenum f, GLenum ty, const void *p))              \
    X(void, TexParameterf, (GLenum t, GLenum p, GLfloat v))                         \
    X(void, TexParameteri, (GLenum t, GLenum p, GLint v))                           \
    X(void, TexSubImage2D, (GLenum t, GLint l, GLint x, GLint y, GLsizei w,         \
                            GLsizei h, GLenum f, GLenum ty, const void *p))         \
    X(void, Uniform1f, (GLint l, GLfloat v))                                        \
    X(void, Uniform1i, (GLint l, GLint v))                                          \
    X(void, UseProgram, (GLuint p))                                                 \
    X(void, VertexAttribPointer, (GLuint i, GLint n, GLenum t, GLboolean norm,      \
                                  GLsizei s, const void *p))                        \
    X(void, Viewport, (GLint x, GLint y, GLsizei w, GLsizei h))

#define DECL(ret, name, params) ret (APIENTRY_ *name) params;
static struct { GLES2_FUNCS(DECL) } G;
#undef DECL

void *(*rgl_gles2_proc)(const char *name);
void (*rgl_gles2_swap)(void);
void (*rgl_gles2_interval)(int n);

void plat_size(int *width, int *height);   /* the window's drawable, platform.h */

/* ---------------------------------------------------------------- state */

typedef struct {
    GLuint id;
    int    used, w, h, levels;
    int    pot;                         /* both sides a power of two */
    rgl_samp s;                         /* the sampling last set on it */
    int    s_set;
} es_tex;

typedef struct {
    GLuint fb, color, depth;
    int    used, w, h, has_depth;
} es_target;

static es_tex    *g_tex;
static int        g_ntex;
static es_target *g_tg;
static int        g_ntg;
static int        g_cur;                /* the target draws go to */
static GLuint     g_prog, g_vbo, g_scratch;     /* g_scratch: a window blit's source */
static GLint      u_mode, u_afunc, u_aref, u_tex;
static int        g_npot, g_aniso, g_depth24, g_max_tex;
static int        g_interval = -1;
static char       g_device[256];

/* the last state set, so a run of draws with the same key sets nothing */
static rgl_pipe   g_pipe;
static int        g_pipe_ok;
static int        g_scissor_on = -1;
static rgl_rect   g_vp_last, g_sc_last;
static float      g_mode_last = -1.0f, g_afunc_last = -1.0f, g_aref_last = -1.0f;
static GLuint     g_bound_tex = (GLuint)-1;

static void state_forget(void)
{
    g_pipe_ok = 0;
    g_scissor_on = -1;
    g_vp_last.w = -1;
    g_sc_last.w = -1;
    g_bound_tex = (GLuint)-1;
}

static int is_pot(int v) { return v > 0 && (v & (v - 1)) == 0; }

static int has_ext(const char *list, const char *name)
{
    size_t n = strlen(name);
    const char *p = list;
    while (p && (p = strstr(p, name)) != NULL) {
        if ((p == list || p[-1] == ' ') && (p[n] == ' ' || p[n] == 0))
            return 1;
        p += n;
    }
    return 0;
}

/* ------------------------------------------------------------- program */

static const char k_vs[] =
    "attribute vec4 a_pos;\n"
    "attribute vec4 a_col;\n"
    "attribute vec2 a_uv;\n"
    "varying vec4 v_col;\n"
    "varying vec2 v_uv;\n"
    "void main() { gl_Position = a_pos; v_col = a_col; v_uv = a_uv; }\n";

/* u_mode: RGL_TEX_*; u_afunc: the GL compare enum less 0x200, plus one
 * (0 no test); floats, as ES 2's int uniforms gain nothing here */
static const char k_fs[] =
    "#ifdef GL_FRAGMENT_PRECISION_HIGH\n"
    "precision highp float;\n"
    "#else\n"
    "precision mediump float;\n"
    "#endif\n"
    "uniform sampler2D u_tex;\n"
    "uniform float u_mode;\n"
    "uniform float u_afunc;\n"
    "uniform float u_aref;\n"
    "varying vec4 v_col;\n"
    "varying vec2 v_uv;\n"
    "void main() {\n"
    "    vec4 c = v_col;\n"
    "    if (u_mode > 1.5) c = texture2D(u_tex, v_uv);\n"
    "    else if (u_mode > 0.5) c *= texture2D(u_tex, v_uv);\n"
    "    if (u_afunc > 0.5) {\n"
    "        bool pass = true;\n"
    "        if (u_afunc < 1.5) pass = false;\n"                        /* NEVER */
    "        else if (u_afunc < 2.5) pass = c.a < u_aref;\n"            /* LESS */
    "        else if (u_afunc < 3.5) pass = c.a == u_aref;\n"           /* EQUAL */
    "        else if (u_afunc < 4.5) pass = c.a <= u_aref;\n"           /* LEQUAL */
    "        else if (u_afunc < 5.5) pass = c.a > u_aref;\n"            /* GREATER */
    "        else if (u_afunc < 6.5) pass = c.a != u_aref;\n"           /* NOTEQUAL */
    "        else if (u_afunc < 7.5) pass = c.a >= u_aref;\n"           /* GEQUAL */
    "        if (!pass) discard;\n"
    "    }\n"
    "    gl_FragColor = c;\n"
    "}\n";

static GLuint shader(GLenum type, const char *src)
{
    GLuint s = G.CreateShader(type);
    GLint ok = 0;
    G.ShaderSource(s, 1, &src, NULL);
    G.CompileShader(s);
    G.GetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];
        G.GetShaderInfoLog(s, sizeof log, NULL, log);
        printf("OpenGL ES 2: the %s shader did not compile: %s\n",
               type == GL_VERTEX_SHADER ? "vertex" : "fragment", log);
        G.DeleteShader(s);
        return 0;
    }
    return s;
}

static int program(void)
{
    GLuint vs = shader(GL_VERTEX_SHADER, k_vs), fs = shader(GL_FRAGMENT_SHADER, k_fs);
    GLint ok = 0;

    if (!vs || !fs)
        return 0;
    g_prog = G.CreateProgram();
    G.AttachShader(g_prog, vs);
    G.AttachShader(g_prog, fs);
    G.BindAttribLocation(g_prog, 0, "a_pos");
    G.BindAttribLocation(g_prog, 1, "a_col");
    G.BindAttribLocation(g_prog, 2, "a_uv");
    G.LinkProgram(g_prog);
    G.DeleteShader(vs);
    G.DeleteShader(fs);
    G.GetProgramiv(g_prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024];
        G.GetProgramInfoLog(g_prog, sizeof log, NULL, log);
        printf("OpenGL ES 2: the program did not link: %s\n", log);
        return 0;
    }
    u_mode = G.GetUniformLocation(g_prog, "u_mode");
    u_afunc = G.GetUniformLocation(g_prog, "u_afunc");
    u_aref = G.GetUniformLocation(g_prog, "u_aref");
    u_tex = G.GetUniformLocation(g_prog, "u_tex");
    G.UseProgram(g_prog);
    G.Uniform1i(u_tex, 0);
    return 1;
}

/* --------------------------------------------------------- open / close */

static int es_open(void *window, int width, int height)
{
    const char *ext;
    (void)window; (void)width; (void)height;

    if (!rgl_gles2_proc) {
        printf("OpenGL ES 2: the platform gave no way to its entry points\n");
        return 0;
    }
#define LOAD(ret, name, params)                                                 \
    G.name = (ret (APIENTRY_ *) params)rgl_gles2_proc("gl" #name);             \
    if (!G.name) {                                                              \
        printf("OpenGL ES 2: no gl" #name "\n");                                \
        return 0;                                                               \
    }
    GLES2_FUNCS(LOAD)
#undef LOAD

    snprintf(g_device, sizeof g_device, "%s",
             G.GetString(GL_RENDERER) ? (const char *)G.GetString(GL_RENDERER) : "?");
    ext = (const char *)G.GetString(GL_EXTENSIONS);
    g_npot = has_ext(ext, "GL_OES_texture_npot") || has_ext(ext, "GL_ARB_texture_non_power_of_two");
    g_aniso = has_ext(ext, "GL_EXT_texture_filter_anisotropic");
    g_depth24 = has_ext(ext, "GL_OES_depth24");
    if (getenv("UMK3_GLES2_STRICT")) {
        /* port test aid: ES 2.0 core alone, as the strictest driver has it
         * (no NPOT mipmaps or repeat, no anisotropy, 16-bit depth) */
        g_npot = g_aniso = g_depth24 = 0;
    }
    G.GetIntegerv(GL_MAX_TEXTURE_SIZE, &g_max_tex);
    if (g_max_tex > 0)
        rgl_gles2.max_texture = g_max_tex;
    printf("OpenGL ES 2: %s (npot %d, anisotropy %d, depth24 %d, max texture %d)\n",
           g_device, g_npot, g_aniso, g_depth24, rgl_gles2.max_texture);

    if (!program())
        return 0;
    G.GenBuffers(1, &g_vbo);
    G.BindBuffer(GL_ARRAY_BUFFER, g_vbo);
    G.EnableVertexAttribArray(0);
    G.EnableVertexAttribArray(1);
    G.EnableVertexAttribArray(2);
    G.ActiveTexture(GL_TEXTURE0);
    G.PixelStorei(GL_UNPACK_ALIGNMENT, 1);
    G.PixelStorei(GL_PACK_ALIGNMENT, 1);
    G.DepthFunc(GL_LESS);               /* as rgl_vk.c and rgl_d3d12.c */
    G.FrontFace(GL_CCW);
    G.LineWidth(1.0f);
    g_cur = 0;
    state_forget();
    return 1;
}

static void es_close(void)
{
    int i;

    if (!G.DeleteTextures)              /* never opened */
        return;
    for (i = 1; i < g_ntex; i++)
        if (g_tex[i].used)
            G.DeleteTextures(1, &g_tex[i].id);
    for (i = 1; i < g_ntg; i++)
        if (g_tg[i].used) {
            G.DeleteFramebuffers(1, &g_tg[i].fb);
            G.DeleteTextures(1, &g_tg[i].color);
            if (g_tg[i].depth)
                G.DeleteRenderbuffers(1, &g_tg[i].depth);
        }
    if (g_scratch)
        G.DeleteTextures(1, &g_scratch);
    if (g_vbo)
        G.DeleteBuffers(1, &g_vbo);
    if (g_prog)
        G.DeleteProgram(g_prog);
    free(g_tex);
    free(g_tg);
    g_tex = NULL;
    g_tg = NULL;
    g_ntex = g_ntg = 0;
    g_prog = g_vbo = g_scratch = 0;
    g_interval = -1;
}

static const char *es_device(void) { return g_device; }

/* ------------------------------------------------------------- textures */

static int slot(void **a, int *n, size_t sz, int used_off)
{
    int i;
    for (i = 1; i < *n; i++)
        if (!*(int *)((char *)*a + (size_t)i * sz + (size_t)used_off))
            break;
    if (i >= *n) {
        int m = *n ? *n * 2 : 64;
        void *p = realloc(*a, (size_t)m * sz);
        if (!p)
            return 0;
        memset((char *)p + (size_t)*n * sz, 0, (size_t)(m - *n) * sz);
        *a = p;
        i = *n ? *n : 1;
        *n = m;
    }
    memset((char *)*a + (size_t)i * sz, 0, sz);
    *(int *)((char *)*a + (size_t)i * sz + (size_t)used_off) = 1;
    return i;
}

static void bind_tex(GLuint id)
{
    if (id != g_bound_tex) {
        G.BindTexture(GL_TEXTURE_2D, id);
        g_bound_tex = id;
    }
}

static int es_tex_new(void)
{
    int i = slot((void **)&g_tex, &g_ntex, sizeof *g_tex, (int)offsetof(es_tex, used));
    if (!i)
        return 0;
    G.GenTextures(1, &g_tex[i].id);
    return i;
}

static int full_chain(int w, int h)
{
    int n = 1;
    while (w > 1 || h > 1) {
        w = w > 1 ? w / 2 : 1;
        h = h > 1 ? h / 2 : 1;
        n++;
    }
    return n;
}

static void es_tex_image(int i, int w, int h, int levels, const unsigned char *const *rgba)
{
    es_tex *t;
    int l, lw = w, lh = h;

    if (i <= 0 || i >= g_ntex || !g_tex[i].used)
        return;
    t = &g_tex[i];
    t->w = w;
    t->h = h;
    t->pot = is_pot(w) && is_pot(h);
    t->s_set = 0;
    bind_tex(t->id);
    if (!t->pot && !g_npot)
        levels = 1;                     /* ES 2 core: no mipmaps for these */
    if (levels > 1 && levels != full_chain(w, h)) {
        /* ES 2 has no GL_TEXTURE_MAX_LEVEL: a short chain would leave the
         * texture incomplete (black), so the driver makes the whole one */
        G.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba[0]);
        G.GenerateMipmap(GL_TEXTURE_2D);
        t->levels = full_chain(w, h);
        return;
    }
    for (l = 0; l < levels; l++) {
        G.TexImage2D(GL_TEXTURE_2D, l, GL_RGBA, lw, lh, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba[l]);
        lw = lw > 1 ? lw / 2 : 1;
        lh = lh > 1 ? lh / 2 : 1;
    }
    t->levels = levels;
}

static void es_tex_sub(int i, int x, int y, int w, int h, const void *rgba)
{
    if (i <= 0 || i >= g_ntex || !g_tex[i].used)
        return;
    bind_tex(g_tex[i].id);
    G.TexSubImage2D(GL_TEXTURE_2D, 0, x, y, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
}

static void es_tex_free(int i)
{
    if (i <= 0 || i >= g_ntex || !g_tex[i].used)
        return;
    if (g_bound_tex == g_tex[i].id)
        g_bound_tex = (GLuint)-1;
    G.DeleteTextures(1, &g_tex[i].id);
    g_tex[i].used = 0;
}

/* the sampling as GL has it on the texture object, set when it changes */
static void sample(es_tex *t, const rgl_samp *s)
{
    rgl_samp want = *s;
    GLint mn;

    if (t->levels <= 1)
        want.mip = 0;
    if (!t->pot && !g_npot) {
        want.wrap_s_clamp = want.wrap_t_clamp = 1;
        want.mip = 0;
    }
    if (!g_aniso)
        want.aniso = 1;
    if (t->s_set && memcmp(&want, &t->s, sizeof want) == 0)
        return;
    mn = want.mip == 0 ? (want.min_linear ? GL_LINEAR : GL_NEAREST)
       : want.mip == 1 ? (want.min_linear ? GL_LINEAR_MIPMAP_NEAREST : GL_NEAREST_MIPMAP_NEAREST)
       : (want.min_linear ? GL_LINEAR_MIPMAP_LINEAR : GL_NEAREST_MIPMAP_LINEAR);
    G.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mn);
    G.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, want.mag_linear ? GL_LINEAR : GL_NEAREST);
    G.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, want.wrap_s_clamp ? GL_CLAMP_TO_EDGE : GL_REPEAT);
    G.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, want.wrap_t_clamp ? GL_CLAMP_TO_EDGE : GL_REPEAT);
    if (g_aniso)
        G.TexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY,
                        (GLfloat)(want.aniso ? want.aniso : 1));
    t->s = want;
    t->s_set = 1;
}

/* -------------------------------------------------------------- targets */

static void plain_params(void)
{
    G.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    G.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    G.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    G.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

static GLuint fb_of(int t)
{
    return t > 0 && t < g_ntg && g_tg[t].used ? g_tg[t].fb : 0;
}

static int es_target_new(int w, int h, int samples, int depth)
{
    es_target *t;
    int i;
    (void)samples;                      /* ES 2: single-sampled (max_samples 1) */

    if (w <= 0 || h <= 0)
        return 0;
    i = slot((void **)&g_tg, &g_ntg, sizeof *g_tg, (int)offsetof(es_target, used));
    if (!i)
        return 0;
    t = &g_tg[i];
    t->w = w;
    t->h = h;
    t->has_depth = depth;
    G.GenTextures(1, &t->color);
    bind_tex(t->color);
    G.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    plain_params();
    G.GenFramebuffers(1, &t->fb);
    G.BindFramebuffer(GL_FRAMEBUFFER, t->fb);
    G.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t->color, 0);
    if (depth) {
        G.GenRenderbuffers(1, &t->depth);
        G.BindRenderbuffer(GL_RENDERBUFFER, t->depth);
        G.RenderbufferStorage(GL_RENDERBUFFER, g_depth24 ? GL_DEPTH_COMPONENT24 : GL_DEPTH_COMPONENT16, w, h);
        G.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, t->depth);
    }
    if (G.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        printf("OpenGL ES 2: a %dx%d target (depth %d) is not complete\n", w, h, depth);
        G.BindFramebuffer(GL_FRAMEBUFFER, fb_of(g_cur));
        G.DeleteFramebuffers(1, &t->fb);
        G.DeleteTextures(1, &t->color);
        if (t->depth)
            G.DeleteRenderbuffers(1, &t->depth);
        t->used = 0;
        g_bound_tex = (GLuint)-1;
        return 0;
    }
    G.BindFramebuffer(GL_FRAMEBUFFER, fb_of(g_cur));
    return i;
}

static void es_target_free(int i)
{
    es_target *t;

    if (i <= 0 || i >= g_ntg || !g_tg[i].used)
        return;
    t = &g_tg[i];
    if (g_cur == i) {
        g_cur = 0;
        G.BindFramebuffer(GL_FRAMEBUFFER, 0);
    }
    G.DeleteFramebuffers(1, &t->fb);
    if (g_bound_tex == t->color)
        g_bound_tex = (GLuint)-1;
    G.DeleteTextures(1, &t->color);
    if (t->depth)
        G.DeleteRenderbuffers(1, &t->depth);
    t->used = 0;
}

static void es_target_use(int t)
{
    if (t < 0 || (t > 0 && (t >= g_ntg || !g_tg[t].used)))
        t = 0;
    if (t != g_cur) {
        G.BindFramebuffer(GL_FRAMEBUFFER, fb_of(t));
        g_cur = t;
    }
}

static void es_target_size(int t, int *w, int *h)
{
    *w = *h = 0;
    if (t == 0)
        plat_size(w, h);
    else if (t < g_ntg && g_tg[t].used) {
        *w = g_tg[t].w;
        *h = g_tg[t].h;
    }
}

/* --------------------------------------------------------------- drawing */

static void set_scissor(const rgl_rect *sc)
{
    if (!sc) {
        if (g_scissor_on != 0) {
            G.Disable(GL_SCISSOR_TEST);
            g_scissor_on = 0;
        }
        return;
    }
    if (g_scissor_on != 1) {
        G.Enable(GL_SCISSOR_TEST);
        g_scissor_on = 1;
    }
    if (memcmp(sc, &g_sc_last, sizeof *sc) != 0) {
        G.Scissor(sc->x, sc->y, sc->w, sc->h);
        g_sc_last = *sc;
    }
}

static void es_clear(const rgl_rect *sc, int color, const float rgba[4], int depth, float z)
{
    GLbitfield m = 0;

    if (!color && !depth)
        return;
    set_scissor(sc);
    if (color) {
        G.ColorMask(1, 1, 1, 1);
        G.ClearColor(rgba[0], rgba[1], rgba[2], rgba[3]);
        m |= GL_COLOR_BUFFER_BIT;
    }
    if (depth) {
        G.DepthMask(1);
        G.ClearDepthf(z);
        m |= GL_DEPTH_BUFFER_BIT;
    }
    G.Clear(m);
    g_pipe_ok = 0;                      /* the masks were changed */
}

static GLenum bf(int f)
{
    static const GLenum k[] = {
        GL_ZERO, GL_ONE, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_DST_ALPHA,
        GL_ONE_MINUS_DST_ALPHA, GL_SRC_COLOR, GL_ONE_MINUS_SRC_COLOR, GL_DST_COLOR,
        GL_ONE_MINUS_DST_COLOR,
    };
    return f >= 0 && f < (int)(sizeof k / sizeof k[0]) ? k[f] : GL_ONE;
}

static void set_pipe(const rgl_pipe *p)
{
    const rgl_pipe *o = g_pipe_ok ? &g_pipe : NULL;

    if (!o || o->blend != p->blend)
        (p->blend ? G.Enable : G.Disable)(GL_BLEND);
    if (p->blend && (!o || !o->blend || o->src != p->src || o->dst != p->dst))
        G.BlendFunc(bf(p->src), bf(p->dst));
    if (!o || o->depth_test != p->depth_test)
        (p->depth_test ? G.Enable : G.Disable)(GL_DEPTH_TEST);
    if (!o || o->depth_write != p->depth_write)
        G.DepthMask(p->depth_write ? 1 : 0);
    if (!o || o->cull != p->cull) {
        if (p->cull == RGL_CULL_NONE)
            G.Disable(GL_CULL_FACE);
        else {
            G.Enable(GL_CULL_FACE);
            G.CullFace(p->cull == RGL_CULL_FRONT ? GL_FRONT : GL_BACK);
        }
    }
    if (!o || (o->mask & 15) != (p->mask & 15))
        G.ColorMask(p->mask & 1, (p->mask >> 1) & 1, (p->mask >> 2) & 1, (p->mask >> 3) & 1);
    g_pipe = *p;
    g_pipe_ok = 1;
}

static void set_frag(float mode, float afunc, float aref)
{
    if (mode != g_mode_last) { G.Uniform1f(u_mode, mode); g_mode_last = mode; }
    if (afunc != g_afunc_last) { G.Uniform1f(u_afunc, afunc); g_afunc_last = afunc; }
    if (aref != g_aref_last) { G.Uniform1f(u_aref, aref); g_aref_last = aref; }
}

static void set_viewport(const rgl_rect *vp)
{
    if (memcmp(vp, &g_vp_last, sizeof *vp) != 0) {
        G.Viewport(vp->x, vp->y, vp->w, vp->h);
        g_vp_last = *vp;
    }
}

static void put_vertices(const rgl_vtx *v, int n)
{
    /* orphaned each draw: the driver keeps the old one for the draws in
     * flight */
    G.BufferData(GL_ARRAY_BUFFER, (GLsizeiptr_)((size_t)n * sizeof *v), v, GL_STREAM_DRAW);
    G.VertexAttribPointer(0, 4, GL_FLOAT, 0, (GLsizei)sizeof *v, (const void *)offsetof(rgl_vtx, x));
    G.VertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, 1, (GLsizei)sizeof *v, (const void *)offsetof(rgl_vtx, rgba));
    G.VertexAttribPointer(2, 2, GL_FLOAT, 0, (GLsizei)sizeof *v, (const void *)offsetof(rgl_vtx, u));
}

static void es_draw(const rgl_pipe *p, const rgl_frag *f, int tex, const rgl_samp *s,
                    const rgl_rect *viewport, const rgl_rect *scissor,
                    const rgl_vtx *v, int n)
{
    int mode = f->tex_mode;
    float afunc = 0.0f;

    if (n <= 0)
        return;
    /* ENHANCED LIGHTING's passes (the shadow map's depth, the occlusion,
     * PHOTO MODE) never come here: their hooks are NULL. A draw marked
     * as one is drawn as a plain one. */
    if (mode != RGL_TEX_NONE && (tex <= 0 || tex >= g_ntex || !g_tex[tex].used))
        mode = RGL_TEX_NONE;
    if (mode != RGL_TEX_NONE) {
        bind_tex(g_tex[tex].id);
        if (s)
            sample(&g_tex[tex], s);
    }
    if (f->alpha_func >= 0x200 && f->alpha_func <= 0x207)
        afunc = f->alpha_func == 0x207 ? 0.0f : (float)(f->alpha_func - 0x200 + 1);
    set_pipe(p);
    set_frag((float)mode, afunc, f->alpha_ref);
    set_viewport(viewport);
    set_scissor(scissor);
    put_vertices(v, n);
    G.DrawArrays(p->topo == RGL_LINES ? GL_LINES : GL_TRIANGLES, 0, n);
}

/* glBlitFramebuffer: the source's colour drawn as a quad over the
 * destination's rectangle; corners as GL gives them, so a flip in either
 * stays a flip */
static void es_blit(int src, const rgl_rect *a, int dst, const rgl_rect *b, int linear)
{
    int sw, sh, dw, dh, keep = g_cur;
    GLuint stex;
    float u0, v0, u1, v1, x0, y0, x1, y1;
    rgl_vtx q[6];
    rgl_rect vp;
    rgl_pipe p;
    int i;

    if (src > 0 && (src >= g_ntg || !g_tg[src].used)) return;
    if (dst > 0 && (dst >= g_ntg || !g_tg[dst].used)) return;
    if (!a->w || !a->h || !b->w || !b->h) return;
    es_target_size(src, &sw, &sh);
    es_target_size(dst, &dw, &dh);
    if (sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0) return;

    if (src > 0) {
        stex = g_tg[src].color;
        u0 = (float)a->x / sw;
        v0 = (float)a->y / sh;
        u1 = (float)(a->x + a->w) / sw;
        v1 = (float)(a->y + a->h) / sh;
    } else {
        /* the window has no texture: its rectangle copied into one */
        int x = a->w < 0 ? a->x + a->w : a->x, y = a->h < 0 ? a->y + a->h : a->y;
        int w = a->w < 0 ? -a->w : a->w, h = a->h < 0 ? -a->h : a->h;
        if (!g_scratch)
            G.GenTextures(1, &g_scratch);
        bind_tex(g_scratch);
        es_target_use(0);
        G.CopyTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, x, y, w, h, 0);
        stex = g_scratch;
        u0 = a->w < 0 ? 1.0f : 0.0f;
        u1 = 1.0f - u0;
        v0 = a->h < 0 ? 1.0f : 0.0f;
        v1 = 1.0f - v0;
    }
    bind_tex(stex);
    G.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, linear ? GL_LINEAR : GL_NEAREST);
    G.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, linear ? GL_LINEAR : GL_NEAREST);
    G.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    G.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    x0 = 2.0f * b->x / dw - 1.0f;
    y0 = 2.0f * b->y / dh - 1.0f;
    x1 = 2.0f * (b->x + b->w) / dw - 1.0f;
    y1 = 2.0f * (b->y + b->h) / dh - 1.0f;
    memset(q, 0, sizeof q);
    {
        const float c[6][4] = { { x0, y0, u0, v0 }, { x1, y0, u1, v0 }, { x1, y1, u1, v1 },
                                { x0, y0, u0, v0 }, { x1, y1, u1, v1 }, { x0, y1, u0, v1 } };
        for (i = 0; i < 6; i++) {
            q[i].x = c[i][0];
            q[i].y = c[i][1];
            q[i].w = 1.0f;
            q[i].u = c[i][2];
            q[i].v = c[i][3];
            q[i].rgba[0] = q[i].rgba[1] = q[i].rgba[2] = q[i].rgba[3] = 255;
        }
    }
    memset(&p, 0, sizeof p);
    p.topo = RGL_TRIS;
    p.cull = RGL_CULL_NONE;
    p.mask = 15;
    vp.x = 0; vp.y = 0; vp.w = dw; vp.h = dh;

    es_target_use(dst);
    set_pipe(&p);
    set_frag((float)RGL_TEX_REPLACE, 0.0f, 0.0f);
    set_viewport(&vp);
    set_scissor(NULL);
    put_vertices(q, 6);
    G.DrawArrays(GL_TRIANGLES, 0, 6);
    if (src > 0) {                      /* a target's texture keeps its plain sampling */
        G.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        G.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    }
    es_target_use(keep);
}

static void es_read(int t, const rgl_rect *r, unsigned char *rgba)
{
    int keep = g_cur;
    es_target_use(t);
    G.ReadPixels(r->x, r->y, r->w, r->h, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    es_target_use(keep);
}

static void es_present(void)
{
    int want = rgl_vsync ? (rgl_swap_interval > 0 ? rgl_swap_interval : 1) : 0;

    if (want != g_interval && rgl_gles2_interval) {
        rgl_gles2_interval(want);
        g_interval = want;
    }
    if (rgl_gles2_swap)
        rgl_gles2_swap();
    if (rgl_low_latency)
        G.Finish();                     /* at most one frame between a tick and the screen */
}

static void es_finish(void)
{
    G.Finish();
}

rgl_backend rgl_gles2 = {
    "OpenGL ES 2", es_open, es_close, es_device, 2048, 1,
    es_tex_new, es_tex_image, es_tex_sub, es_tex_free,
    es_target_new, es_target_free, es_target_use, es_target_size,
    es_clear, es_draw, es_blit, es_read, es_present, es_finish,
    NULL,                               /* shadow_map */
    NULL,                               /* lights */
    NULL,                               /* shadow_map2 */
    NULL,                               /* screen_map */
    NULL,                               /* draw_indexed: rgl_ff.c expands */
    NULL,                               /* rt_scene */
    NULL,                               /* reflect_map */
};
