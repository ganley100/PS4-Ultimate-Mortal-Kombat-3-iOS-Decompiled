# PS4 Piglet probe

A small homebrew app that answers one question before the PS4 port goes
further: **can the port's OpenGL ES 2 renderer (`src/runtime/render/rgl_gles2.c`)
work on the PS4's OpenGL ES 2 library, Piglet?** The renderer compiles its
two shaders when it starts. The PS4's own sample programs never do that:
they use shaders compiled in advance. Only the console can say whether it can.

It is not the game and needs no game files. It reads nothing and writes one
text file.

## Building

You need:

- The **OpenOrbis PS4 toolchain**, a *release*, not the source repository:
  [github.com/OpenOrbis/OpenOrbis-PS4-Toolchain/releases](https://github.com/OpenOrbis/OpenOrbis-PS4-Toolchain/releases).
  Unpack it and set `OO_PS4_TOOLCHAIN` to its folder.
- **clang** and **ld.lld** (Ubuntu or Debian: `sudo apt install clang lld make`).
- Linux, macOS, or **WSL** (Ubuntu) on Windows.

```bash
export OO_PS4_TOOLCHAIN=/path/to/OpenOrbis/PS4Toolchain
cd tools/ps4/piglet_probe
make
```

The result is `IV0000-UMKP00001_00-PIGLETPROBE00000.pkg`. The package's
icon and system files are copied from the toolchain's own Piglet sample.

If `PkgTool.Core` stops with an error about ICU or globalization, run
`export DOTNET_SYSTEM_GLOBALIZATION_INVARIANT=1` and `make` again.

## Running it on the console

1. Start the jailbreak and GoldHEN.
2. Copy the `.pkg` to the root of a USB stick (FAT32 or exFAT). Install it
   from **Settings > Debug Settings > Game > Package Installer**.
3. Leave the USB stick in: the log is written to it.
4. Start **UMK3 Piglet Probe**. It runs its checks in a second or two and
   then shows twelve bars. Close it with the PS button.

## Reading the result

The **background** is dark green when the renderer can work as it is, and
dark red when it cannot. Each bar is one check, left to right; a small
white square sits under bar 1. Green passed, red failed, grey not tried.

| Bar | Check |
|---:|---|
| 1 | Piglet's module loaded |
| 2 | an EGL context and window |
| 3 | the driver says it compiles shaders (`GL_SHADER_COMPILER`) |
| 4 | the renderer's vertex shader compiles |
| 5 | its fragment shader compiles |
| 6 | a shader compiler module loaded (only tried if 4 or 5 failed) |
| 7 | both compile after it (only tried if 6 passed) |
| 8 | the program links |
| 9 | drawing with it gives the right pixels (texture modes, the alpha test) |
| 10 | a framebuffer with a depth buffer works |
| 11 | a texture whose sides are not powers of two works |
| 12 | the system's precompiled shaders were found |

Please send back:

- A **photo of the screen**.
- The **log**, `umk3_piglet_probe.txt`, from the USB stick's root. If it is
  not there, look for it in `/data/` (GoldHEN's FTP server, port 2121). It
  holds the GL version and extensions, every compiler message, and the list
  of the system's precompiled shaders. The last of these is what the port
  needs if bars 4 to 7 are red.

If the app freezes or the console shows an error, that is a result too. The
log is written line by line, so its last line says which step it stopped at.

## Checked so far

The probe builds and runs on Linux against Mesa's OpenGL ES 2, where every
check passes. The CI job `renderers` runs it there on every push.

On the PS4 side, the probe compiles for the PS4 against the toolchain's
headers, with the Makefile's flags. It imports the same system functions as
the toolchain's Piglet sample. Linking with a toolchain release and running
it on a console have not been done yet.
