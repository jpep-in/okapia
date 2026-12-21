# Copyright (C) 2026  Jonathan Pepin
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Makefile — render the firmware's interface on the development machine.
#
# The firmware's drawing code has no Circle dependency on purpose, so it builds
# here with the host compiler and every component can be looked at without a
# kernel, a card or an emulator. The contributor guide asks for host tests wherever they are
# possible; for an interface, "possible" means exactly this.
#
#   make            build and render specimen.ppm at 1x
#   make view       render at 2x and open it
#

ROOT     = ../..
FIRMWARE = $(ROOT)/src/firmware
GEN      = $(ROOT)/build/generated
FONTDIR  = $(ROOT)/assets/fonts
# The faces: TeX Gyre Heros, regular and bold (scripts/fetch-fonts.sh), carried
# whole as bytes and rasterised at run time (src/firmware/okapia_font_vector.cpp).
OTF      = $(FONTDIR)/texgyreheros-regular.otf $(FONTDIR)/texgyreheros-bold.otf
STB      = $(ROOT)/external/stb

FONT_SRC = $(GEN)/okapia_font_data.cpp
ICON_SRC = $(GEN)/okapia_icons_data.cpp
STR_SRC  = $(GEN)/okapia_strings_data.cpp
STR_IDS  = $(GEN)/okapia_strings_ids.h
LIBSRCS  = $(wildcard $(FIRMWARE)/*.cpp) $(ROOT)/src/common/video_sizes_okapia.cpp $(FONT_SRC) $(ICON_SRC) $(STR_SRC)
LIBOBJS  = $(notdir $(LIBSRCS:.cpp=.o))

CXXFLAGS = -O2 -Wall -Wextra -Wno-unused-parameter -I$(FIRMWARE) -I$(GEN) -I$(STB) -std=c++14

VPATH = $(FIRMWARE):$(ROOT)/src/common:$(GEN):.

# Two files of the platform layer build here too, and they are the two where a
# mistake costs data rather than pixels: prefs_okapia.cpp, which can silently
# drop somebody's settings, and hfs_volume_okapia.cpp, which reads volumes we
# must never damage. Neither touches Circle for anything but the log, so
# shims/okapia_circle.h — force-included ahead of the real one, whose include
# guard then swallows it — is the whole cost. They come with upstream's prefs
# tables, so the checks run against the real keyword lists and not a copy.
# The shared platform files; the Circle host's, for the network clock.
CIRCLE   = $(ROOT)/src/common
CHOST    = $(ROOT)/src/hosts/circle
MACEMU   = $(ROOT)/external/macemu/BasiliskII/src
LIBHFS   = $(ROOT)/external/hfsutils/libhfs

PLATFORM_CXXFLAGS = -O2 -Wall -Wextra -Wno-unused-parameter -std=c++14 \
    -include shims/okapia_circle.h -Ishims -I$(CIRCLE) -I$(CIRCLE)/sheepshaver -I$(MACEMU)/include \
    -I$(MACEMU)/Unix -I$(MACEMU)/uae_cpu_2021 -I$(LIBHFS) \
    -DDIRECT_ADDRESSING -DFPU_UAE -idirafter $(CHOST)
PLATFORM_OBJS = p_prefs_okapia.o p_hfs_volume_okapia.o p_prefs.o p_prefs_items.o \
                p_compositor_okapia.o p_video_sizes_okapia.o p_rom_chime.o \
                p_mac_layout.o
HFS_SRCS      = $(wildcard $(LIBHFS)/*.c)
HFS_OBJS      = $(addprefix hfs_,$(notdir $(HFS_SRCS:.c=.o)))

all: specimen.ppm check

$(FONT_SRC): $(ROOT)/scripts/gen-blob.py $(OTF)
	@mkdir -p $(GEN)
	$(ROOT)/scripts/gen-blob.py $@ OkapiaOutlineRegular $(word 1,$(OTF)) OkapiaOutlineBold $(word 2,$(OTF))

$(ICON_SRC): $(ROOT)/scripts/gen-icons.py $(ROOT)/assets/icons/system-icons.c \
              $(ROOT)/assets/icons/cdrom-icon.c
	@mkdir -p $(GEN)
	$(ROOT)/scripts/gen-icons.py $@ \
	    $(ROOT)/assets/icons/system-icons.c \
	    $(ROOT)/assets/icons/cdrom-icon.c

$(STR_SRC) $(STR_IDS): $(ROOT)/scripts/gen-strings.py $(ROOT)/assets/strings.tsv
	@mkdir -p $(GEN)
	$(ROOT)/scripts/gen-strings.py $(STR_SRC) $(STR_IDS) $(ROOT)/assets/strings.tsv

# -MMD -MP, and the .d files pulled back in below: without them a change to a
# header rebuilds nothing and the link mixes two layouts of the same struct.
%.o: %.cpp $(FONT_SRC) $(ICON_SRC) $(STR_SRC) $(STR_IDS)
	$(CXX) $(CXXFLAGS) -MMD -MP -c -o $@ $<

# The generated sources get rules of their own rather than leaning on VPATH: a
# pattern rule cannot match a file that does not exist yet, so on a fresh clone —
# where build/generated is empty — make declared it had no rule for these and
# stopped. It only ever worked here because the files were already lying around.
okapia_font_data.o: $(FONT_SRC)
	$(CXX) $(CXXFLAGS) -MMD -MP -c -o $@ $<

okapia_icons_data.o: $(ICON_SRC)
	$(CXX) $(CXXFLAGS) -MMD -MP -c -o $@ $<

okapia_strings_data.o: $(STR_SRC) $(STR_IDS)
	$(CXX) $(CXXFLAGS) -MMD -MP -c -o $@ $<

-include $(wildcard *.d)

render_specimen: $(LIBOBJS) render_specimen.o
	$(CXX) -o $@ $^

check_geometry: $(LIBOBJS) check_geometry.o
	$(CXX) -o $@ $^

check_screen: $(LIBOBJS) check_screen.o
	$(CXX) -o $@ $^

render_chooser: $(LIBOBJS) render_chooser.o chooser_sample.o
	$(CXX) -o $@ $^

check_chooser: $(LIBOBJS) check_chooser.o chooser_sample.o
	$(CXX) -o $@ $^

render_pages: $(LIBOBJS) render_pages.o pages_sample.o
	$(CXX) -o $@ $^

render_website: $(LIBOBJS) render_website.o
	$(CXX) -o $@ $^

check_pages: $(LIBOBJS) check_pages.o pages_sample.o
	$(CXX) -o $@ $^

# The platform objects carry a p_ prefix and libhfs an hfs_ one: without them
# prefs.cpp from upstream and prefs_okapia.cpp from here would both want to be
# prefs.o, and the second would quietly win.
p_%.o: $(CIRCLE)/%.cpp
	$(CXX) $(PLATFORM_CXXFLAGS) -MMD -MP -c -o $@ $<

# The engine-specific half of the platform layer. mac_layout is pure arithmetic
# and touches neither Circle nor macemu, which is exactly why it is checked here
# rather than discovered on a card.
p_%.o: $(CIRCLE)/sheepshaver/%.cpp
	$(CXX) $(PLATFORM_CXXFLAGS) -MMD -MP -c -o $@ $<

p_%.o: $(CHOST)/%.cpp
	$(CXX) $(PLATFORM_CXXFLAGS) -MMD -MP -c -o $@ $<

p_%.o: $(MACEMU)/%.cpp
	$(CXX) $(PLATFORM_CXXFLAGS) -MMD -MP -c -o $@ $<

hfs_%.o: $(LIBHFS)/%.c
	$(CC) -O2 -w -I$(LIBHFS) -MMD -MP -c -o $@ $<

# An explicit rule, because the pattern above would build it with the firmware's
# include paths and it needs the platform's.
check_platform.o: check_platform.cpp
	$(CXX) $(PLATFORM_CXXFLAGS) -MMD -MP -c -o $@ $<

check_platform: check_platform.o hfsplus_image.o $(PLATFORM_OBJS) $(HFS_OBJS)
	$(CXX) -o $@ $^

# Okapia_Prefs written beside and renamed: prefs_okapia.cpp compiled as the
# desktop compiles it, with CardPath() pointing into a temporary folder, and its
# rename() routed through the check, which can refuse to replace a file as
# FatFs does on the board.
ph_prefs_okapia.o: $(CIRCLE)/prefs_okapia.cpp
	$(CXX) $(PLATFORM_CXXFLAGS) -DOKAPIA_HOSTED -Drename=OkapiaTestRename -MMD -MP -c -o $@ $<

check_prefs_file.o: check_prefs_file.cpp
	$(CXX) $(PLATFORM_CXXFLAGS) -DOKAPIA_HOSTED -MMD -MP -c -o $@ $<

check_prefs_file: check_prefs_file.o ph_prefs_okapia.o p_prefs.o p_prefs_items.o p_video_sizes_okapia.o
	$(CXX) -o $@ $^

# The volumes at the root of a card, as the boot menu lists them: hfs_volume_okapia.cpp
# compiled as the desktop compiles it, with CardPath() pointing into a temporary folder.
ph_hfs_volume_okapia.o: $(CIRCLE)/hfs_volume_okapia.cpp
	$(CXX) $(PLATFORM_CXXFLAGS) -DOKAPIA_HOSTED -MMD -MP -c -o $@ $<

check_inventory.o: check_inventory.cpp
	$(CXX) $(PLATFORM_CXXFLAGS) -I$(FIRMWARE) -DOKAPIA_HOSTED -MMD -MP -c -o $@ $<

check_inventory: check_inventory.o ph_hfs_volume_okapia.o $(HFS_OBJS)
	$(CXX) -o $@ $^

# The ROM rules and the disk verdicts (src/common/okapia_rom.cpp), pure.
p_okapia_rom.o: $(ROOT)/src/common/okapia_rom.cpp
	$(CXX) $(CXXFLAGS) -I$(ROOT)/src/common -MMD -MP -c -o $@ $<

check_rom.o: check_rom.cpp
	$(CXX) $(CXXFLAGS) -I$(ROOT)/src/common -MMD -MP -c -o $@ $<

check_rom: check_rom.o p_okapia_rom.o
	$(CXX) -o $@ $^

# What a volume is as a card (src/common/okapia_card_check.cpp), pure.
p_okapia_card_check.o: $(ROOT)/src/common/okapia_card_check.cpp
	$(CXX) $(CXXFLAGS) -I$(ROOT)/src/common -MMD -MP -c -o $@ $<

check_card.o: check_card.cpp
	$(CXX) $(CXXFLAGS) -I$(ROOT)/src/common -MMD -MP -c -o $@ $<

check_card: check_card.o p_okapia_card_check.o
	$(CXX) -o $@ $^

# Putting a release on a card (src/hosts/desktop/install*.cpp): standard C++
# and POSIX files, no SDL.
INSTALL_DIR = $(ROOT)/src/hosts/desktop
d_install_manifest.o: $(INSTALL_DIR)/install_manifest.cpp
	$(CXX) -O2 -Wall -Wextra -std=c++17 -I$(INSTALL_DIR) -MMD -MP -c -o $@ $<

d_install_card.o: $(INSTALL_DIR)/install_card.cpp
	$(CXX) -O2 -Wall -Wextra -std=c++17 -I$(INSTALL_DIR) -MMD -MP -c -o $@ $<

MINIZ_DIR = $(ROOT)/external/miniz
MINIZ_INC = -isystem $(MINIZ_DIR) -I$(INSTALL_DIR)/shims
d_install_release.o: $(INSTALL_DIR)/install_release.cpp
	$(CXX) -O2 -Wall -Wextra -std=c++17 -I$(INSTALL_DIR) $(MINIZ_INC) -MMD -MP -c -o $@ $<

d_install_fetch.o: $(INSTALL_DIR)/install_fetch.cpp
	$(CXX) -O2 -Wall -Wextra -std=c++17 -I$(INSTALL_DIR) -MMD -MP -c -o $@ $<

mz_%.o: $(MINIZ_DIR)/%.c
	$(CC) -O2 -w $(MINIZ_INC) -MMD -MP -c -o $@ $<

check_install.o: check_install.cpp
	$(CXX) -O2 -Wall -Wextra -std=c++17 -I$(INSTALL_DIR) $(MINIZ_INC) -MMD -MP -c -o $@ $<

check_install: check_install.o d_install_manifest.o d_install_card.o d_install_release.o d_install_fetch.o \
               mz_miniz.o mz_miniz_tdef.o mz_miniz_tinfl.o mz_miniz_zip.o
	$(CXX) -o $@ $^ -lcurl

# video_blit.cpp is upstream's and lives one directory deeper than the p_ rule
# above can name, so it gets its own. It is the only display code Okapia does
# not write, and patches/macemu/0003 is why it is measured.
p_video_blit.o: $(MACEMU)/CrossPlatform/video_blit.cpp
	$(CXX) $(PLATFORM_CXXFLAGS) -MMD -MP -c -o $@ $<

# video_blit.h sits beside its .cpp rather than in include/, so the test needs
# that directory on the path where the .cpp did not.
check_blit.o: check_blit.cpp
	$(CXX) $(PLATFORM_CXXFLAGS) -I$(MACEMU)/CrossPlatform -MMD -MP -c -o $@ $<

check_blit: check_blit.o p_video_blit.o
	$(CXX) -o $@ $^

# The file-name converters. They need the generated MacRoman table, which the
# kernel build also makes — the rule is here too so this directory stands alone.
MACROMAN_H = $(GEN)/macroman_table.h
$(MACROMAN_H): $(ROOT)/scripts/gen-macroman.py
	@mkdir -p $(GEN)
	$(ROOT)/scripts/gen-macroman.py $@

p_mac_encoding_okapia.o: $(MACROMAN_H) $(CIRCLE)/mac_encoding_okapia.cpp
	$(CXX) $(PLATFORM_CXXFLAGS) -I$(GEN) -MMD -MP -c -o $@ $(CIRCLE)/mac_encoding_okapia.cpp

check_encoding.o: check_encoding.cpp
	$(CXX) $(PLATFORM_CXXFLAGS) -MMD -MP -c -o $@ $<

p_mac_executing_okapia.o: $(CIRCLE)/mac_executing_okapia.cpp
	$(CXX) $(PLATFORM_CXXFLAGS) -MMD -MP -c -o $@ $<

check_encoding: check_encoding.o p_mac_encoding_okapia.o p_mac_executing_okapia.o
	$(CXX) -o $@ $^

# System 6's 24-bit addressing (patches/macemu/0034-0036): the core's masked
# accessors, and the ROM facts the 24-bit MMU globals patch relies on.
check_addressing24.o: check_addressing24.cpp
	$(CXX) $(PLATFORM_CXXFLAGS) -DDIRECT_ADDRESSING_24BIT -MMD -MP -c -o $@ $<

check_addressing24: check_addressing24.o
	$(CXX) -o $@ $^

# The network preferences and the supplicant's configuration. Pure on
# purpose (net_config_okapia.h): no shim, no upstream table.
check_net.o: check_net.cpp
	$(CXX) $(PLATFORM_CXXFLAGS) -MMD -MP -c -o $@ $<

check_net: check_net.o p_net_config_okapia.o p_net_clock.o
	$(CXX) -o $@ $^

# Time zones, summer time and the date in words: the firmware's own code, so
# it links with the firmware's objects.
check_clock: $(LIBOBJS) check_clock.o
	$(CXX) -o $@ $^

# The structural check scripts/run-test.sh runs on an HFS standard volume, which
# macOS's fsck_hfs no longer checks (it traps since macOS 27.2.1).
hfs_check.o: hfs_check.cpp
	$(CXX) -O2 -Wall -Wextra -Wno-deprecated-register -std=c++14 -I$(LIBHFS) -MMD -MP -c -o $@ $<

hfs_check: hfs_check.o $(HFS_OBJS)
	$(CXX) -o $@ $^

check_hfs_check.o: check_hfs_check.cpp
	$(CXX) -O2 -Wall -Wextra -std=c++14 -I$(LIBHFS) -MMD -MP -c -o $@ $<

check_hfs_check: check_hfs_check.o $(HFS_OBJS) hfs_check
	$(CXX) -o $@ check_hfs_check.o $(HFS_OBJS)

# The subject of scripts/check-large-volume.sh: not a check on its own, since
# the defect it exposes lives in the kernel's C library, not on this machine.
make_large_volume.o: make_large_volume.cpp
	$(CXX) -O2 -Wall -I$(LIBHFS) -MMD -MP -c -o $@ $<

make_large_volume: make_large_volume.o $(HFS_OBJS)
	$(CXX) -o $@ $^

# The measurements are part of the build, not something to remember to run: an
# asymmetry of one pixel is invisible on a screenshot and obvious at three. The
# behaviour joins them: what the focus does under a sequence of keys is decidable
# on a machine with no keyboard, so there is no reason to go and look.
# The 68881: the 68K softfloat under fpu_softfloat.cpp, as the kernel compiles
# it, with the known answers and the digest the board is compared against
# (src/common/fpu_selftest.h). It is plain C and needs no shim.
SOFTFLOAT      = $(MACEMU)/uae_cpu_2021/fpu/softfloat
SOFTFLOAT_OBJS = sf_softfloat.o sf_softfloat_fpsp.o sf_softfloat_decimal.o

sf_%.o: $(SOFTFLOAT)/%.c
	$(CC) -O2 -MMD -MP -c -o $@ $<

check_fpu.o: check_fpu.cpp
	$(CXX) $(CXXFLAGS) -I$(CIRCLE) -I$(MACEMU)/uae_cpu_2021 -MMD -MP -c -o $@ $<

check_fpu: check_fpu.o $(SOFTFLOAT_OBJS)
	$(CXX) -o $@ $^

# fpu_softfloat.cpp itself, with the platform's headers as Basilisk II sees
# them and the few symbols of the 68k core it reaches supplied by the test.
FPU_CORE_CXXFLAGS = -O2 -Wall -Wno-unused-parameter -Wno-unused-function -std=c++14 \
    -include shims/okapia_circle.h -Ishims -I$(CIRCLE) -I$(MACEMU)/include -I$(MACEMU)/Unix \
    -I$(MACEMU)/uae_cpu_2021 -DDIRECT_ADDRESSING -DFPU_SOFTFLOAT

fc_fpu_softfloat.o: $(MACEMU)/uae_cpu_2021/fpu/fpu_softfloat.cpp
	$(CXX) $(FPU_CORE_CXXFLAGS) -w -MMD -MP -c -o $@ $<

check_fpu_core.o: check_fpu_core.cpp
	$(CXX) $(FPU_CORE_CXXFLAGS) -MMD -MP -c -o $@ $<

check_fpu_core: check_fpu_core.o fc_fpu_softfloat.o $(SOFTFLOAT_OBJS)
	$(CXX) -o $@ $^

# The tests compile against the submodules as they stand: a series not applied
# gives a binary of the upstream code, which crashed (check_addressing24 read
# 0xAB123456 unmasked, 2026-12-20) instead of failing. Checked first.
patches-check:
	$(ROOT)/scripts/apply-patches.sh --check >/dev/null

check: patches-check check_geometry check_screen check_chooser check_pages check_platform check_prefs_file check_inventory check_rom check_card \
       check_install check_blit check_fastseek check_fastseek_off fastseek.img check_okb_picks \
       check_encoding check_addressing24 check_net check_clock check_fpu check_fpu_core check_hfs_check
	./check_geometry
	./check_screen
	./check_chooser
	./check_pages
	./check_platform
	./check_prefs_file
	./check_inventory
	./check_rom
	python3 -I check_rom_cli.py
	./check_card
	./check_install
	./check_blit
	./check_encoding
	./check_addressing24
	./check_hfs_check
	./check_net
	./check_clock
	./check_fpu
	./check_fpu_core
	./check_fastseek fastseek.img
	./check_fastseek_off fastseek.img
	./check_lib_stamp.sh
	./check_okb_picks
	@$(MAKE) --no-print-directory check-ppc

# The PowerPC core alone (patches/macemu/0017): testppc built here, outside the
# submodule, with the decode cache and without. Every vector must agree between
# the two builds, and the integer stream's digest is pinned: 2,000 blocks of 64
# random integer, CR, XER, load and store instructions; the FP stream's, pinned
# after the interpreter's FP fixes (patches/macemu/0018-0020, 0030-0032), the same with FP
# and FPSCR instructions. A change of digest is an interpreter change, made on
# purpose in its own commit. Last, two threads race on one spcflags word (0024),
# and a CPU made after one that rounded toward zero must round to nearest (0033).
# On an AArch64 host a third build runs the PowerPC translator (0027): compare.py
# holds it to the plain loop on every vector and to testppc's two digests.
# vectors/altivec.txt (0045) must also give every expected answer, in each build:
# AltiVec forms whose destination is a source, once wrong in all of them alike,
# which a comparison between builds cannot see. On the NanoKernel 2 route (0034,
# its port side stubbed in nk2_stubs.cpp), an FPU instruction met with MSR[FP]
# clear must raise FP-unavailable mid-block, in each build: Mac OS 9's lazy FPU
# switch depends on it.
PPC_JIT_TEST := ../../external/macemu/SheepShaver/jit-test
PPC_INT_DIGEST := a9d5c9fb92f6f474
PPC_FP_DIGEST := 1ad8afdacf860dab
check-ppc:
	@$(MAKE) --no-print-directory -C $(PPC_JIT_TEST) OUT=$(CURDIR)/ppc-jit-test
	cd $(PPC_JIT_TEST) && python3 -I compare.py --bin $(CURDIR)/ppc-jit-test
	@for b in testppc testppc-nocache testppc-jit; do \
	   [ -x ppc-jit-test/$$b ] || continue; \
	   n=$$(cd $(PPC_JIT_TEST) && $(CURDIR)/ppc-jit-test/$$b --file vectors/altivec.txt 2>/dev/null | grep -c EXPECT-FAIL); \
	   echo "check-ppc: AltiVec with vD a source, $$b: $$n wrong"; [ "$$n" = 0 ] || exit 1; done
	@a=$$(ppc-jit-test/testppc --stream int 1 2000 2>/dev/null | grep -o 'digest=[0-9a-f]*'); \
	 b=$$(ppc-jit-test/testppc-nocache --stream int 1 2000 2>/dev/null | grep -o 'digest=[0-9a-f]*'); \
	 echo "check-ppc: integer stream $$a (pinned $(PPC_INT_DIGEST)), plain loop $$b"; \
	 [ "$$a" = "digest=$(PPC_INT_DIGEST)" ] && [ "$$a" = "$$b" ]
	@a=$$(ppc-jit-test/testppc --stream fp 1 2000 2>/dev/null | grep -o 'digest=[0-9a-f]*'); \
	 b=$$(ppc-jit-test/testppc-nocache --stream fp 1 2000 2>/dev/null | grep -o 'digest=[0-9a-f]*'); \
	 echo "check-ppc: FP stream $$a (pinned $(PPC_FP_DIGEST)), plain loop $$b"; \
	 [ "$$a" = "digest=$(PPC_FP_DIGEST)" ] && [ "$$a" = "$$b" ]
	ppc-jit-test/testppc --spcflags-race 1000000
	@for b in testppc testppc-nocache testppc-jit; do \
	   [ -x ppc-jit-test/$$b ] || continue; ppc-jit-test/$$b --restart-rounding 2>/dev/null || exit 1; done
	@for b in testppc testppc-nocache testppc-jit; do \
	   [ -x ppc-jit-test/$$b ] || continue; o=$$(ppc-jit-test/$$b --fp-unavailable 2>/dev/null); r=$$?; \
	   echo "$$o" | grep FP-UNAVAILABLE | sed "s/^/check-ppc: $$b: /"; [ $$r = 0 ] || exit 1; done
	@for b in testppc testppc-nocache testppc-jit; do \
	   [ -x ppc-jit-test/$$b ] || continue; o=$$(ppc-jit-test/$$b --vmx-illegal 2>/dev/null); r=$$?; \
	   echo "$$o" | grep VMX-ILLEGAL | sed "s/^/check-ppc: $$b: /"; [ $$r = 0 ] || exit 1; done

.PHONY: patches-check check-ppc

# FatFs's fast seek as the board has it (patches/circle-stdlib/0003): Circle's
# ff.c compiled here, the board's fastseek_circle.cpp over it, and an empty FAT32
# volume of 72 MB in two-sector clusters, the smallest FAT32 that still has
# offsets inside a cluster. check_fastseek writes its own files on a copy in
# memory; the image stays empty.
FATFS_DIR = $(ROOT)/external/circle-stdlib/libs/circle/addon/fatfs

fs_ff.o: $(FATFS_DIR)/ff.c $(FATFS_DIR)/ffconf.h
	$(CC) -O2 -w -I$(FATFS_DIR) -MMD -MP -c -o $@ $<

fs_ffunicode.o: $(FATFS_DIR)/ffunicode.c
	$(CC) -O2 -w -I$(FATFS_DIR) -MMD -MP -c -o $@ $<

fs_fastseek_circle.o: $(CHOST)/fastseek_circle.cpp
	$(CXX) $(PLATFORM_CXXFLAGS) -I$(FATFS_DIR)/.. -MMD -MP -c -o $@ $<

check_fastseek.o: check_fastseek.cpp
	$(CXX) $(PLATFORM_CXXFLAGS) -I$(FATFS_DIR)/.. -I$(CHOST) -MMD -MP -c -o $@ $<

check_fastseek: check_fastseek.o fs_fastseek_circle.o fs_ff.o fs_ffunicode.o
	$(CXX) -o $@ $^

# The same pool over the FatFs of a library built before circle-stdlib/0003:
# ff.c copied with FF_USE_FASTSEEK 0 in its ffconf.h (it includes "ffconf.h"
# from its own folder), fastseek_circle.cpp as the board compiles it.
fastseek-off/fatfs/ff.c: $(FATFS_DIR)/ff.c $(FATFS_DIR)/ff.h $(FATFS_DIR)/ffconf.h $(FATFS_DIR)/diskio.h
	mkdir -p fastseek-off/fatfs
	cp $(FATFS_DIR)/ff.c $(FATFS_DIR)/ff.h $(FATFS_DIR)/diskio.h fastseek-off/fatfs/
	sed 's/^#define FF_USE_FASTSEEK.*/#define FF_USE_FASTSEEK	0/' $(FATFS_DIR)/ffconf.h > fastseek-off/fatfs/ffconf.h
	grep -q 'FF_USE_FASTSEEK.0' fastseek-off/fatfs/ffconf.h

fs_ff_off.o: fastseek-off/fatfs/ff.c
	$(CC) -O2 -w -Ifastseek-off/fatfs -MMD -MP -c -o $@ $<

check_fastseek_off.o: check_fastseek_off.cpp fastseek-off/fatfs/ff.c
	$(CXX) $(PLATFORM_CXXFLAGS) -Ifastseek-off -I$(CHOST) -MMD -MP -c -o $@ $<

check_fastseek_off: check_fastseek_off.o fs_fastseek_circle.o fs_ff_off.o fs_ffunicode.o
	$(CXX) -o $@ $^

fastseek.img:
	@command -v mformat >/dev/null || { echo "mtools missing: brew install mtools" >&2; exit 1; }
	dd if=/dev/zero of=$@.tmp bs=1m count=0 seek=72 2>/dev/null
	mformat -i $@.tmp -F -c 2 -v FASTSEEK ::
	mv $@.tmp $@

# OkapiaBench's list of tests (tools/okapiabench/picks.c), which has no Toolbox
OKB_DIR = $(ROOT)/tools/okapiabench

okb_picks.o: $(OKB_DIR)/picks.c
	$(CC) -O2 -Wall -I$(OKB_DIR) -MMD -MP -c -o $@ $<

check_okb_picks.o: check_okb_picks.c
	$(CC) -O2 -Wall -I$(OKB_DIR) -MMD -MP -c -o $@ $<

check_okb_picks: check_okb_picks.o okb_picks.o
	$(CC) -o $@ $^

# Every page, the count being the flow's to decide: naming them here again is
# how the second page went stale the day a third appeared.
specimen.ppm: render_specimen render_chooser render_pages
	./render_specimen specimen.ppm 1
	./render_chooser chooser.ppm 1
	./render_pages page 1

view: render_specimen
	./render_specimen specimen-2x.ppm 2 0
	@command -v open >/dev/null && open specimen-2x.ppm || echo "wrote specimen-2x.ppm"

clean:
	$(MAKE) -C $(PPC_JIT_TEST) OUT=$(CURDIR)/ppc-jit-test clean
	rm -f *.o *.d render_specimen render_chooser render_pages render_website check_geometry check_screen \
	      check_chooser check_pages check_platform check_platform.tmp check_prefs_file check_inventory check_rom check_card check_install check_blit \
	      check_encoding check_addressing24 check_fpu check_fpu_core hfs_check check_hfs_check make_large_volume check_fastseek check_fastseek_off fastseek.img check_okb_picks \
	      specimen*.ppm chooser*.ppm var*.ppm
	rm -rf fastseek-off

.PHONY: all view check clean
