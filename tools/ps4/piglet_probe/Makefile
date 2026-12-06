# tools/ps4/piglet_probe -- the PS4 Piglet probe as a homebrew .pkg.
#
# Needs the OpenOrbis PS4 toolchain (a release from
# github.com/OpenOrbis/OpenOrbis-PS4-Toolchain, unpacked) with
# OO_PS4_TOOLCHAIN set to its folder, and clang and ld.lld. Linux, macOS or
# WSL on Windows. Run `make` in this folder; the result is
# IV0000-UMKP00001_00-PIGLETPROBE00000.pkg. See README.md.
#
# Adapted from the toolchain's own samples/piglet/Makefile.

TITLE       := UMK3 Piglet Probe
VERSION     := 1.00
TITLE_ID    := UMKP00001
CONTENT_ID  := IV0000-UMKP00001_00-PIGLETPROBE00000

# C only (no libc++), as the toolchain's dialogs sample; Piglet and the
# precompiled shaders' table as its piglet sample
LIBS        := -lc -lkernel -lSceSysmodule -lSceSystemService -lScePigletv2VSH -lScePrecompiledShaders

TOOLCHAIN   := $(OO_PS4_TOOLCHAIN)
REPO        := $(abspath ../../..)
INTDIR      := build
SAMPLE      := $(TOOLCHAIN)/samples/piglet

# the package's files the toolchain provides, copied from its Piglet sample
# (not kept in this repository)
SYSFILES    := sce_sys/icon0.png sce_sys/about/right.sprx
LIBMODULES  := sce_module/libc.prx sce_module/libSceFios2.prx

AUTHINFO    := "000000000000000000000000001C004000FF000000000080000000000000000000000000000000000000008000400040000000000000008000000000000000080040FFFF000000F000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000"

CFLAGS      := --target=x86_64-pc-freebsd12-elf -fPIC -funwind-tables -c -O1 -Wall \
               -DUMK3_PS4 -I$(REPO)/src/runtime/render \
               -isysroot $(TOOLCHAIN) -isystem $(TOOLCHAIN)/include
LDFLAGS     := -m elf_x86_64 -pie --script $(TOOLCHAIN)/link.x --eh-frame-hdr \
               -L$(TOOLCHAIN)/lib $(LIBS) $(TOOLCHAIN)/lib/crt1.o

UNAME_S     := $(shell uname -s)
ifeq ($(UNAME_S),Linux)
	CC      := clang
	LD      := ld.lld
	CDIR    := linux
endif
ifeq ($(UNAME_S),Darwin)
	CC      := /usr/local/opt/llvm/bin/clang
	LD      := /usr/local/opt/llvm/bin/ld.lld
	CDIR    := macos
endif

all: check $(CONTENT_ID).pkg

check:
	@test -n "$(TOOLCHAIN)" || { echo "OO_PS4_TOOLCHAIN is not set: the OpenOrbis toolchain's folder"; exit 1; }
	@test -f "$(TOOLCHAIN)/link.x" || { echo "$(TOOLCHAIN) is not the OpenOrbis toolchain (no link.x)"; exit 1; }
	@test -f "$(TOOLCHAIN)/lib/crt1.o" || { echo "$(TOOLCHAIN)/lib has no crt1.o: use a release, not the source repository"; exit 1; }

$(CONTENT_ID).pkg: pkg.gp4
	$(TOOLCHAIN)/bin/$(CDIR)/PkgTool.Core pkg_build $< .

pkg.gp4: eboot.bin $(SYSFILES) sce_sys/param.sfo $(LIBMODULES)
	$(TOOLCHAIN)/bin/$(CDIR)/create-gp4 -out $@ --content-id=$(CONTENT_ID) --files "$^"

sce_sys/icon0.png sce_sys/about/right.sprx sce_module/libc.prx sce_module/libSceFios2.prx:
	@mkdir -p $(dir $@)
	cp "$(SAMPLE)/$@" $@

sce_sys/param.sfo: Makefile
	@mkdir -p sce_sys
	$(TOOLCHAIN)/bin/$(CDIR)/PkgTool.Core sfo_new $@
	$(TOOLCHAIN)/bin/$(CDIR)/PkgTool.Core sfo_setentry $@ APP_TYPE --type Integer --maxsize 4 --value 1
	$(TOOLCHAIN)/bin/$(CDIR)/PkgTool.Core sfo_setentry $@ APP_VER --type Utf8 --maxsize 8 --value '$(VERSION)'
	$(TOOLCHAIN)/bin/$(CDIR)/PkgTool.Core sfo_setentry $@ ATTRIBUTE --type Integer --maxsize 18 --value 0
	$(TOOLCHAIN)/bin/$(CDIR)/PkgTool.Core sfo_setentry $@ CATEGORY --type Utf8 --maxsize 4 --value 'gde'
	$(TOOLCHAIN)/bin/$(CDIR)/PkgTool.Core sfo_setentry $@ FORMAT --type Utf8 --maxsize 4 --value 'obs'
	$(TOOLCHAIN)/bin/$(CDIR)/PkgTool.Core sfo_setentry $@ CONTENT_ID --type Utf8 --maxsize 48 --value '$(CONTENT_ID)'
	$(TOOLCHAIN)/bin/$(CDIR)/PkgTool.Core sfo_setentry $@ DOWNLOAD_DATA_SIZE --type Integer --maxsize 4 --value 0
	$(TOOLCHAIN)/bin/$(CDIR)/PkgTool.Core sfo_setentry $@ SYSTEM_VER --type Integer --maxsize 4 --value 1020
	$(TOOLCHAIN)/bin/$(CDIR)/PkgTool.Core sfo_setentry $@ TITLE --type Utf8 --maxsize 128 --value '$(TITLE)'
	$(TOOLCHAIN)/bin/$(CDIR)/PkgTool.Core sfo_setentry $@ TITLE_ID --type Utf8 --maxsize 12 --value '$(TITLE_ID)'
	$(TOOLCHAIN)/bin/$(CDIR)/PkgTool.Core sfo_setentry $@ VERSION --type Utf8 --maxsize 8 --value '$(VERSION)'

eboot.bin: $(INTDIR)/piglet_probe.o
	$(LD) $< -o $(INTDIR)/piglet_probe.elf $(LDFLAGS)
	$(TOOLCHAIN)/bin/$(CDIR)/create-fself -in=$(INTDIR)/piglet_probe.elf -out=$(INTDIR)/piglet_probe.oelf --eboot "eboot.bin" --paid 0x3800000000000035 --authinfo $(AUTHINFO)

$(INTDIR)/piglet_probe.o: src/piglet_probe.c $(REPO)/src/runtime/render/rgl_gles2_shaders.h
	@mkdir -p $(INTDIR)
	$(CC) $(CFLAGS) -o $@ $<

clean:
	rm -rf $(INTDIR) eboot.bin pkg.gp4 sce_sys sce_module $(CONTENT_ID).pkg

.PHONY: all check clean
