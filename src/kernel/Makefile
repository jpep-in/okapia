# Copyright (C) 2026  Jonathan Pepin
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Makefile — Okapia kernel: Circle + an emulator core + the platform layer.
#
include ../../external/circle-stdlib/Config.mk

# Which emulator this kernel carries.
#
# One engine per image, and that is not a matter of taste: the two cores define
# the same symbols — InitAll, ExitAll, EmulOp, PatchROM, Execute68k — so they
# cannot be linked together, and even the files they share compile differently
# under -DSHEEPSHAVER (docs/project/architecture.md). What changes with the engine is
# the upstream tree, the config.h that describes this target to it, the flags,
# the object directory, and the mangled names the linker is asked to wrap.
#
# sheepshaver names paths and nothing more for now: its core compiles for this
# target unchanged (scripts/check-engine.sh) but it has no platform layer yet,
# so there is nothing to link. Phase 20 fills that in.
ENGINE ?= basilisk

GEN     = ../../build/generated

# The build's version, YYMMDD-sha with "+" and a hash of the edits when the tree
# is not clean (scripts/gen-version.sh). Written whenever make reads this file,
# and only when it moved, so the two files that include it (hal_circle.cpp and
# okapia_menu.cpp) are rebuilt then and nothing else is.
$(shell ../../scripts/gen-version.sh $(GEN)/okapia_version.h)
# The platform layer that is the same on every host (src/common, the *_okapia
# files), and the Circle host's own (src/hosts/circle: the board, its devices,
# the firmware's Circle side). See docs/topics/desktop.md for the other host.
COMMON  = ../../src/common
OKAPIA  = ../../src/hosts/circle
CIRCLEH = $(CIRCLEHOME)

ifeq ($(ENGINE),basilisk)
  MACEMU         = ../../external/macemu/BasiliskII/src
  ENGINE_CONFIG  = $(COMMON)
  # The FPU. softfloat (the default) is the 68881 itself: its 80-bit extended
  # format, rounded at every operation in FPCR's mode and precision, its
  # exception flags, and the 68040 FPSP's algorithms for the transcendentals,
  # in 64-bit integer arithmetic only, so the same bits here as on any host
  # (patches/macemu/0013, 0014). ieee is the C99 core in AArch64's binary128
  # (patches/macemu/0008): more bits than a 68881 keeps, its rounding and
  # exceptions ignored; kept to compare against. okapia-clean when switching.
  # See docs/project/decisions.md.
  # M68K_NO_FAULT_PC: nothing here can raise the access error that reads
  # regs.fault_pc — no JIT, no SIGSEGV path into the core — so the interpreter
  # stops writing it twice per instruction (patches/macemu/0009).
  OKAPIA_FPU    ?= softfloat
  ifeq ($(OKAPIA_JIT),1)
    # The macemu-jit core has no softfloat core of its own.
    OKAPIA_FPU   = ieee
  endif
  ifeq ($(OKAPIA_FPU),softfloat)
    FPU_DEFINE   = -DFPU_SOFTFLOAT
  else ifeq ($(OKAPIA_FPU),ieee)
    FPU_DEFINE   = -DFPU_IEEE
  else
    $(error OKAPIA_FPU is softfloat or ieee)
  endif
  # 24-bit addressing for System 6 ("addressing24"): the core ignores the high
  # byte of every guest address, one AND per access (patches/macemu/0034).
  # OKAPIA_ADDR24=0 builds without it, to measure what it costs.
  OKAPIA_ADDR24 ?= 1
  ifeq ($(OKAPIA_ADDR24),1)
    ADDR24_DEFINE = -DDIRECT_ADDRESSING_24BIT
  endif
  ENGINE_DEFINES = -DDIRECT_ADDRESSING $(ADDR24_DEFINE) $(FPU_DEFINE) -DM68K_NO_FAULT_PC
  ENGINE_VPATH   =
  # The 68k core and where its generated tables are (scripts/gen-cpu.sh).
  UAE            = $(MACEMU)/uae_cpu_2021
  CPUGEN         = $(GEN)
  ifeq ($(OKAPIA_JIT_ARM64),1)
    # Experimental, off by default: the 68k to AArch64 translator that sits
    # beside the interpreter in uae_cpu_2021 (patches/macemu/0012), used when
    # the card says "jit true". The interpreter, its tables and its FPU are the
    # same as without it. Circle supplies the executable memory and the clock
    # (jit_arm64_circle.cpp). okapia-clean when switching either way.
    # See docs/topics/engine-68k.md.
    ifeq ($(OKAPIA_JIT),1)
      $(error OKAPIA_JIT_ARM64 and OKAPIA_JIT are two different JITs: choose one)
    endif
    ENGINE_DEFINES += -DJIT_ARM64 -DJIT_ARM64_OWN_MEMORY -DJIT_ARM64_OWN_POLL
    ifeq ($(OKAPIA_TRACE),1)
      # Each FPU instruction form the translator leaves to the interpreter, once.
      ENGINE_DEFINES += -DJIT_ARM64_REPORT_DECLINES
    endif
  endif
  ifeq ($(OKAPIA_JIT),1)
    # Experimental, off by default: the 68k core of rcarmo/macemu-jit and its
    # AArch64 JIT, in place of uae_cpu_2021. Only the core changes — Basilisk
    # itself, its ROM patches included, stays kanjitalk755's. The defines are
    # the ones that tree's configure.ac sets (:1761-1773, :1809); OPTIMIZED_FLAGS
    # is not optional, the backend reads regflags.nzcv. Generate first with
    # scripts/gen-cpu.sh jit, and okapia-clean when switching either way.
    # See docs/notes/research/jit-68k.md.
    UAE            = ../../external/macemu-jit/BasiliskII/src/uae_cpu_2026
    CPUGEN         = ../../build/generated-jit
    ENGINE_DEFINES += -DOKAPIA_JIT=1 -DUSE_JIT -DJIT -DCPU_aarch64 -DCPU_AARCH64 \
                      -DUNALIGNED_PROFITABLE -DAARCH64_ASSEMBLY -DOPTIMIZED_FLAGS
    # Stand-ins for <sys/mman.h> and <SDL2/SDL.h>, which that tree includes
    # unguarded and never uses once __linux__ is undefined.
    JIT_INCLUDES   = -I$(OKAPIA)/jit-compat -I$(UAE)/compiler
    # What that core expects its platform's headers to declare (jit_circle.h).
    ENGINE_DEFINES += -include $(OKAPIA)/jit_circle.h
    # OKAPIA_JIT_DIAG=1: the core's own counters (compiled blocks, trips through
    # the interpreter, checksums, flushes) printed every few seconds on the serial
    # port. Costs a little in every dispatch, so only for finding out where the
    # time goes.
    ifeq ($(OKAPIA_JIT_DIAG),1)
      ENGINE_DEFINES += -DOKAPIA_JIT_DIAG=1
    endif
    # OKAPIA_JIT_FPU=1: compile 68881 instructions too (preference jitfpu). Off in
    # macemu-jit on AArch64 ("not fully wired yet"); generate with the same
    # variable set (scripts/gen-cpu.sh jit).
    ifeq ($(OKAPIA_JIT_FPU),1)
      ENGINE_DEFINES += -DUSE_JIT_FPU
    endif
    # OKAPIA_JIT_CONSTJUMP=1: follow constant jumps (BRA, BSR, JMP) when tracing a
    # block. macemu-jit forces it off on AArch64 (compemu_prefs.cpp:63-75) after a
    # divergence in the ROM's A-trap path, unless B2_JIT_ENABLE_CONSTJUMP=1.
    ifeq ($(OKAPIA_JIT_CONSTJUMP),1)
      ENGINE_DEFINES += -DOKAPIA_JIT_CONSTJUMP=1
    endif
  endif
else ifeq ($(ENGINE),sheepshaver)
  MACEMU         = ../../external/macemu/SheepShaver/src
  # Its own config.h, ahead of Basilisk's on the include path: upstream includes
  # the file by that plain name from both trees.
  ENGINE_CONFIG  = $(COMMON)/sheepshaver
  # Direct addressing comes from NATMEM_OFFSET in that config.h, and there is no
  # UAE FPU on this side — the PowerPC brings its own. HAVE_CONFIG_H is
  # autoconf's own convention, and vm_alloc.cpp is the one file that reads the
  # config through it rather than through sysdeps.h.
  # PPC_CHECK_TICKS: interpreted instructions between two calls to
  # powerpc_check_ticks() (patches/macemu/0004). It is the only moment this
  # engine has in which it may touch the card, so it is not optional here.
  # 50000 is the figure the WebAssembly port settled on for the same
  # interpreter; sheepshaver/cpu_ticks_okapia.cpp logs the rate it actually
  # produces on this board, which is what should decide it.
  ENGINE_DEFINES = -DHAVE_CONFIG_H -DSHEEPSHAVER -DPPC_CHECK_TICKS=50000
  ENGINE_VPATH   = $(COMMON)/sheepshaver:
  ifeq ($(OKAPIA_JIT_PPC),1)
    # Experimental, off by default: the PowerPC to AArch64 translator beside
    # kpx's interpreter (patches/macemu/0027), used when the card says
    # "jitppc true". Circle supplies the executable memory, the arena it shares
    # with the 68k translator (jit_ppc_circle.cpp); the clock's poll is both
    # hosts' (sheepshaver/cpu_ticks_okapia.cpp). Combines with
    # OKAPIA_JIT_ARM64=1 in one image, one translator per engine.
    # OKAPIA_JIT_PPC_ENV="PPC_JIT_IRQ=100 ..." hands the translator's switches
    # and test modes over, which a hosted build reads from the environment.
    # okapia-clean when switching any of them. See docs/topics/engine-powerpc.md.
    ENGINE_DEFINES += -DPPC_ENABLE_JIT_ARM64=1 -DJIT_PPC_OWN_MEMORY -DJIT_PPC_OWN_POLL
    ENGINE_VPATH   := $(ENGINE_VPATH)$(MACEMU)/kpx_cpu/src/cpu/jit_arm64:
    ifneq ($(OKAPIA_JIT_PPC_ENV),)
      ENGINE_DEFINES += -DJIT_PPC_ENV='"$(OKAPIA_JIT_PPC_ENV)"'
    endif
    # OKAPIA_PPC_DIAGNOSTICS=1: kpx's diagnostics compiled in (diagnostics.h),
    # read from OKAPIA_DIAG_* variables handed over by OKAPIA_JIT_PPC_ENV, as the
    # desktop's OKAPIA_DIAGNOSTICS=1 reads them from its environment: the cold
    # accesses by megabyte (OKAPIA_DIAG_JIT_COLDHIST=1 PPC_JIT_STATS=n), on stderr
    # (diag_clock_circle.h: the clock_gettime they stamp lines with).
    ifeq ($(OKAPIA_PPC_DIAGNOSTICS),1)
      ENGINE_DEFINES += -DPPC_DIAGNOSTICS=1 -include $(OKAPIA)/diag_clock_circle.h
    endif
    # The translator run once before the Macintosh, PASS or FAIL in the log:
    # fresh emission, a marked block, re-emission in place (jit_ppc_circle.cpp).
    # In the trace build, or alone with OKAPIA_JIT_PPC_SELFTEST=1.
    ifneq ($(filter 1,$(OKAPIA_TRACE) $(OKAPIA_JIT_PPC_SELFTEST)),)
      ENGINE_DEFINES += -DJIT_PPC_SELFTEST=1
    endif
  endif
  UAE            = $(MACEMU)/uae_cpu_2021
  CPUGEN         = $(GEN)
else
  $(error ENGINE must be basilisk or sheepshaver, not "$(ENGINE)")
endif

# One directory per engine. Objects carry the engine's flags and its config.h,
# so a directory shared between the two would link a kernel built half one way
# and half the other — and succeed.
OBJ = emu-$(ENGINE)


# bincue.cpp needs SDL and is an upstream option, off by default.
CORE_SRCS   = $(filter-out $(MACEMU)/bincue.cpp,$(wildcard $(MACEMU)/*.cpp))

ifeq ($(ENGINE),basilisk)
# Named, not globbed: uae_cpu_2026 has a compemu_prefs.cpp that another file
# includes.
CPU_SRCS    = $(UAE)/basilisk_glue.cpp $(UAE)/memory.cpp $(UAE)/newcpu.cpp \
              $(UAE)/readcpu.cpp $(UAE)/fpu/fpu_$(OKAPIA_FPU).cpp \
              $(MACEMU)/CrossPlatform/video_blit.cpp
GEN_SRCS    = $(CPUGEN)/cpudefs.cpp $(CPUGEN)/cpustbl.cpp $(CPUGEN)/cpufunctbl.cpp
ifeq ($(OKAPIA_JIT_ARM64),1)
CPU_SRCS   += $(UAE)/jit_arm64/jit_arm64.cpp
endif
ifeq ($(OKAPIA_JIT),1)
# compemu_support.cpp includes the emitter, the midfuncs and the ARM support
# file; compstbl.cpp is the table of the generated compile handlers.
CPU_SRCS   += $(UAE)/compiler/compemu_support.cpp
ifeq ($(OKAPIA_JIT_FPU),1)
CPU_SRCS   += $(UAE)/compiler/compemu_fpp.cpp
endif
GEN_SRCS   += $(CPUGEN)/compstbl.cpp
endif
else
# The interpreted list, exactly as configure.ac:1580-1587 and :1705 build it
# when the host has no JIT backend — which AArch64 has not.
KPX         = $(MACEMU)/kpx_cpu
CPU_SRCS    = $(KPX)/src/mathlib/ieeefp.cpp $(KPX)/src/mathlib/mathlib.cpp \
              $(KPX)/src/cpu/ppc/ppc-cpu.cpp $(KPX)/src/cpu/ppc/ppc-decode.cpp \
              $(KPX)/src/cpu/ppc/ppc-execute.cpp $(KPX)/src/cpu/ppc/ppc-translate.cpp \
              $(KPX)/src/utils/utils-cpuinfo.cpp $(KPX)/sheepshaver_glue.cpp \
              $(MACEMU)/CrossPlatform/vm_alloc.cpp
ifeq ($(OKAPIA_JIT_PPC),1)
CPU_SRCS   += $(KPX)/src/cpu/jit_arm64/ppc-jit-arm64.cpp
endif
GEN_SRCS    =
endif
# audio_dummy.cpp, ether_dummy.cpp, prefs_dummy.cpp and user_strings_dummy.cpp
# are replaced by src/common/*_okapia.cpp; the others stay. prefs_dummy looks for its file
# relative to a current directory the kernel never sets, so it never found one
# on the card, user_strings_dummy's platform table is empty — which is what
# names the shared volume — and xpram_dummy names its file relatively, so where
# the Mac's PRAM landed was an accident.
DUMMY_SRCS  = $(filter-out $(MACEMU)/dummy/audio_dummy.cpp \
                           $(MACEMU)/dummy/ether_dummy.cpp \
                           $(MACEMU)/dummy/prefs_dummy.cpp \
                           $(MACEMU)/dummy/user_strings_dummy.cpp \
                           $(MACEMU)/dummy/xpram_dummy.cpp,\
                           $(wildcard $(MACEMU)/dummy/*.cpp))
COMPAT_SRCS = $(wildcard $(OKAPIA)/compat/*.cpp)
# The trace wrappers reference __real_* symbols the linker only creates when the
# matching --wrap is passed, so they come in and out together with the LDFLAGS
# block below.
TRACE_SRCS  = $(OKAPIA)/trace_disk_circle.cpp $(OKAPIA)/exception_trace.cpp \
              $(OKAPIA)/trace_traps_circle.cpp $(OKAPIA)/trace_fpu_circle.cpp
ifeq ($(ENGINE),basilisk)
# guest_clock.cpp by name: the glob misses it, and timer, tick and input read it.
PLATFORM_SRCS = $(filter-out $(SHARED_SRCS),$(wildcard $(COMMON)/*_okapia.cpp)) \
                $(COMMON)/guest_clock.cpp \
                $(OKAPIA)/jit_circle.cpp $(OKAPIA)/jit_arm64_circle.cpp
ifeq ($(OKAPIA_TRACE),1)
PLATFORM_SRCS += $(TRACE_SRCS)
endif
else
# Only what this engine actually has. The shared platform files are the ones
# whose upstream header is a symbolic link between the two trees — prefs, xpram,
# timer, adb — and the rest is under sheepshaver/. Globbing src/common would
# drag in the other engine's video and main.
PLATFORM_SRCS = $(COMMON)/compositor_okapia.cpp $(COMMON)/video_shared_okapia.cpp \
                $(COMMON)/video_sizes_okapia.cpp \
                $(COMMON)/prefs_okapia.cpp $(COMMON)/xpram_okapia.cpp \
                $(COMMON)/timer_okapia.cpp $(COMMON)/tick_okapia.cpp $(COMMON)/guest_clock.cpp \
                $(COMMON)/input_okapia.cpp $(COMMON)/audio_okapia.cpp \
                $(COMMON)/user_strings_okapia.cpp $(COMMON)/extfs_sync_okapia.cpp \
                $(COMMON)/hfs_volume_okapia.cpp $(COMMON)/card_okapia.cpp \
                $(COMMON)/mac_encoding_okapia.cpp $(COMMON)/ether_okapia.cpp \
                $(MACEMU)/CrossPlatform/video_blit.cpp \
                $(wildcard $(COMMON)/sheepshaver/*.cpp) \
                $(OKAPIA)/jit_ppc_circle.cpp $(OKAPIA)/memmove_circle.cpp
endif
# Upstream Unix files reused unchanged.
REUSED_SRCS = $(MACEMU)/Unix/extfs_unix.cpp $(MACEMU)/Unix/sys_unix.cpp

# The boot firmware: portable drawing code plus the two files that know about
# Circle — the window itself, and the bridge from USB reports to events. Its
# font and icon sources are generated from assets/, like the key table.
FIRMWARE      = ../../src/firmware
FIRMWARE_SRCS = $(wildcard $(FIRMWARE)/*.cpp) \
                $(COMMON)/okapia_menu.cpp $(COMMON)/okapia_rom.cpp $(COMMON)/okapia_card_check.cpp \
                $(OKAPIA)/firmware/okapia_host_circle.cpp \
                $(OKAPIA)/firmware/okapia_input.cpp \
                $(OKAPIA)/firmware/okapia_output.cpp

# What must exist exactly once in the image, whichever engine is running.
#
# The image carries both emulators and the build renames one of them wholesale,
# so anything duplicated would be duplicated *state* as well: a second board
# would re-register a periodic timer handler and re-claim the mouse, and Circle
# gives back neither (docs/project/architecture.md); a second firmware would keep its own idea of
# what the chooser answered; a second frame buffer claim leaks 4.8 MB a round.
# So the board, the entry point and the whole firmware are compiled once, into
# a directory that is not per-engine, and both halves bind to that one copy.
#
# Everything else is duplicated on purpose. It costs image size and no
# correctness: each engine's platform layer talks only to its own core.
#
# board_sound_circle.cpp is the board's sound, chime and power-off. They are
# shared for the same reason as the rest — one sound device for both engines —
# but they are not in hal_circle.cpp, because the theme specimen kernel links
# that file and has neither the emulator's preferences nor the firmware's
# frame buffer claim (src/hosts/circle/firmware/Makefile).
#
# board_net_circle.cpp is the network interface, for the same reason: one
# device for both engines, and for Wi-Fi one scheduler and one supplicant
# (wlan_circle.cpp). net_config_okapia.cpp is the pure part of it.
#
# clock_circle.cpp is the board's clock, one for both engines, and
# net_clock.cpp the pure half of its question to the network.
#
# fastseek_circle.cpp gives the card's large files FatFs's link map, from the
# final link's f_open wrapper (wlan_circle.cpp): one pool for both engines.
SHARED_SRCS = $(OKAPIA)/hal_circle.cpp $(OKAPIA)/board_sound_circle.cpp \
              $(OKAPIA)/board_net_circle.cpp $(OKAPIA)/wlan_circle.cpp \
              $(OKAPIA)/fastseek_circle.cpp \
              $(COMMON)/net_config_okapia.cpp \
              $(OKAPIA)/clock_circle.cpp $(OKAPIA)/net_clock.cpp \
              $(OKAPIA)/net_bench_circle.cpp $(OKAPIA)/execmem_circle.cpp \
              $(OKAPIA)/profile_circle.cpp $(OKAPIA)/rig_circle.cpp \
              $(OKAPIA)/mac_ram_circle.cpp $(COMMON)/rom_chime.cpp \
              okapia_boot.cpp $(FIRMWARE_SRCS)
SHARED_OBJ  = obj-shared
SHARED_OBJS = $(addprefix $(SHARED_OBJ)/,$(notdir $(SHARED_SRCS:.cpp=.o))) \
              $(SHARED_OBJ)/okapia_font_data.o $(SHARED_OBJ)/okapia_icons_data.o \
              $(SHARED_OBJ)/okapia_strings_data.o $(SHARED_OBJ)/wlan_hostap.o

# wlan_hostap.c reads struct wpa_supplicant, whose layout depends on the
# switches the library was built with: these are Makefile.circle's, and must
# stay so (addon/wlan/hostap/wpa_supplicant/Makefile.circle).
WLAN_HOSTAP       = $(CIRCLEHOME)/addon/wlan/hostap
WLAN_HOSTAP_FLAGS = -I $(WLAN_HOSTAP) -I $(WLAN_HOSTAP)/src -I $(WLAN_HOSTAP)/src/common \
                    -I $(WLAN_HOSTAP)/src/crypto -I $(WLAN_HOSTAP)/src/rsn_supp \
                    -I $(WLAN_HOSTAP)/src/utils -I $(WLAN_HOSTAP)/wpa_supplicant \
                    -DCONFIG_DRIVER_CIRCLE -DCONFIG_CRYPTO_INTERNAL -DCONFIG_BACKEND_FILE \
                    -DCONFIG_NO_CONFIG_WRITE -DCONFIG_NO_RANDOM_POOL -DCONFIG_NO_ROBUST_AV \
                    -DCONFIG_NO_WMM_AC -DIEEE8021X_EAPOL
FONTDIR       = ../../assets/fonts
ICONDIR       = ../../assets/icons
# The faces: TeX Gyre Heros, regular and bold (scripts/fetch-fonts.sh), carried
# whole as bytes and rasterised at run time (src/firmware/okapia_font_vector.cpp).
OTF           = $(FONTDIR)/texgyreheros-regular.otf $(FONTDIR)/texgyreheros-bold.otf

# libhfs (Robert Leslie, GPLv2-or-later) reads and repairs HFS volumes. It is
# what lets Okapia scavenge a volume left dirty by an interrupted session.
# Its C files include no system headers
# of their own — everything is behind os_open/os_read/... in os.h — so os.c
# compiles unchanged against newlib.
HFS         = ../../external/hfsutils/libhfs
# Less memcmp.c, a stand-in for the Unixes of 1996 that had none. Linked in, its
# object beat libc.a to the symbol and gave the whole image — both engines, the
# compositor's tile comparison first — a memcmp that compares one byte per
# iteration, where newlib's compares sixteen.
HFS_SRCS    = $(filter-out $(HFS)/memcmp.c,$(wildcard $(HFS)/*.c))

EMU_SRCS = $(CORE_SRCS) $(CPU_SRCS) $(GEN_SRCS) $(DUMMY_SRCS) \
           $(COMPAT_SRCS) $(PLATFORM_SRCS) $(REUSED_SRCS)

HFS_OBJS = $(addprefix $(OBJ)/hfs_,$(notdir $(HFS_SRCS:.c=.o)))

# The 68K softfloat under fpu_softfloat.cpp: plain C, its own directory
# (patches/macemu/0013). Prefixed, as libhfs is, so that no name of it can
# meet another of the same in VPATH.
ifeq ($(ENGINE)$(OKAPIA_FPU),basilisksoftfloat)
SOFTFLOAT      = $(UAE)/fpu/softfloat
SOFTFLOAT_OBJS = $(addprefix $(OBJ)/sf_,softfloat.o softfloat_fpsp.o softfloat_decimal.o)
endif

CPUEMU_OBJS = $(if $(GEN_SRCS),$(addprefix $(OBJ)/cpuemu,$(addsuffix .o,1 2 3 4 5 6 7 8)))
ifeq ($(ENGINE)$(OKAPIA_JIT),basilisk1)
# What the JIT adds: the interpreter's handlers once more without flags, which
# it calls for what it does not compile, and its own generated handlers.
CPUEMU_NF_OBJS = $(addprefix $(OBJ)/cpuemu,$(addsuffix _nf.o,1 2 3 4 5 6 7 8))
COMPEMU_OBJS   = $(addprefix $(OBJ)/compemu,$(addsuffix .o,1 2 3 4 5 6 7 8))
JIT_OBJS       = $(CPUEMU_NF_OBJS) $(COMPEMU_OBJS) $(OBJ)/cpustbl_nf.o
endif

EMU_OBJS = $(addprefix $(OBJ)/,$(notdir $(EMU_SRCS:.cpp=.o))) $(CPUEMU_OBJS) $(JIT_OBJS)

# Our entry point is okapia_main*.cpp, not main.cpp: VPATH also finds the core's
# main.cpp, and identical names silently resolve to the wrong file.
ifeq ($(ENGINE),basilisk)
OBJS = $(OBJ)/okapia_main.o $(OBJ)/kernel.o $(EMU_OBJS) $(HFS_OBJS) $(SOFTFLOAT_OBJS)
else
OBJS = $(OBJ)/okapia_main_ppc.o $(OBJ)/kernel_ppc.o $(EMU_OBJS) $(HFS_OBJS)
endif

# The prefix every symbol of the PowerPC half is given, so that the two cores
# can share an image. Used by the merge rule and by the --wrap flags below.
RENAME_PREFIX = ppc__

# -O2, and -O3 has been tried and reverted. Twice worth reading before trying
# it again, because it looks free and is not:
#
#   Speed. Under QEMU, System 7.1 to the Finder: -O2 reaches idle in 11946 and
#   12017 ms at 2988, 2745, 2970 k opcodes/s; -O3 reaches idle in 11933 and
#   12024 — the same — at 2739, 2667, 2905, so two to eight per cent *slower*,
#   twice in a row at every checkpoint, for 175 KB more image. That verdict is
#   QEMU's and QEMU is the wrong instrument for it, so it settles nothing.
#
#   Correctness. This one does settle it. -O3 vectorises GfxBlit()'s copy
#   (okapia_gfx.cpp:113) into wide NEON accesses at whatever offset the damage
#   rectangle starts at, and the destination is the output frame buffer, which
#   Circle maps as **Device** memory — translationtable64.cpp:145 gives
#   ATTRINDX_DEVICE to everything at or above the ARM's share of RAM, and the
#   GPU's frame buffer is exactly there. Device memory requires every access to
#   be naturally aligned, so the first unaligned vector store is an alignment
#   fault. Measured: the boot menu draws and the board is dead about a second
#   later, EC 0x25, DFSC 0x21, on a write to 0x3C3xxxxx.
#
# So -O3 is not merely unprofitable here, it is unsafe, and it would stay unsafe
# until every path that writes the frame buffer is proved alignment-safe.
OPTIMIZE ?= -O2

include $(CIRCLEHOME)/Rules.mk

# Rules.mk declares "all" first; ours is the merged image.
.DEFAULT_GOAL := okapia

# Circle reserves KERNEL_MAX_SIZE bytes from 0x80000 for the image and its
# .bss, then places the stacks (memorymap64.h:47-49). It is a layout constant,
# not a budget: scripts/build-libs.sh sets it, circle-stdlib's configure writes
# it into Circle's Config.mk, and it reaches us in DEFINE (Circle's own default,
# sysconfig.h:38, otherwise). Circle checks _end against it only at run time,
# with a halt before any log exists (sysinit.cpp:341); the merge checks it here.
KERNEL_START   := 0x80000
KERNEL_RESERVE := $(or $(patsubst -DKERNEL_MAX_SIZE=%,%,$(filter -DKERNEL_MAX_SIZE=%,$(DEFINE))),0x200000)

# No RTC on a Pi and no NTP yet, so the clock starts at zero. Stamping 1904
# dates into a volume makes its MDB inconsistent; the build time is a
# plausible floor until phase 10 provides a real source.
OKAPIA_BUILD_TIME := $(shell date +%s)
# The network bench (src/hosts/circle/net_bench_circle.cpp), a tool for measuring and
# not a feature: compiled in only with OKAPIA_NETBENCH=1, so that a `netbench`
# line left on a card costs a normal kernel nothing. Like OKAPIA_TRACE, toggling
# it needs okapia-clean.
OKAPIA_NETBENCH ?= 0
# The sampling profiler (src/hosts/circle/profile_circle.cpp), the same kind of
# tool: OKAPIA_PROFILE=<samples per second>, 997 for instance, a Pi 4 only.
# okapia-clean to toggle it.
OKAPIA_PROFILE ?= 0
# With it, OKAPIA_PROFILE_IO=<entries>: each report also lists the reads and
# writes of the disk images, where and for which guest application, up to
# <entries> of them (4096 for instance, 48 bytes each).
OKAPIA_PROFILE_IO ?= 0
EMU_DEFINES = $(ENGINE_DEFINES) -D_GNU_SOURCE -DOKAPIA_BUILD_TIME=$(OKAPIA_BUILD_TIME) \
              -DOKAPIA_NETBENCH=$(OKAPIA_NETBENCH) -DOKAPIA_PROFILE=$(OKAPIA_PROFILE) \
              -DOKAPIA_PROFILE_IO=$(OKAPIA_PROFILE_IO)
# The engine's own config.h comes first, which is the whole reason it lives in
# a directory of its own.
# CPUGEN ahead of GEN: both hold a cputbl.h when the JIT core is built.
EMU_INCLUDES = -I$(ENGINE_CONFIG) -I$(COMMON) -I$(OKAPIA) -I$(OKAPIA)/compat $(JIT_INCLUDES) \
               -I$(CPUGEN) -I$(GEN) -I$(HFS) \
               -I$(FIRMWARE) -I$(OKAPIA)/firmware -I../../external/stb \
               -I$(MACEMU)/include -I$(UAE) -I$(MACEMU)/Unix \
               -I$(MACEMU)/CrossPlatform -I$(MACEMU)/kpx_cpu/include -I$(MACEMU)/kpx_cpu/src

INCLUDE := $(EMU_INCLUDES) $(CIRCLE_STDLIB_INCLUDES) $(INCLUDE)

# kernel.cpp includes the core's headers, and cpu_emulation.h takes a different
# path without DIRECT_ADDRESSING — so these apply to the kernel too, not just to
# the emulator objects.
DEFINE += $(EMU_DEFINES)
# Circle's sound classes live in their own library, which circle-stdlib does
# not put in the default link line. It depends on libcircle, so it comes first.
#
# The on-board Wi-Fi and its WPA supplicant live in addon/wlan, which
# circle-stdlib builds and does not link either. Their l2_packet member is
# never pulled: wlan_circle.cpp defines every symbol it would provide.
WLAN := $(CIRCLEHOME)/addon/wlan
LIBS := $(CIRCLEHOME)/lib/sound/libsound.a \
        $(WLAN)/hostap/wpa_supplicant/libwpa_supplicant.a $(WLAN)/libwlan.a \
        $(CIRCLE_STDLIB_LIBS)

# Wraps on the final link, for calls from the libraries rather than from an
# engine. f_open, f_gets, f_close: Circle's wpa_supplicant reads its
# configuration through FatFs itself, and gets it from memory instead of from
# a file written on the card (wlan_circle.cpp); every other file goes through
# untouched.
# wpa_supplicant_add_iface: the supplicant's interface is kept static in
# Circle's main_okapia.c, so wlan_hostap.c takes the pointer as it is made.
FINAL_WRAPS = --wrap=f_open --wrap=f_gets --wrap=f_close --wrap=wpa_supplicant_add_iface
# f_unlink and f_truncate, which free clusters: the link maps fastseek_circle.cpp
# keeps between two opens of a file are forgotten first.
FINAL_WRAPS += --wrap=f_unlink --wrap=f_truncate
# fopen, with the profiler only: the PowerPC translator's perf map is opened by
# name, and profile_circle.cpp answers that name with a stream in memory.
# disk_read and disk_write, FatFs's way to the card, and f_read, f_write and
# f_lseek: the profiler counts what each report spent waiting for the card, per
# file, and how much of it was the FAT chain a seek follows.
ifneq ($(OKAPIA_PROFILE),0)
FINAL_WRAPS += --wrap=fopen --wrap=disk_read --wrap=disk_write --wrap=f_read --wrap=f_write --wrap=f_lseek
endif

# Two upstream hooks that are part of the product, not diagnostics, so they are
# always on. Mangled names: extfs_write(int, void*, size_t) for the shared
# folder's flush policy (extfs_sync_okapia.cpp), and EmulOp(uint16,
# M68kRegisters*) to hear the Mac write its PRAM and restart itself
# (emul_op_hook_okapia.cpp).
# They go on each engine's **partial** link, not on the final one, and that is
# not a detail: `ld -r` resolves every reference inside the set it is given, so
# by the time the final link runs there is nothing left to redirect. The docs
# already said only calls crossing a translation unit are wrapped — collapsing
# 76 of them into one object makes that nearly none. The hooks linked, exported
# their symbols, and were never called: the Macintosh's restart and shutdown
# went unheard, so a restart from the Finder became a hard reset with no boot
# menu, and Shut Down never closed the disk image.
# The three Open Transport entry points of SheepShaver's DLPI module say in
# the log what Open Transport did with the driver; they exist on the PowerPC
# side only, and a wrap of a symbol an engine lacks does nothing
# (ether_okapia.cpp).
# The two file-name converters are replaced outright rather than patched into
# external/: extfs_unix.cpp's are identity functions, right on a UTF-8 desktop
# and wrong between a FAT card and a Macintosh (mac_encoding_okapia.cpp).
ENGINE_WRAPS = --wrap=_Z11extfs_writeiPvm --wrap=_Z6EmulOptP13M68kRegisters \
               --wrap=_Z25host_encoding_to_macromanPKc \
               --wrap=_Z25macroman_to_host_encodingPKc \
               --wrap=_Z16InitStreamModulePv --wrap=_Z21TerminateStreamModulev \
               --wrap=_Z10ether_openP5queuePviiS1_

# The PowerPC half's memmove: Circle's copies byte by byte at any alignment
# QuickDraw's rows have, and NQD_bitblt calls it once per row. Its callers move
# ordinary memory only, which the wide unaligned copy needs; the rest of the
# kernel keeps Circle's (memmove_circle.cpp, okapia_memmove.h).
ENGINEPPC_WRAPS = --wrap=memmove

# Diagnostics, off by default: build with OKAPIA_TRACE=1 to hook upstream
# functions at link time rather than patching external/ (docs/contributing/build.md). Circle
# invokes ld directly, so these are bare --wrap, not -Wl,--wrap. The symbols are
# Sys_read(void*, void*, loff_t, size_t) and Exception(int, uaecptr), mangled.
# They are the 68k engine's alone: its trace sources define the wrappers
# (TRACE_SRCS), and a --wrap on the PowerPC partial link, which defines none,
# would bind that half's Sys_read and Sys_write to the 68k's wrapper and the
# 68k's copy of sys_unix.cpp. The merge refuses such a link (check-wraps.sh).
ENGINE68K_WRAPS = --wrap=_Z12ShutDownTraptjj
ifeq ($(OKAPIA_TRACE),1)
ENGINE68K_WRAPS += --wrap=_Z8Sys_readPvS_lm --wrap=_Z9Sys_writePvS_lm --wrap=_Z9Exceptionij \
                --wrap=_Z9op_illg_1j --wrap=_Z16fpuop_arithmeticjj \
                --wrap=_Z9fpuop_bccjjj --wrap=_Z10fpuop_dbccjj --wrap=_Z9fpuop_sccjj
# One compare per guest memory access, naming the guest address of a stray one
# before the host fault it causes (patches/macemu/0007). Far too hot to leave on.
ENGINE_DEFINES += -DDIRECT_ADDRESSING_GUARD=1
# The FPU checked before the Macintosh starts, as far as it is decidable
# without a guest: for the softfloat core, the known answers and the digest
# tests/host/check_fpu pins (src/common/fpu_selftest.h); for the binary128 core,
# the extended round trip that fails when the register is too narrow
# (patches/macemu/0008).
ENGINE_DEFINES += -DFPU_SELFTEST=1
# One system beep at the first idle, on a card whose preferences turn sound on:
# the Sound Manager waits for its sound to finish, so a pull that never happens
# is a "returned" line that never comes (audio_okapia.cpp).
ENGINE_DEFINES += -DSOUND_SELFTEST=1
# An AARP request put in the network's receive ring once EtherTalk has its
# address, and the Mac's answer watched for: the receive path proved under a
# QEMU whose USB network never delivers a frame (ether_okapia.cpp).
ENGINE_DEFINES += -DNET_SELFTEST=1
# One page of heap made executable and run, then re-emitted and run again: the
# prerequisite of a JIT, proved under QEMU (execmem_circle.cpp).
ENGINE_DEFINES += -DEXECMEM_SELFTEST=1
endif
# Toggling OKAPIA_TRACE does not invalidate kernel8.img on its own:
# rm kernel8.img kernel8.elf first, or you will run the previous kernel.

# The core throws C++ exceptions for 68k faults; Circle builds with
# -fno-exceptions, and later flags win.
EMU_FLAGS = $(EMU_DEFINES) -fexceptions -Wno-narrowing -Wno-write-strings

# The engine's own directory goes on the path only for that engine, and ahead
# of the shared one. Both halves matter: sheepshaver/main_okapia.cpp has the
# same name as the other engine's on purpose — it is the same role — and VPATH
# resolves a name to the first directory that has it. Ahead, and a SheepShaver
# kernel would compile Basilisk's platform; unconditionally, and the Basilisk
# kernel compiles SheepShaver's. Both were seen, in that order.
# The engine's own directory first: main, video and cpu_ticks exist under the
# same names in src/common and src/common/sheepshaver.
VPATH = $(FIRMWARE):$(ENGINE_VPATH)$(COMMON):$(OKAPIA)/firmware:$(OKAPIA):$(OKAPIA)/compat:$(MACEMU)/Unix:$(MACEMU):$(UAE):$(UAE)/fpu:$(UAE)/compiler:$(UAE)/jit_arm64:$(MACEMU)/CrossPlatform:$(MACEMU)/dummy:$(MACEMU)/kpx_cpu:$(MACEMU)/kpx_cpu/src/mathlib:$(MACEMU)/kpx_cpu/src/cpu/ppc:$(MACEMU)/kpx_cpu/src/utils:$(CPUGEN):$(GEN)

# The USB HID -> ADB key table, derived from Basilisk's own keycodes file rather
# than typed out: SDL2 scancodes are HID usage IDs, so its "sdl cocoa" section
# already is the table. Regenerated whenever that file or the generator changes.
KEYCODES_H = $(GEN)/keycodes_default.h
$(KEYCODES_H): $(MACEMU)/Unix/keycodes ../../scripts/gen-keycodes.py
	@mkdir -p $(GEN)
	@../../scripts/gen-keycodes.py $< $@

$(OBJ)/input_okapia.o: $(KEYCODES_H)

# MacRoman, derived from Python's own mac_roman codec — which carries Apple's
# ROMAN.TXT — rather than transcribed. See gen-macroman.py.
MACROMAN_H = $(GEN)/macroman_table.h
$(MACROMAN_H): ../../scripts/gen-macroman.py
	@mkdir -p $(GEN)
	@../../scripts/gen-macroman.py $@

$(OBJ)/mac_encoding_okapia.o: $(MACROMAN_H)

# The faces and the system-folder icons, converted at build time from assets/.
# Explicit rules rather than the pattern above: a pattern cannot match a file
# that does not exist yet, and on a fresh clone these do not.
FONT_SRC = $(GEN)/okapia_font_data.cpp
ICON_SRC = $(GEN)/okapia_icons_data.cpp

$(FONT_SRC): ../../scripts/gen-blob.py $(OTF)
	@mkdir -p $(GEN)
	@../../scripts/gen-blob.py $@ OkapiaOutlineRegular $(word 1,$(OTF)) OkapiaOutlineBold $(word 2,$(OTF))

$(ICON_SRC): ../../scripts/gen-icons.py $(ICONDIR)/system-icons.c \
             $(ICONDIR)/cdrom-icon.c
	@mkdir -p $(GEN)
	@../../scripts/gen-icons.py $@ $(ICONDIR)/system-icons.c $(ICONDIR)/cdrom-icon.c

# The interface's text, typed once in a file anyone can diff. The identifiers
# come out of the same rows, so a key renamed there stops the build here.
# One run writes both files (&:), and every object waits for the identifiers
# (order-only, in the two pattern rules below): on a fresh tree nothing has a
# .d file yet to say that kernel.cpp includes okapia_strings_ids.h, and the
# first compile that reached it failed.
STR_SRC = $(GEN)/okapia_strings_data.cpp
STR_IDS = $(GEN)/okapia_strings_ids.h
$(STR_SRC) $(STR_IDS) &: ../../scripts/gen-strings.py ../../assets/strings.tsv
	@mkdir -p $(GEN)
	@../../scripts/gen-strings.py $(STR_SRC) $(STR_IDS) ../../assets/strings.tsv

$(OBJ)/okapia_font_data.o: $(FONT_SRC) | $(OBJ)
	@printf '  CPP   generated/%s\n' "$(notdir $<)"
	@$(CPP) $(CPPFLAGS) $(EMU_FLAGS) -MMD -MP -c -o $@ $<

$(OBJ)/okapia_icons_data.o: $(ICON_SRC) | $(OBJ)
	@printf '  CPP   generated/%s\n' "$(notdir $<)"
	@$(CPP) $(CPPFLAGS) $(EMU_FLAGS) -MMD -MP -c -o $@ $<

$(OBJ)/okapia_strings_data.o: $(STR_SRC) $(STR_IDS) | $(OBJ)
	@printf '  CPP   generated/%s\n' "$(notdir $<)"
	@$(CPP) $(CPPFLAGS) $(EMU_FLAGS) -MMD -MP -c -o $@ $<

$(OBJ):
	@mkdir -p $(OBJ)

# libhfs is plain C. It wants its own include path and none of the C++ flags.
$(OBJ)/hfs_%.o: $(HFS)/%.c | $(OBJ)
	@printf '  CC    libhfs/%s\n' "$(notdir $<)"
	@$(CC) $(CFLAGS) -I$(HFS) -MMD -MP -Wno-unused-result -c -o $@ $<

ifneq ($(SOFTFLOAT_OBJS),)
$(OBJ)/sf_%.o: $(SOFTFLOAT)/%.c | $(OBJ)
	@printf '  CC    softfloat/%s\n' "$(notdir $<)"
	@$(CC) $(CFLAGS) -MMD -MP -c -o $@ $<
endif

$(OBJ)/%.o: %.cpp | $(OBJ) $(STR_IDS)
	@printf '  CC    %s\n' "$(notdir $<)"
	@$(CPP) $(CPPFLAGS) $(EMU_FLAGS) -MMD -MP -c -o $@ $<

# Static pattern rules: an implicit "compemu%.o" would also claim
# compemu_support.o, and "cpuemu%.o" the _nf objects.
$(CPUEMU_OBJS): $(OBJ)/cpuemu%.o: $(CPUGEN)/cpuemu.cpp | $(OBJ)
	@printf '  CC    cpuemu part %s\n' "$*"
	@$(CPP) $(CPPFLAGS) $(EMU_FLAGS) -DPART_$* -MMD -MP -c -o $@ $<

# kpx's handler table is generated from its decoder (scripts/gen-ppc-exec.sh)
# and made again when the decoder changes: a form whose handler changed has no
# instantiation in an old table, and the link fails on it. Outside any
# conditional: it was once inside the 68k JIT's block below, so only a build
# with OKAPIA_JIT_ARM64=1 ever remade it.
$(GEN)/ppc-execute-impl.cpp: $(KPX)/src/cpu/ppc/ppc-decode.cpp $(KPX)/src/cpu/ppc/genexec.pl
	@../../scripts/gen-ppc-exec.sh
$(OBJ)/ppc-execute.o: $(GEN)/ppc-execute-impl.cpp

ifneq ($(JIT_OBJS),)
$(CPUEMU_NF_OBJS): $(OBJ)/cpuemu%_nf.o: $(CPUGEN)/cpuemu.cpp | $(OBJ)
	@printf '  CC    cpuemu part %s, no flags\n' "$*"
	@$(CPP) $(CPPFLAGS) $(EMU_FLAGS) -DPART_$* -DNOFLAGS -MMD -MP -c -o $@ $<

$(COMPEMU_OBJS): $(OBJ)/compemu%.o: $(CPUGEN)/compemu.cpp | $(OBJ)
	@printf '  CC    compemu part %s\n' "$*"
	@$(CPP) $(CPPFLAGS) $(EMU_FLAGS) -DPART_$* -MMD -MP -c -o $@ $<

$(OBJ)/cpustbl_nf.o: $(CPUGEN)/cpustbl.cpp | $(OBJ)
	@printf '  CC    cpustbl, no flags\n'
	@$(CPP) $(CPPFLAGS) $(EMU_FLAGS) -DNOFLAGS -MMD -MP -c -o $@ $<
endif

$(SHARED_OBJ):
	@mkdir -p $(SHARED_OBJ)

# The shared half is compiled once, under whichever engine's flags happen to be
# current. That is not sloppiness: these files name no emulator header, and the
# objects come out identical either way — checked by comparing them between the
# two builds, which is how the list was drawn in the first place.
# One fact about the image does reach the shared half on purpose: whether the
# 68k engine carries the translator, which the boot menu offers or greys
# (okapia_menu.cpp) in both engines' windows, and whether the PowerPC engine
# does, which the log's build line names (hal_circle.cpp). Stated here rather
# than read from ENGINE_DEFINES, which the shared half only sees by accident.
# OKAPIA_TICK_MISS_TEST=N writes every Nth fine-tick deadline in the past: the
# test of its re-arming (hal_circle.cpp, FineTimerArm). okapia-clean first.
SHARED_DEFINES = $(if $(filter 1,$(OKAPIA_JIT_ARM64)),-DOKAPIA_TRANSLATOR=1) \
                 $(if $(filter 1,$(OKAPIA_JIT_PPC)),-DOKAPIA_TRANSLATOR_PPC=1) \
                 $(if $(OKAPIA_TICK_MISS_TEST),-DOKAPIA_TICK_MISS_TEST=$(OKAPIA_TICK_MISS_TEST))

$(SHARED_OBJ)/%.o: %.cpp | $(SHARED_OBJ) $(STR_IDS)
	@printf '  CC    %s (shared)\n' "$(notdir $<)"
	@$(CPP) $(CPPFLAGS) $(EMU_FLAGS) $(SHARED_DEFINES) -MMD -MP -c -o $@ $<

$(SHARED_OBJ)/wlan_hostap.o: $(OKAPIA)/wlan_hostap.c | $(SHARED_OBJ)
	@printf '  CC    %s (shared)\n' "$(notdir $<)"
	@$(CC) $(CFLAGS) $(WLAN_HOSTAP_FLAGS) -MMD -MP -c -o $@ $<

$(SHARED_OBJ)/okapia_font_data.o: $(FONT_SRC) | $(SHARED_OBJ)
	@printf '  CPP   generated/%s (shared)\n' "$(notdir $<)"
	@$(CPP) $(CPPFLAGS) $(EMU_FLAGS) -MMD -MP -c -o $@ $<

$(SHARED_OBJ)/okapia_icons_data.o: $(ICON_SRC) | $(SHARED_OBJ)
	@printf '  CPP   generated/%s (shared)\n' "$(notdir $<)"
	@$(CPP) $(CPPFLAGS) $(EMU_FLAGS) -MMD -MP -c -o $@ $<

$(SHARED_OBJ)/okapia_strings_data.o: $(STR_SRC) $(STR_IDS) | $(SHARED_OBJ)
	@printf '  CPP   generated/%s (shared)\n' "$(notdir $<)"
	@$(CPP) $(CPPFLAGS) $(EMU_FLAGS) -MMD -MP -c -o $(SHARED_OBJ)/okapia_strings_data.o $(STR_SRC)

$(SHARED_OBJ)/okapia_input.o: $(KEYCODES_H)

# One image, both Macintosh. The two cores export the same InitAll, ExitAll,
# PatchROM and Execute68k, so they cannot simply be linked side by side: each
# engine is partial-linked into a single object, and every symbol one of them
# *defines* is then renamed. Its undefined references — Circle, newlib, the
# shared board and firmware — are left alone, which is what makes both halves
# bind to the one copy of those.
#
# The rename list is generated at every build, so an upstream change needs
# nothing here. The two names deliberately left out of it are the engines'
# entry points (okapia_boot.h): they are the seam, and they are two functions.
# The engine is compiled against a *patched* external/macemu, and the patches
# live in the submodule's working tree (scripts/apply-patches.sh applies them
# with `git apply`, never a commit). So a `git submodule update`, a reset or a
# fresh clone removes them silently, and what follows is not a failure anyone
# can read: HasIdleTime() stops existing, so run-test.sh can no longer tell a
# finished boot from a hung one; the 68881 register goes back to a double, so
# the FPU is wrong and every boot still green; the PowerPC interpreter loses
# its seam altogether. apply-patches.sh --check was written for exactly this
# and nothing called it.
#
# Silent when the patches are in — a guard that speaks on every build is a
# guard people learn to skip — and it prints the script's own report when they
# are not. The fix it names is one command.
.PHONY: patches-check
patches-check:
	@out=$$(../../scripts/apply-patches.sh --check 2>&1) 	 || { printf '%s\n' "$$out" >&2; exit 1; }

# The same for circle-stdlib, whose patches go into libraries rather than into
# sources this build compiles: a tree whose libraries were built before a patch
# says "applied" all the same. The libraries checked are the ones Config.mk
# names, those the link takes, wherever they are. A FatFs without fast seek
# under a fastseek_circle.cpp with it read every large file as 0 bytes and
# could have grown a writable one to 4 GiB (docs/topics/storage.md, Pitfalls).
.PHONY: libs-check
libs-check:
	@../../scripts/lib-stamp.sh --check $(abspath $(CIRCLEHOME)/../..)

.PHONY: okapia objects shared merge
# The merge links emu-<engine>/*.o, a glob, so an object whose source has left
# the build — a file dropped from a list, a trace build followed by a normal
# one — would go on being linked, and silently. It is removed here instead.
objects: $(OBJS)
	@for o in $(OBJ)/*.o; do \
	    case " $(OBJS) " in *" $$o "*) ;; \
	    *) printf '  RM    %s (no longer built)\n' "$$o"; rm -f "$$o" "$${o%.o}.d" ;; esac; \
	done
shared:  $(SHARED_OBJS)

# The check goes here and not on `objects`: okapia is the default goal and it
# re-enters make four times, so anywhere deeper would run it four times over.
okapia: patches-check libs-check
	@$(MAKE) --no-print-directory ENGINE=basilisk    objects
	@$(MAKE) --no-print-directory ENGINE=sheepshaver objects
	@$(MAKE) --no-print-directory shared
	@$(MAKE) --no-print-directory merge

merge: $(SHARED_OBJS)
	@printf '  LD -r  emu-basilisk\n'
	@$(LD) -r $(ENGINE_WRAPS) $(ENGINE68K_WRAPS) -o engine-68k.o emu-basilisk/*.o
	@printf '  LD -r  emu-sheepshaver\n'
	@$(LD) -r $(ENGINE_WRAPS) $(ENGINEPPC_WRAPS) -o engine-ppc.o emu-sheepshaver/*.o
	@../../scripts/check-wraps.sh $(PREFIX)nm engine-68k.o engine-ppc.o
	@printf '  RENAME engine-ppc.o\n'
	@{ $(PREFIX)nm --defined-only --extern-only engine-ppc.o | awk '$$3 != "" { print $$3 }'; \
	   $(PREFIX)nm -u engine-ppc.o | awk '$$2 ~ /^__real_/ { print $$2 }'; } \
	  | sort -u | grep -vx 'OkapiaRunPowerPC' \
	  | awk -v p='$(RENAME_PREFIX)' '{ \
	        if ($$1 ~ /^__wrap_/)      { r = "__wrap_" p substr($$1, 8) } \
	        else if ($$1 ~ /^__real_/) { r = "__real_" p substr($$1, 8) } \
	        else                       { r = p $$1 } \
	        print $$1 " " r }' > engine-ppc.rename
	@$(PREFIX)objcopy --redefine-syms=engine-ppc.rename engine-ppc.o engine-ppc-renamed.o
	@printf '  LD     kernel8.elf (%s symbols renamed)\n' "$$(wc -l < engine-ppc.rename | tr -d ' ')"
	@$(LD) -o kernel8.elf -Map kernel8.map $(LDFLAGS) $(FINAL_WRAPS) \
		-T $(CIRCLEHOME)/circle.ld $(CRTBEGIN) \
		engine-68k.o engine-ppc-renamed.o $(SHARED_OBJS) \
		--start-group $(LIBS) $(EXTRALIBS) --end-group $(CRTEND)
	@$(PREFIX)objcopy kernel8.elf -O binary kernel8.img
	@end=$$($(PREFIX)nm kernel8.elf | awk '$$3 == "_end" { print $$1 }'); \
	 used=$$(( 0x$$end - $(KERNEL_START) )); reserve=$$(( $(KERNEL_RESERVE) )); \
	 printf '  IMG    kernel8.img  %s KB, %s KB with .bss, %s KB reserved\n' \
	   "$$(( $$(wc -c < kernel8.img) / 1024 ))" "$$(( used / 1024 ))" "$$(( reserve / 1024 ))"; \
	 if [ "$$used" -gt "$$reserve" ]; then \
	   echo "kernel8.elf ends past KERNEL_MAX_SIZE: Circle would halt before any log (sysinit.cpp:341)." >&2; \
	   echo "Raise KERNEL_MAX_SIZE_MB in scripts/build-libs.sh and rebuild the libraries, or shrink .bss." >&2; \
	   rm -f kernel8.img; exit 1; \
	 fi

# Both engines' objects, not just the one being built: a flag change that
# matters to one usually matters to the other, and a stale directory left
# behind is the trap docs/contributing/build.md describes.
okapia-clean:
	rm -rf emu emu-basilisk emu-sheepshaver $(SHARED_OBJ)
	rm -f kernel8.elf kernel8.img kernel8.lst kernel8.map \
	      engine-68k.o engine-ppc.o engine-ppc-renamed.o engine-ppc.rename

.PHONY: okapia-clean

# Circle works out DEPS and then never includes it, and its own compile rule
# carries no -MMD at all — so an object built by it tracks no header. That is
# not a small thing: it is how a change to a struct in one header leaves the
# other objects on the old layout, and the link succeeds. Ours generate their
# own, and this is where they are read back.
-include $(DEPS)
-include $(wildcard $(OBJ)/*.d)
-include $(wildcard $(SHARED_OBJ)/*.d)
