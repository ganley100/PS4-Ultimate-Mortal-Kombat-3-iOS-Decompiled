# PS4 port (jailbroken console, homebrew)

**Status:** step 1 of 5 done (an OpenGL ES 2 renderer, checked on Linux).
Step 2 started: findings below. The toolchain could not be downloaded
here, so a probe app (`tools/ps4/piglet_probe`) was written for the owner
to build and run on the console. Its results decide how the renderer gets
its shaders.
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
| 2 | The runtime built with the OpenOrbis toolchain; online (EOS SDK has no PS4 build), Discord and the Windows-only parts left out | **started**: Piglet's setup read from the toolchain's sample; the shader question found; blocked on the toolchain's release download |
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

## The target console (2026-12-06)

The owner's PS4 is on firmware 14.02. News and guide sites report a
browser-based jailbreak for 14.02 (Afterglow) that loads GoldHEN 2.4b18.14.
It must be run again after every boot. GoldHEN is what installs homebrew
`.pkg` files, so the route of step 4 is open on this firmware. These reports
come from fan and news sites and have not been checked here.

## Step 2 findings (2026-12-06)

From the OpenOrbis toolchain's own Piglet sample
(`samples/piglet/piglet/PigletApplication.cpp` in OpenOrbis-PS4-Toolchain):

- The context is made with EGL 1.4 after `scePigletSetConfigurationVSH`
  (memory sizes, flags). The sample loads `libScePigletv2VSH.sprx` with
  `sceKernelLoadStartModule`. The platform layer of step 3 will do the
  same and set `rgl_gles2_proc` to `eglGetProcAddress`, `rgl_gles2_swap`
  to `eglSwapBuffers`.
- **Shaders:** the sample never compiles GLSL. It takes shaders, already
  compiled to PSSL (Sony's format), from the system module
  `libScePrecompiledShaders.sprx` and hands them to `glShaderBinary`
  (format 0, the only one Piglet has). `rgl_gles2.c` compiles its two GLSL
  shaders at run time (`glCompileShader`). Whether Piglet can do that on a
  retail console is the first thing to test on the hardware. If it cannot,
  the options are:
  1. Load the system's shader compiler module, if the firmware has one,
     before Piglet (unverified).
  2. Build the backend from shaders in `libScePrecompiledShaders.sprx`, read
     on the player's console at run time (nothing redistributed). The
     alpha test needs `discard`, so a shader that has one must exist there.
  3. Ship PSSL binaries. This needs Sony's shader compiler, which is part of
     the official SDK. **Not acceptable for this repository.**
- **Blocked here:** the toolchain's libraries (C library headers, libc++,
  the system library stubs, `crt1.o`) and its tools (`create-fself`,
  `PkgTool`) come only as a GitHub release download. This session's network
  refuses release downloads from repositories outside the project's scope.
  Nothing PS4-side can be compiled or checked here until the toolchain is
  available.

## The Piglet probe (2026-12-06)

`tools/ps4/piglet_probe/` (README there) is a homebrew app. It opens Piglet
as the toolchain's sample does, then tries to compile `rgl_gles2.c`'s own
two shaders, which now live in `render/rgl_gles2_shaders.h` and are shared
by both. If they do not compile, it loads a shader compiler module and tries
again (`libSceShaccVSH.sprx`: the name is a guess). It then draws with them
into a 64x64 framebuffer and reads the pixels back. It also checks a depth
framebuffer and an NPOT texture, and lists the system's precompiled
shaders. Each result is a bar on the screen (drawn with clears, so it shows
even with no shaders), and a log goes to a USB stick or `/data/`.

Checked: on Linux against Mesa's ES 2 every check passes, and the bars are
read back from the screen (CI job `renderers`). The PS4 branch compiles
with the Makefile's flags (`--target=x86_64-pc-freebsd12-elf -fPIC
-DUMK3_PS4`) against the toolchain's headers, the host's C headers standing
in for its C library. Its imports are those of the toolchain's Piglet
sample, plus `sceKernelUsleep`. **Not checked:** linking with a toolchain
release, packaging, and running on a console. The owner builds and runs it.

## Open questions for the console

- Whether Piglet's `glCompileShader` works: the probe's bars 3 to 9.
- Piglet's extensions: NPOT, depth24, anisotropy.
- Performance with one vertex upload a draw. `draw_indexed` is NULL, so
  `rgl_ff.c` expands the fighters' indexed meshes. Indexed draws need
  `GL_OES_element_index_uint` for 32-bit indices.
