# PS4 port (jailbroken console, homebrew)

**Status:** step 1 of 5 done (an OpenGL ES 2 renderer, checked on Linux).
Nothing has run on a PS4 yet.

The game runs on a jailbroken PS4 as homebrew, built from the player's own
`.ipa` exactly as the PC port is: no game data or binary is in this
repository or in a package made from it. The decompiled game
(`src/decomp/`) is plain C that already runs on 64-bit x86 in the PC port,
and the PS4's CPU is 64-bit x86, so the port is about the runtime around it
(`src/runtime/`): drawing, input, sound, files and packaging.

## Why OpenGL ES 2

The PS4 has neither desktop OpenGL nor Vulkan. Homebrew draws either with
GNM (the console's native API, whose headers are not public, so not usable
in an open repository) or with Piglet, the system's OpenGL ES 2.0 library.
The port's OpenGL renderer uses desktop-only calls (`glBegin`,
`glMatrixMode`, `glPushAttrib`), so it cannot run on Piglet. Vulkan and
Direct3D 12 already draw through `render/rgl_ff.c`, which keeps OpenGL's
fixed function and hands each draw to a backend as clip-space vertices and
a state key. OpenGL ES 2 became a fourth backend of it.

## The steps

| # | Step | Status |
|---|---|---|
| 1 | `render/rgl_gles2.c`: an OpenGL ES 2 backend for `rgl_ff.c`, checked on Linux | **done**: `tests/rgl_test.c gles2`, 32 checks pass, CI job `renderers` |
| 2 | The runtime built with the OpenOrbis toolchain; online (EOS SDK has no PS4 build), Discord and the Windows-only parts left out | not started |
| 3 | PS4 glue: file paths (`/data/umk3/`), the controller, audio out, Piglet's context and swap | not started |
| 4 | A `.pkg`, and a PC-side script that takes the `.ipa`, extracts the tables and cross-compiles | not started |
| 5 | Tried on a console by the person who owns it, with logs sent back | not started |

## Step 1: what was done and checked (2026-12-06)

- `src/runtime/render/rgl_gles2.c`: the backend. One GLSL ES 1.00 program
  does the texture environment (MODULATE / REPLACE) and the alpha test;
  blending, depth (`LESS`, as Vulkan and Direct3D 12), culling, the colour
  mask, viewport and scissor are ES 2 state, set only when they change.
  Every entry point is fetched by name through `rgl_gles2_proc`, which the
  platform sets; nothing links against a GL library.
- What ES 2 lacks is emulated or left out:
  - `glBlitFramebuffer`: a quad drawn from the source's colour texture
    (the window copied out first when it is the source). Flips and scaling
    carry over.
  - Multisampling: targets are single-sampled, `max_samples` is 1, so the
    3D resolution's antialiasing is off.
  - Textures whose sides are not powers of two, without
    `GL_OES_texture_npot`: clamped and not mipmapped.
  - A mip chain that is not complete: ES 2 has no `GL_TEXTURE_MAX_LEVEL`, so
    the driver makes the whole chain.
  - ENHANCED LIGHTING, AMBIENT OCCLUSION, RTX and PHOTO MODE's pass: their
    hooks are NULL, which `rgl_ff.c` reads as "none". With
    `rt_shadows=1` the scene is drawn without shadows.
- `umk3.ini renderer=gles2` picks it (`rgl_parse`). `sdl_gl.c` makes an
  ES 2.0 context for it and falls back to desktop OpenGL if there is none.
  The settings menu names it OPENGL ES 2 and saves it back as it was. It is
  not offered in the menu's cycle on a PC.
- `UMK3_GLES2_STRICT=1` (a test aid) holds the backend to ES 2.0 core
  alone: no NPOT mipmaps or repeat, no anisotropy, 16-bit depth. Piglet's
  extensions are not known yet.

Checks run here (Linux, Mesa llvmpipe under Xvfb):

| Run | Result |
|---|---|
| `rgl_test opengl` (the reference) | 30 / 30 |
| `rgl_test gles2` | 32 / 32 |
| `UMK3_GLES2_STRICT=1 rgl_test gles2` | 32 / 32 |
| both `gles2` runs again with AddressSanitizer and UBSan | no errors |
| `tools/ci_compile_linux.py clang` (every game source) | 94 / 94 |
| launcher `npm test` | 39 pass, 4 skipped |

The test's new checks cover a non-power-of-two texture with mipmapped
sampling asked for, a flipped blit with the window as its source, and
shadows asked for with no shadow map.

**Not checked:** the game itself running with `renderer=gles2`. That needs
the data tables from a `.ipa`, which is not in this environment. That is
the next thing to try on a PC with the game:
`renderer=gles2` in `umk3.ini`, then a fight, the menus and the select
screen. Expect no antialiasing and no ENHANCED LIGHTING.

## Open questions for the console

- Which firmware and jailbreak the console is on. This decides which
  system libraries homebrew can load.
- Whether Piglet's shader compiler is available at run time. If it is
  not, the two shaders in `rgl_gles2.c` must be compiled ahead of time.
- Piglet's extensions: NPOT, depth24, anisotropy.
- Performance with one vertex upload a draw. `draw_indexed` is NULL, so
  `rgl_ff.c` expands the fighters' indexed meshes. Indexed draws need
  `GL_OES_element_index_uint` for 32-bit indices.
