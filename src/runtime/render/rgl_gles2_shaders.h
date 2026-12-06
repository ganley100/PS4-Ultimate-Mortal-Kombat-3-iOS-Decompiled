/*
 * rgl_gles2_shaders.h -- the two GLSL ES 1.00 shaders of rgl_gles2.c. Port,
 * not in the binary. In a header of their own so the PS4 probe
 * (tools/ps4/piglet_probe) compiles exactly these.
 *
 * Vertex attributes: 0 a_pos (clip space), 1 a_col (RGBA bytes,
 * normalised), 2 a_uv.
 */
#ifndef UMK3_RGL_GLES2_SHADERS_H
#define UMK3_RGL_GLES2_SHADERS_H

static const char rgl_gles2_vs[] =
    "attribute vec4 a_pos;\n"
    "attribute vec4 a_col;\n"
    "attribute vec2 a_uv;\n"
    "varying vec4 v_col;\n"
    "varying vec2 v_uv;\n"
    "void main() { gl_Position = a_pos; v_col = a_col; v_uv = a_uv; }\n";

/* u_mode: RGL_TEX_*; u_afunc: the GL compare enum less 0x200, plus one
 * (0 no test); floats, as ES 2's int uniforms gain nothing here */
static const char rgl_gles2_fs[] =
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

#endif
