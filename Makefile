# SkywardRecomp build
# macOS: Homebrew clang/SDL3/FFmpeg, Metal renderer.
# Windows: MSYS2 UCRT64 shell (see docs/BUILD-windows.md), clang + Vulkan renderer.
# Linux: clang + Vulkan renderer, x86-64 or aarch64 (see docs/linux.md).
UNAME := $(shell uname -s)
comma := ,
ifneq ($(filter MINGW% MSYS% CYGWIN% Windows_NT,$(UNAME) $(OS)),)
PLATFORM := windows
else ifeq ($(UNAME),Linux)
PLATFORM := linux
else
PLATFORM := macos
endif

# Linux: ARCH (x86_64 / aarch64, default this machine's) picks the target, separately from PLATFORM. The generated code
# differs per arch (AArch64 hosts run the guest's FP/SIMD as inline asm, others use the portable C of simd.h), so a
# cross build has its own generated-<arch>/ and build/<arch>/; SYSROOT is the target's root filesystem (headers, libs).
GEN      ?= generated
ifeq ($(PLATFORM),linux)
HOSTARCH := $(patsubst arm64,aarch64,$(shell uname -m))
ARCH     ?= $(HOSTARCH)
ifneq ($(ARCH),$(HOSTARCH))
CROSS    := --target=$(ARCH)-linux-gnu $(if $(SYSROOT),--sysroot=$(SYSROOT))
GEN      := generated-$(ARCH)
B        ?= build/$(ARCH)
endif
GENSIMD  := --simd $(if $(filter aarch64,$(ARCH)),asm,c)
endif

# Windows: same split as Linux. UCRT64 on x64 cross-builds ARM64 with --target=aarch64-windows-gnu; a clangarm64
# shell builds natively. The generator and helpers stay on the host machine either way, so GENSIMD follows the target.
ifeq ($(PLATFORM),windows)
HOSTARCH := $(patsubst arm64,aarch64,$(shell uname -m))
ifneq (,$(findstring CLANGARM64,$(MSYSTEM)))  # (MSYS2's uname -m says x86_64 even in CLANGARM64: that shell is native ARM64)
HOSTARCH := aarch64
endif
ARCH     ?= $(HOSTARCH)
ifneq ($(ARCH),$(HOSTARCH))
CROSS    := --target=$(ARCH)-windows-gnu $(if $(SYSROOT),--sysroot=$(SYSROOT))
# MinGW-w64 sysroots have no libgcc; use compiler-rt and the clang builtin headers copied by setup_windows_arm64.sh.
ifneq ($(filter aarch64,$(ARCH)),)
CROSS    += --rtlib=compiler-rt $(if $(SYSROOT),-resource-dir=$(SYSROOT)/lib/clang/$(shell clang -dumpversion 2>/dev/null | cut -d. -f1))
endif
GEN      := generated-$(ARCH)
B        ?= build/$(ARCH)
endif
GENSIMD  := --simd $(if $(filter aarch64,$(ARCH)),asm,c)
endif

# B: build dir. MACOS_MIN: oldest macOS to run on (default: this one). DEPS: prefix with SDL3 / FFmpeg instead of
# Homebrew's (make deps). `make app` sets all three (build/mac15, 15.0, build/deps); plain `make` uses none.
B         ?= build
MACOS_MIN ?=
DEPS      ?=
MINFLAG  := $(if $(MACOS_MIN),-mmacosx-version-min=$(MACOS_MIN))
# CCACHE: set to "ccache" to cache compiles (CI does; empty = unchanged local behaviour)
CCACHE   ?=
CC       := $(CCACHE) clang $(MINFLAG) $(CROSS)
CXX      := $(CCACHE) clang++ $(MINFLAG) $(CROSS)
IMGUI    := third_party/imgui
# SkywardRecomp: the game code is -O2 (it ran at -O0, 3-5x slower), but generated files reach 3.8 MB each and LLVM's time
# on the biggest functions blows up (main_513.c: >45 min at -O1, 9 s at -O0): tools/gen.py marks a function of more than
# 30000 bytes of C GEN_BIG (runtime/cpu.h: optnone), so those stay -O0 and the whole code builds in about 1.4x the -O0 time
# (tools/genopt.py). The runtime has its own -O2 (RTFLAGS).
# -fwrapv -ffp-contract=off -fno-strict-aliasing: AArch64 signed overflow wraps, fmul + fadd stay two roundings (not an
# fmadd the guest didn't have), guest addresses are host pointers through casts.
# -fno-sanitize=undefined: zig cc turns UBSan on at -O0, and the slim zig's link (tools/zig_slim.sh) has no ubsan_rt, so
# the link failed with undefined __ubsan_handle_* symbols (players' logs).
GENFLAGS := -O2 -fwrapv -ffp-contract=off -fno-sanitize=undefined -fno-strict-aliasing -Wno-return-type -Wno-unused-label -fvisibility=hidden -Iruntime

# The game code (made by `make gen` from your own game files) is its own library next to the app (runtime/gamelib.h);
# the app itself holds none of it
# (strip: with no generated code the space between the two would be all that's left, and $(if) takes a lone space as
# true. No comment after the value: make keeps the spaces before it)
GEN_SRC  := $(strip $(wildcard $(GEN)/main/*.c) $(wildcard $(GEN)/sdk/*.c) $(wildcard $(GEN)/subsdk0/*.c) $(wildcard $(GEN)/subsdk1/*.c))  # SkywardRecomp: SS HD has four code modules (LAS had two)
GEN_OBJ  := $(patsubst %.c,$(B)/obj/%.o,$(patsubst $(GEN)/%,%,$(GEN_SRC))) $(B)/obj/tools/gamelib_entry.o
RT_SRC   := $(wildcard runtime/*.c runtime/*.cpp) $(wildcard runtime/hle/*.c) $(wildcard runtime/services/*.c) \
            $(wildcard runtime/mods/*.c) $(wildcard runtime/nvn/*.c) $(wildcard runtime/nvn/maxwell/*.c) \
            runtime/platform/$(PLATFORM).c $(if $(filter windows linux,$(PLATFORM)),$(wildcard runtime/renhdrum/*.c))
# ReShade FX (third_party/reshade_fx, BSD-3-Clause): the vendored parser, preprocessor and SPIR-V generator has its own
# source list and object path, so the runtime's globs stay as they are. Vulkan platforms only: the pass that will use it
# is Vulkan, and Metal has no path. It includes <spirv.hpp> the way Vulkan-Headers lays it out (spirv/unified1).
FX_HDRS  := $(wildcard third_party/reshade_fx/source/*.hpp) third_party/reshade_fx/source/effect_symbol_table_intrinsics.inl
ifeq ($(PLATFORM),macos)
FX_SRC   :=
else
FX_SRC   := $(wildcard third_party/reshade_fx/source/*.cpp)
# (SH_DENYWR for _fsopen/_wfsopen: the vendored Windows branches include no <share.h>, which MinGW needs, so include it
# first as Longshot's build does; the rest is Vulkan-Headers' spirv/unified1 layout for <spirv.hpp>)
# (Linux: the system's headers, and the deps prefix's own when the AppImage build brought them: tools/linux/build_deps.sh)
FX_FLAGS := -I$(if $(filter windows,$(PLATFORM)),$(if $(findstring CLANGARM64,$(MSYSTEM)),/clangarm64,/ucrt64),/usr)/include/spirv/unified1 \
            $(if $(and $(DEPS),$(filter-out windows,$(PLATFORM))),-I$(DEPS)/include/spirv/unified1) \
            $(if $(filter windows,$(PLATFORM)),-include share.h)
endif
FX_OBJ   := $(patsubst third_party/%.cpp,$(B)/third_party/%.o,$(FX_SRC))
RT_HDRS  := $(wildcard runtime/*.h runtime/game_addresses/*.h) $(wildcard runtime/platform/*.h) $(wildcard runtime/mods/*.h) \
            $(wildcard runtime/nvn/*.h) $(wildcard runtime/nvn/maxwell/*.h) $(wildcard runtime/nvn/vulkan/*.h) \
            $(wildcard runtime/nvn/vulkan/reshade/*.h) $(wildcard runtime/ui/*.h) $(wildcard runtime/renhdrum/*.h) runtime/hle/ss_cheats.h $(FX_HDRS)
UI_SRC   := $(wildcard runtime/ui/*.mm)
UI_OBJ   := $(patsubst runtime/%.mm,$(B)/rt/%.o,$(UI_SRC))
IMGUI_OBJ := $(B)/imgui/imgui.o $(B)/imgui/imgui_draw.o $(B)/imgui/imgui_tables.o $(B)/imgui/imgui_widgets.o \
             $(B)/imgui/imgui_impl_sdl3.o

ifeq ($(PLATFORM),macos)
SDL      := $(or $(DEPS),/opt/homebrew/opt/sdl3)
FFMPEG   := $(or $(DEPS),/opt/homebrew/opt/ffmpeg)
ARCHIVE  := $(or $(DEPS),/opt/homebrew/opt/libarchive)
EXE      := $(B)/skywardrecomp
DEPINC   := -I$(SDL)/include -I$(FFMPEG)/include -I$(ARCHIVE)/include
LDFLAGS  := -L$(SDL)/lib -lSDL3 -Wl,-rpath,$(SDL)/lib -L$(FFMPEG)/lib -lavformat -lavcodec -lavutil -lswscale -Wl,-rpath,$(FFMPEG)/lib \
            -L$(ARCHIVE)/lib -larchive -Wl,-rpath,$(ARCHIVE)/lib \
            -framework CoreFoundation -framework CFNetwork -framework Foundation -framework Metal -framework MetalFX -framework QuartzCore -framework AppKit -framework ImageIO -framework CoreGraphics -framework UniformTypeIdentifiers -lz
BACKEND_SRC := $(wildcard runtime/nvn/*.m)
BACKEND_OBJ := $(patsubst runtime/%.m,$(B)/rt/%.o,$(BACKEND_SRC))
IMGUI_OBJ += $(B)/imgui/imgui_impl_metal.o
UIFLAGS  := -fobjc-arc
GAMELIB  := $(B)/skywardgame.dylib
GAMELIB_LDFLAGS := -dynamiclib -undefined dynamic_lookup  # (the runtime functions it calls: the app's own)
GAMELIB_SHARED := -shared -Wl,-undefined,dynamic_lookup  # (the same, for the start screen's build: zig cc)
else ifeq ($(PLATFORM),linux)
EXE      := $(B)/skywardrecomp
DEPINC   := $(if $(DEPS),-I$(DEPS)/include)
ifeq ($(ARCH),x86_64)
GENARCH  ?= -march=x86-64-v3  # as on Windows: AVX2 + FMA for the lifted FP/SIMD code (checked at startup)
endif
GENFLAGS += $(GENARCH) -fPIC
OSFLAGS  := -Wno-format  # (%llx for uint64_t, which is unsigned long here: the same size)
# shaderc as the system's pkg-config file names it (Arch / Fedora / AOSC ship only libshaderc_shared, issue #22);
# without one -lshaderc (Debian / Ubuntu's libshaderc.so). SHADERC=... overrides it.
SHADERC  ?= $(shell pkg-config --libs shaderc 2>/dev/null || echo -lshaderc)
# -rdynamic: crash backtraces name host functions (runtime/platform/linux.c)
LDFLAGS  := -fuse-ld=lld -rdynamic $(if $(DEPS),-L$(DEPS)/lib) -lSDL3 -lavformat -lavcodec -lavutil -lswscale \
            -lvulkan $(SHADERC) -lpthread -ldl -lm -lz -lcurl -larchive
# (the globs do not recurse: the ported ReShade runtime has its own subdirectory)
BACKEND_SRC := $(wildcard runtime/nvn/vulkan/*.c) $(wildcard runtime/nvn/vulkan/*.cpp) $(wildcard runtime/nvn/vulkan/reshade/*.cpp)
BACKEND_OBJ := $(patsubst runtime/%.cpp,$(B)/rt/%.o,$(patsubst runtime/%.c,$(B)/rt/%.o,$(BACKEND_SRC)))
IMGUI_OBJ += $(B)/imgui/imgui_impl_vulkan.o
UIFLAGS  := -x c++  # the .mm UI sources are plain C++ apart from __APPLE__ blocks
GAMELIB  := $(B)/skywardgame.so
GAMELIB_LDFLAGS := -shared -fuse-ld=lld  # (the runtime functions it calls: the app's own, -rdynamic)
GAMELIB_SHARED := -shared
else
EXE      := $(B)/skywardrecomp.exe
DEPINC   := $(if $(DEPS),-I$(DEPS)/include)
OSFLAGS  := -D_FILE_OFFSET_BITS=64 -D_POSIX_THREAD_SAFE_FUNCTIONS -D_CRT_RAND_S -DWIN32_LEAN_AND_MEAN -DNOMINMAX \
            $(if $(RELEASE),-DLARECOMP_ZIP_BUILD)  # (the log's [info] line: the release zip)
GENARCH  ?= $(if $(filter aarch64,$(ARCH)),-mcpu=generic,-march=x86-64-v3)  # x64: AVX2 + FMA for the lifted FP/SIMD code (simd.h); ARM64: a valid clang CPU, never -march=x86-64-v3
GENFLAGS += -D_FILE_OFFSET_BITS=64 $(GENARCH)
LDFLAGS  := -fuse-ld=lld $(if $(filter aarch64,$(ARCH)),-stdlib=libc++) -Wl,--stack,16777216 $(if $(DEPS),-L$(DEPS)/lib) -lSDL3 -lavformat -lavcodec -lavutil -lswscale \
            -lvulkan-1 -lws2_32 -lwinmm -lole32 -lshell32 -lcomdlg32 -luuid -lshaderc_shared -lz -larchive -lwinhttp -lwinpthread \
            $(if $(RELEASE),-Wl$(comma)--subsystem$(comma)windows -Wl$(comma)--strip-debug)  # release: no console window (log -> skywardrecomp.log + skywardrecomp-backup-*.log), no debug info
BACKEND_SRC := $(wildcard runtime/nvn/vulkan/*.c) $(wildcard runtime/nvn/vulkan/*.cpp) $(wildcard runtime/nvn/vulkan/reshade/*.cpp)
BACKEND_OBJ := $(patsubst runtime/%.cpp,$(B)/rt/%.o,$(patsubst runtime/%.c,$(B)/rt/%.o,$(BACKEND_SRC)))
# The icon resource is skipped on ARM64: the x64 windres has no aarch64 COFF target, and skipping keeps cross and
# native builds identical (the icon is cosmetic).
BACKEND_OBJ += $(if $(filter aarch64,$(ARCH)),,$(B)/rt/platform/windows_rc.o)  # the .exe's icon (Explorer, taskbar)
WINDRES  ?= windres
IMGUI_OBJ += $(B)/imgui/imgui_impl_vulkan.o
UIFLAGS  := -x c++ $(OSFLAGS)  # the .mm UI sources are plain C++ apart from __APPLE__ blocks
GAMELIB  := $(B)/skywardgame.dll
# the runtime functions it calls: exported by the .exe, linked through its import library
LDFLAGS  += -Wl,--export-all-symbols -Wl,--out-implib,$(B)/skywardrecomp.dll.a
GAMELIB_LDFLAGS := -shared -fuse-ld=lld $(B)/skywardrecomp.dll.a
GAMELIB_SHARED := -shared  # (+ the import library: runtime/gamebuild.c)
endif

# GENFLAGS_HOT: the profile-listed hot functions (`make gen` passes --hot build/hot_funcs.txt when it exists:
# runtime/hotsample.c, tools/perf_sweep.py) are written to <name>_hot_NNN.c and built with it, the rest with GENFLAGS
# as before. After the platform endif: GENFLAGS is final here. GENFLAGS is -O2 at every level today, so the subst is a
# no-op now (it only matters if the base level becomes -O0 again); it goes into both ids below either way, so a flag
# change never leaves a stale library. HOT_OBJ: $(filter) takes only one %, hence the foreach.
# The ids hash DISTINCT effective flags, not two copies of the same list: at BASE GENFLAGS_HOT equals GENFLAGS, so
# hashing both changes GAMELIB_BASE_ID and makes build_cache_open drop every object for no code change. Appending only
# flags that differ keeps the old id (and its cached objects) now, and still invalidates when hot flags really differ.
GENFLAGS_HOT := $(subst -O0,-O2,$(GENFLAGS))
GENFLAGS_ID  := $(strip $(GENFLAGS) $(filter-out $(GENFLAGS),$(GENFLAGS_HOT)))
HOT_OBJ      := $(foreach o,$(GEN_OBJ),$(if $(findstring _hot_,$(notdir $(o))),$(o)))

# GAMELIB_ID: what the game code library is built from (the generator, the headers it is compiled against, the
# flags). A library with another id is rebuilt by the start screen, never loaded.
GAMELIB_SRCS := tools/game_addresses.py runtime/game_addresses/versions.h $(wildcard runtime/game_addresses/patches_v*.h) tools/gen.py tools/genopt.py tools/lifter.py tools/analyze.py tools/nso.py tools/passes.py tools/patches.py \
                tools/simd_c.py tools/gamelib_entry.c runtime/hle/hle_symbols.txt \
                runtime/cpu.h runtime/simd.h runtime/simd_fp.h runtime/gamelib.h
GAMELIB_ID := $(shell (cat $(GAMELIB_SRCS); echo '$(GENFLAGS_ID)') | (shasum -a 256 2>/dev/null || sha256sum) | cut -c1-16)
# The library's own id adds the game's main build ID (what `make gen` generated from: $(GEN)/main/main_build_id.txt),
# so game code for another game version is never loaded (runtime/gamelib.h gamelib_full_id)
GAMELIB_BUILD := $(shell cut -c1-16 $(GEN)/main/main_build_id.txt 2>/dev/null)
GAMELIB_FULL_ID := $(GAMELIB_ID)-$(or $(GAMELIB_BUILD),unknown)
# GAMELIB_BASE_ID: what every compiled piece of it depends on (the headers, the flags, the pinned compiler). The same
# base keeps the start screen's earlier build pieces: only the pieces whose generated C changed are compiled again
# (runtime/gamebuild.c). Another base: everything is compiled again.
GAMELIB_BASE_SRCS := runtime/cpu.h runtime/simd.h runtime/simd_fp.h runtime/gamelib.h tools/fetch_zig.sh
GAMELIB_BASE_ID := $(shell (cat $(GAMELIB_BASE_SRCS); echo '$(GENFLAGS_ID) $(GAMELIB_SHARED)') | \
                     (shasum -a 256 2>/dev/null || sha256sum) | cut -c1-16)

RT_OBJ   := $(patsubst runtime/%.cpp,$(B)/rt/%.o,$(patsubst runtime/%.c,$(B)/rt/%.o,$(RT_SRC)))
# no path of this machine in what ships: debug info and __FILE__ name the checkout as "." (Windows: its C:/ form too)
PATHMAP  := -ffile-prefix-map=$(CURDIR)=. $(if $(filter windows,$(PLATFORM)),-ffile-prefix-map=$(shell cygpath -m '$(CURDIR)')=.)
RTFLAGS  := -O2 -g -fno-strict-aliasing -Wall -Wno-unused-function -Iruntime -Iruntime/nvn $(DEPINC) $(OSFLAGS) $(PATHMAP)
# NVIDIA DLSS (SKY-28): export LARECOMP_NGX_SDK=<folder with include/ and lib/nvsdk_ngx_s.lib> to compile the engine
# in and link NVIDIA's static loader (never committed: NVIDIA's license). The same folder holds Frame Generation's runtime
# (nvngx_dlssg.dll; tools/fetch_ngx.sh), copied beside the exe with DLSS's by `make dist` below. Unset: dlss.c's stubs.
ifeq ($(PLATFORM),windows)
NGX_SDK ?= $(LARECOMP_NGX_SDK)
ifneq ($(NGX_SDK),)
RTFLAGS += -DLARECOMP_NGX -I$(NGX_SDK)/include
NGX_CXX := -DLARECOMP_NGX -I$(NGX_SDK)/include  # (ngx_msvc_rt.cpp: added to its rule below, after CXXFLAGS is set)
# (NVIDIA's static loader was built with MSVC: its objects ask the linker for MSVC's CRT libs by default-lib
# directives. The mingw CRT provides the symbols; the directives are suppressed.)
LDFLAGS += $(NGX_SDK)/lib/nvsdk_ngx_s.lib -Wl,/NODEFAULTLIB:libLIBCMT.a -Wl,/NODEFAULTLIB:libOLDNAMES.a -Wl,/NODEFAULTLIB:liblibcpmt.a
# The static loader's objects name MSVC's CRT archives in default-lib directives the GNU driver does not let us
# suppress: empty archives by those names satisfy the lookup (the symbols come from MinGW's CRT and ngx_msvc_*).
NGX_EXTRA_DEPS := $(B)/ngx/libLIBCMT.a $(B)/ngx/libOLDNAMES.a $(B)/ngx/liblibcpmt.a
$(B)/ngx/lib%.a:
	@mkdir -p $(dir $@)
	ar rcs $@
LDFLAGS += -L$(B)/ngx
endif
else ifeq ($(PLATFORM)-$(ARCH),linux-x86_64)
# (Linux x86-64: <folder> with include/ and lib/libnvsdk_ngx.a, tools/fetch_ngx.sh <folder> linux; a GCC-built C++
# archive, so libstdc++. NVIDIA ships no aarch64 build)
NGX_SDK ?= $(LARECOMP_NGX_SDK)
ifneq ($(NGX_SDK),)
RTFLAGS += -DLARECOMP_NGX -I$(NGX_SDK)/include
LDFLAGS += $(NGX_SDK)/lib/libnvsdk_ngx.a -lstdc++
endif
endif
CXXFLAGS := -O2 -g -std=c++17 -I$(IMGUI) -I$(IMGUI)/backends -Iruntime -Iruntime/nvn $(DEPINC) $(PATHMAP) \
            $(if $(and $(filter windows,$(PLATFORM)),$(filter aarch64,$(ARCH))),-stdlib=libc++)
$(B)/rt/nvn/vulkan/ngx_msvc_rt.o: CXXFLAGS += $(NGX_CXX)  # (empty without LARECOMP_NGX_SDK)
# The ported ReShade runtime includes the vendored parser's headers by name (effect_module.hpp, ...): its source folder
# is on the include path for these objects only.
$(B)/rt/nvn/vulkan/reshade/%.o: CXXFLAGS += -Ithird_party/reshade_fx/source

all: $(EXE) $(if $(GEN_SRC),$(GAMELIB)) tools-venv

# A source build runs tools/extract.py (the start screen's game package setup) and gen.py from tools/venv: keep it
# complete, so the extractor never stops on a missing package (cryptography: the 1.0.1 update .nsp; zstandard: a .nup). Creates the venv
# when missing; never fails the build (the start screen then says what to install).
ifeq ($(PLATFORM),windows)
# (the python.org Python: it has the wheels, e.g. cryptography. MSYS's own python builds them from source and hangs. Not
# $(HOME) alone: under MSYS make that is /home/<user> and LOCALAPPDATA may be unset, so the lookup missed and the venv
# came from MSYS python.)
TOOLS_PY ?= $(or $(firstword $(wildcard $(subst \,/,$(LOCALAPPDATA))/Programs/Python/Python3*/python.exe /c/Users/$(notdir $(HOME))/AppData/Local/Programs/Python/Python3*/python.exe)),python)
else
TOOLS_PY ?= python3
endif
TOOLS_PKGS := lz4 capstone unicorn cryptography zstandard
tools-venv:
	@[ "$${CI:-}" != true ] || exit 0; \
	v=$$(ls tools/venv/Scripts/python.exe tools/venv/bin/python 2>/dev/null | head -1); \
	[ -n "$$v" ] || { echo "tools-venv: creating tools/venv"; "$(TOOLS_PY)" -m venv tools/venv && \
	    v=$$(ls tools/venv/Scripts/python.exe tools/venv/bin/python 2>/dev/null | head -1); } || true; \
	[ -n "$$v" ] || { echo "tools-venv: no tools/venv and '$(TOOLS_PY)' cannot create it (see docs)"; exit 0; }; \
	"$$v" -c 'import lz4, capstone, unicorn, cryptography, zstandard' 2>/dev/null || \
	    "$$v" -m pip install -q $(TOOLS_PKGS) || echo "tools-venv: pip install $(TOOLS_PKGS) failed (offline?)"

$(HOT_OBJ): GENFLAGS := $(GENFLAGS_HOT)  # (only _hot_ objects match HOT_OBJ)
$(B)/obj/%.o: $(GEN)/%.c runtime/cpu.h runtime/simd.h runtime/simd_fp.h
	@mkdir -p $(dir $@)
	@$(CC) $(GENFLAGS) -c $< -o $@

$(B)/obj/tools/gamelib_entry.o: tools/gamelib_entry.c $(GAMELIB_SRCS) $(wildcard $(GEN)/main/main_build_id.txt)
	@mkdir -p $(dir $@)
	$(CC) $(GENFLAGS) -DGAMELIB_ID='"$(GAMELIB_FULL_ID)"' -c $< -o $@
$(B)/rt/gamelib.o: $(GAMELIB_SRCS) Makefile  # (Makefile: GENFLAGS are in the id; a stale object made the start screen think the built game code was missing)
$(B)/rt/gamelib.o: RTFLAGS += -DGAMELIB_ID='"$(GAMELIB_ID)"'
# the start screen's build of it (runtime/gamebuild.c) uses the same flags
$(B)/rt/gamebuild.o: $(GAMELIB_SRCS) $(GAMELIB_BASE_SRCS) Makefile
$(B)/rt/gamebuild.o: RTFLAGS += -DGAMELIB_ID='"$(GAMELIB_ID)"' -DGAMELIB_BASE_ID='"$(GAMELIB_BASE_ID)"' \
                                -DGAMELIB_CFLAGS='"$(strip $(filter-out -Iruntime,$(GENFLAGS)))"' \
                                -DGAMELIB_SHARED='"$(GAMELIB_SHARED)"'

# RenHDrum's library inside the exe (runtime/hd_rumble_embed.c): fetched at the pinned version (tools/fetch_renhdrum.sh, sha256
# checked) and embedded, so HD Rumble needs no download by the player. x86-64 Windows / Linux only (the library is x86-64);
# when the fetch fails the exe is built without it and the Controls tab offers the download instead.
ifneq ($(filter windows linux,$(PLATFORM)),)
ifneq ($(ARCH),aarch64)
RH_LIB := $(B)/renhdrum/$(if $(filter windows,$(PLATFORM)),renhdrum.dll,librenhdrum.so)
$(RH_LIB): tools/fetch_renhdrum.sh
	@mkdir -p $(dir $@)
	@tools/fetch_renhdrum.sh $@ || { echo "renhdrum: couldn't fetch the library: built without it (the Controls tab offers the download)"; rm -f $@; }
# (its own recipe: the flag is looked at when the recipe runs, after the fetch above, not when this file is read)
RH_EMBED_FLAG = $(if $(shell test -s $(RH_LIB) && echo y),'-DRENHDRUM_EMBED_FILE="$(RH_LIB)"')
$(B)/rt/hd_rumble_embed.o: runtime/hd_rumble_embed.c $(RH_LIB)
	@mkdir -p $(dir $@)
	$(CC) $(RTFLAGS) $(RH_EMBED_FLAG) -c $< -o $@
endif
endif

# the vendored RenHDrum bridge (runtime/renhdrum/) defines WIN32_LEAN_AND_MEAN itself, as OSFLAGS does
$(B)/rt/renhdrum/renhdrum_recomp_bridge.o: RTFLAGS += -Wno-macro-redefined

$(B)/rt/%.o: runtime/%.c $(RT_HDRS)
	@mkdir -p $(dir $@)
	$(CC) $(RTFLAGS) -c $< -o $@

# SMAA (third_party/smaa, MIT): the reference shader as a C string for runtime/nvn/smaa_data.c (both backends build
# their passes from it); the non-ASCII bytes in its comments become '?', and its CRLF line ends plain LF (a CR left in
# the string literals ends them early on macOS clang)
$(B)/inc/smaa_hlsl.inc: third_party/smaa/SMAA.hlsl
	@mkdir -p $(dir $@)
	LC_ALL=C tr -d '\r' < $< | LC_ALL=C tr '\200-\377' '?' | sed -e 's/\\/\\\\/g' -e 's/"/\\"/g' -e 's/^/"/' -e 's/$$/\\n"/' > $@
$(B)/rt/nvn/smaa_data.o: $(B)/inc/smaa_hlsl.inc
$(B)/rt/nvn/smaa_data.o: RTFLAGS += -I$(B)/inc -Ithird_party/smaa/Textures

# The shader preparation's variant list (runtime/nvn/shader_prep.h: no shader code, hashes and pipeline state only)
# as a C string for runtime/nvn/shader_prep.c
$(B)/inc/shader_variants.inc: runtime/nvn/shader_variants.txt
	@mkdir -p $(dir $@)
	(LC_ALL=C tr -d '\r' < $< | sed -e 's/\\/\\\\/g' -e 's/"/\\"/g' -e 's/^/"/' -e 's/$$/\\n"/'; echo '""') > $@
$(B)/rt/nvn/shader_prep.o: $(B)/inc/shader_variants.inc
$(B)/rt/nvn/shader_prep.o: RTFLAGS += -I$(B)/inc
# the shader translator's id: part of the shader caches' tag (shader_cache_tag), so a changed translator rebuilds them
TRANSLATOR_SRCS := runtime/nvn/maxwell/translate.c runtime/nvn/maxwell/shader.h
TRANSLATOR_ID := $(shell cat $(TRANSLATOR_SRCS) | (shasum -a 256 2>/dev/null || sha256sum) | cut -c1-12)
$(B)/rt/nvn/shader_prep.o: $(TRANSLATOR_SRCS)
$(B)/rt/nvn/shader_prep.o: RTFLAGS += -DSHADER_TRANSLATOR_ID='"$(TRANSLATOR_ID)"'

$(B)/rt/%.o: runtime/%.cpp $(RT_HDRS)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(OSFLAGS) -c $< -o $@

# Vendored ReShade FX: its own tree and object path ($(B)/third_party/), separate from $(B)/rt/. Its warnings are
# upstream's: report them, never edit third_party/reshade_fx (PROVENANCE.md).
$(B)/third_party/%.o: third_party/%.cpp $(RT_HDRS)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(OSFLAGS) $(FX_FLAGS) -c $< -o $@

$(B)/rt/%.o: runtime/%.m $(RT_HDRS)
	@mkdir -p $(dir $@)
	$(CC) $(RTFLAGS) -fobjc-arc -c $< -o $@

# linked to a temp file, then renamed over: a copy of the game still running keeps its (old) file - relinking in
# place gets running copies killed by macOS (code signature of the changed pages). The temp file keeps the real name
# (in a folder of its own): on Windows the import library records the name the game code library loads it by.
$(EXE): $(RT_OBJ) $(BACKEND_OBJ) $(UI_OBJ) $(IMGUI_OBJ) $(FX_OBJ) $(NGX_EXTRA_DEPS)
	@mkdir -p $(dir $@)link
	$(CXX) -o $(dir $@)link/$(notdir $@) $^ $(LDFLAGS)
	mv -f $(dir $@)link/$(notdir $@) $@

# its id file (<library>.id) says what it was built from without loading it (runtime/gamelib.c)
$(GAMELIB): $(GEN_OBJ) | $(EXE)
	@mkdir -p $(dir $@)tmp
	@for f in $^; do $(if $(filter windows,$(PLATFORM)),cygpath -m "$$f",echo "$$f"); done > $@.rsp  # (cygpath: MSYS2 only)
	TMP=$(CURDIR)/$(dir $@)tmp $(CC) $(GAMELIB_LDFLAGS) -o $@.tmp @$@.rsp
	mv -f $@.tmp $@
	echo $(GAMELIB_FULL_ID) > $@.id

$(B)/rt/ui/%.o: runtime/ui/%.mm $(RT_HDRS)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(UIFLAGS) -c $< -o $@

$(B)/rt/ui/launcher.o: runtime/ui/assets/backdrop_data.h
$(B)/rt/nvn/texpatch.o: runtime/nvn/assets/prompt_icons_data.h

$(B)/imgui/%.o: $(IMGUI)/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(B)/imgui/imgui_impl_%.o: $(IMGUI)/backends/imgui_impl_%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(B)/imgui/imgui_impl_metal.o: $(IMGUI)/backends/imgui_impl_metal.mm
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -fobjc-arc -c $< -o $@

# Python: tools/venv (macOS, Linux: bin/python, Windows: Scripts/python.exe)
PY := $(firstword $(wildcard tools/venv/bin/python) $(wildcard tools/venv/Scripts/python.exe))

gen:
	cd tools && ../$(PY) gen.py sdk ../extracted/exefs/sdk 0x7040000000 ../$(GEN)/sdk --hle ../runtime/hle/hle_symbols.txt $(GENSIMD)
	cd tools && ../$(PY) gen.py main ../extracted/exefs/main 0x7000000000 ../$(GEN)/main $(GENSIMD) $(if $(wildcard build/hot_funcs.txt),--hot ../build/hot_funcs.txt)

gen-objs: $(GEN_OBJ)

# Runtime objects only (no generated code, no link): quick compile check
runtime-objs: $(RT_OBJ) $(BACKEND_OBJ) $(UI_OBJ)

$(B)/rt/platform/windows_rc.o: runtime/platform/windows.rc docs/icon/icon.ico runtime/platform/windows.manifest
	@mkdir -p $(dir $@)
	$(WINDRES) -I docs/icon -I runtime/platform -O coff $< -o $@

VERSION  := $(shell sed -n 's/^\#define LARECOMP_VERSION "\(.*\)"/\1/p' runtime/ui/launcher.mm)

# macOS: build/SkywardRecomp.app, runs on macOS $(APP_MIN)+: the game rebuilt for that in build/mac15 against build/deps
# (`make deps`: SDL3, LGPL FFmpeg, Python, from pinned sources), the generator helper when built
# (`make gen-helper` after `make deps`), packaged by tools/bundle_macos.sh. No game files or fonts.
APP_MIN  := 15.0
APP_B    := build/mac15
deps:
	MACOS_MIN=$(APP_MIN) tools/build_deps_macos.sh
app:
	@[ -f build/deps/lib/libSDL3.0.dylib ] || { echo "make deps first"; exit 1; }
	$(MAKE) B=$(APP_B) MACOS_MIN=$(APP_MIN) DEPS=$(CURDIR)/build/deps $(APP_B)/skywardrecomp
	MACOS_MIN=$(APP_MIN) tools/bundle_macos.sh $(APP_B)/skywardrecomp

# macOS release disk image (the .app + an Applications shortcut to drag it onto): build/dist/SkywardRecomp-<v>-macOS.dmg
dmg: app
	tools/make_dmg.sh

# Windows: build/dist/SkywardRecomp-<version>-windows.zip, top folder "SkywardRecomp/": the exe, the game package
# extractor (make extract-helper) and what the start screen builds the game code with on the player's machine (make
# gen-helper, tools/fetch_zig.sh slimmed by tools/zig_slim.sh: its runtime built ahead of time, gamelib-src/, the
# exe's import library)
# and the DLLs they load (runs without MSYS2). No game code. The exe is a release build in $(WIN_B):
# linked against the LGPL FFmpeg from `make deps-windows` (MSYS2's is a GPLv3 build) and without a console window
# (RELEASE=1: the log goes next to the exe - skywardrecomp.log is the latest run, plus up to five recent
# skywardrecomp-backup-*.log - and fatal errors show a message box). Its DLLs are looked up
# with build/deps-win/bin first (the FFmpeg DLL names are the same as MSYS2's GPL ones). vulkan-1.dll is left
# out: every Vulkan driver installs the loader in System32. Saves, seeds and game files go next to the exe at run time.
# Needs: Windows 10+ x64, a Vulkan 1.3 driver, an AVX2 CPU (GENARCH x86-64-v3; checked at startup).
DIST     := build/dist/SkywardRecomp$(if $(filter aarch64,$(ARCH)),-aarch64,)
WIN_B    := build/win-release$(if $(filter aarch64,$(ARCH)),-aarch64,)
DEPS_WIN := build/deps-win$(if $(filter aarch64,$(ARCH)),-aarch64,)
deps-windows:
	$(if $(filter aarch64,$(ARCH)),tools/build_deps_windows_arm64.sh,tools/build_deps_windows.sh)
dist:
	@[ -f $(DEPS_WIN)/lib/libavcodec.dll.a ] || { echo "make deps-windows first (LGPL FFmpeg, $(ARCH))"; exit 1; }
	@[ -d build/helper/skywardgen ] || { echo "make gen-helper first (the game code generator)"; exit 1; }
	@[ -x build/zig/zig.exe ] || { echo "tools/fetch_zig.sh first (ZIG_TARGET=$(ARCH)-windows)"; exit 1; }
	$(MAKE) B=$(WIN_B) DEPS=$(CURDIR)/$(DEPS_WIN) RELEASE=1 $(WIN_B)/skywardrecomp.exe
	! nm $(WIN_B)/skywardrecomp.exe | grep ' f_70' >/dev/null  # (no game code inside)
	rm -rf build/dist && mkdir -p "$(DIST)/gamelib-src"
	cp $(WIN_B)/skywardrecomp.exe $(WIN_B)/skywardrecomp.dll.a "$(DIST)/"
	ZIG_MACHINE=$(if $(filter aarch64,$(ARCH)),arm64,i386:x86-64) tools/zig_slim.sh $(strip $(filter-out -Iruntime,$(GENFLAGS)))  # (zig with its runtime built ahead of time)
	cp -R build/helper/skywardgen "$(DIST)/"
	[ -d build/helper/skywardextract ] && cp -R build/helper/skywardextract "$(DIST)/" || :
	cp -R build/zig-slim "$(DIST)/zig"
	cp runtime/cpu.h runtime/simd.h runtime/simd_fp.h runtime/gamelib.h tools/gamelib_entry.c runtime/hle/hle_symbols.txt \
	    "$(DIST)/gamelib-src/"
	cp docs/icon/icon_1024.png "$(DIST)/icon.png"
	cp third_party/fonts/Baloo2/Baloo2-SemiBold.ttf "$(DIST)/"  # (start screen font, OFL)
	cp third_party/fonts/Baloo2/OFL.txt "$(DIST)/Baloo2-OFL.txt"
	cp third_party/fonts/DejaVu/DejaVuSans.ttf third_party/fonts/DejaVu/DejaVuSans-Bold.ttf "$(DIST)/"  # (last-resort fonts, free license)
	cp third_party/fonts/DejaVu/LICENSE "$(DIST)/DejaVu-LICENSE.txt"
	cp third_party/fonts/MaterialDesignIcons/materialdesignicons-subset.ttf "$(DIST)/MaterialDesignIcons-subset.ttf"  # (launcher icons, Pictogrammers Free License)
	cp third_party/fonts/MaterialDesignIcons/LICENSE "$(DIST)/MaterialDesignIcons-LICENSE.txt"
	cp runtime/renhdrum/LICENSE-MIT "$(DIST)/RenHDrum-LICENSE.txt"  # (RenHDrum is inside the exe: runtime/hd_rumble_embed.c)
	@$(if $(filter aarch64,$(ARCH)),,[ -s $(B)/renhdrum/renhdrum.dll ] || echo "WARNING: RenHDrum was not embedded (tools/fetch_renhdrum.sh failed): this build offers the download in Controls instead")
	cp README.md LICENSE "$(DIST)/"  # (licenses and source links of the bundled components: README "License")
	cp -R third_party/reshade_defaults "$(DIST)/reshade-defaults"  # (starter ReShade set, MIT; runtime/reshade_import.h reshade_import_seed)
	# NVIDIA DLSS and Frame Generation (tools/fetch_ngx.sh): their runtimes next to the exe, where dlss.c looks, with
	# NVIDIA's license. Without LARECOMP_NGX_SDK the zip has no DLSS at all: say so, not only when a player misses it.
	@$(if $(filter-out aarch64,$(ARCH)),$(if $(NGX_SDK),,echo "WARNING: LARECOMP_NGX_SDK is not set: this build ships no NVIDIA DLSS / DLSS Frame Generation (run tools/fetch_ngx.sh build/ngx-sdk, then make dist LARECOMP_NGX_SDK=$$PWD/build/ngx-sdk)"))
	$(if $(NGX_SDK),[ -f "$(NGX_SDK)/nvngx_dlssg.dll" ] || { echo "LARECOMP_NGX_SDK=$(NGX_SDK) has no nvngx_dlssg.dll (DLSS Frame Generation): re-run tools/fetch_ngx.sh $(NGX_SDK)"; exit 1; }; \
	    cp "$(NGX_SDK)/nvngx_dlss.dll" "$(NGX_SDK)/nvngx_dlssg.dll" "$(DIST)/" && cp "$(NGX_SDK)/LICENSE.txt" "$(DIST)/NVIDIA-DLSS-LICENSE.txt")
	# AMD FSR 3.1 / 4 (tools/fetch_fsr.sh; AMD ships x64 DLLs only): its signed DLLs next to the exe, where fsr.c looks
	$(if $(filter aarch64,$(ARCH)),,$(if $(wildcard build/amd_fidelityfx_loader_vk.dll),cp build/amd_fidelityfx_loader_vk.dll build/amd_fidelityfx_upscaler_vk.dll build/AMD-FidelityFX-LICENSE.md "$(DIST)/"))
	# RecompLauncher's setup (recomplauncher.json): the launcher re-runs the setup step itself after every new release
	cp recomplauncher.json "$(DIST)/recomplauncher.json"
	# ARM64: copy DLLs from the target prefixes explicitly; ldd on a cross-built ARM64 exe cannot resolve them on x64.
ifeq ($(filter aarch64,$(ARCH)),aarch64)
	@for d in "$(DEPS_WIN)/bin" /c/msys64/clangarm64/bin; do \
	    [ -d "$$d" ] || continue; \
	    for f in "$$d"/*.dll; do \
	        [ -f "$$f" ] || continue; \
	        [ "$$(basename "$$f")" = vulkan-1.dll ] && continue; \
	        cp -u "$$f" "$(DIST)/"; \
	    done; \
	done
else
	PATH="$(CURDIR)/build/deps-win/bin:$$PATH" ldd $(WIN_B)/skywardrecomp.exe | awk '(/ucrt64/ || /deps-win/) && !/vulkan-1/ {print $$3}' | sort -u | \
	    xargs -I{} cp -u {} "$(DIST)/"
endif
	! ls "$(DIST)" | grep -iE 'x264|x265|xvid|postproc'  # (no GPL codec libraries in the release)
	# (no path of this machine inside: build/deps-win, debug info, zig's runtime. Not on CI: its paths name no one)
	if [ "$${CI:-}" != true ]; then \
	    case "$$(basename "$$(cygpath -u "$$USERPROFILE")")" in runner|runneradmin) h= ;; *) h=$$(cygpath -m "$$USERPROFILE") ;; esac; \
	    ! grep -rlaiF -e "$(CURDIR)" -e "$$(cygpath -m '$(CURDIR)')" -e "$$(cygpath -w '$(CURDIR)')" \
	        $${h:+-e "$$h" -e "$$(cygpath -w "$$h")"} "$(DIST)"; fi
	cd build/dist && if command -v zip >/dev/null; then zip -qr "SkywardRecomp-$(VERSION)-windows$(if $(filter aarch64,$(ARCH)),-aarch64,).zip" "$(notdir $(DIST))"; \
	    else /c/Windows/System32/tar.exe -a -cf "SkywardRecomp-$(VERSION)-windows$(if $(filter aarch64,$(ARCH)),-aarch64,).zip" "$(notdir $(DIST))"; fi
	@echo "build/dist/SkywardRecomp-$(VERSION)-windows$(if $(filter aarch64,$(ARCH)),-aarch64,).zip"

# The frozen helpers (gen-helper, extract-helper) share one venv, build/rando-venv. PyInstaller only builds for the OS
# it runs on. macOS arm64: the relocatable Python 3.12 from `make deps` (macOS 11+ / 15+: the helper runs where the
# app does); without it Homebrew's python@3.12. Windows x86-64: from the MSYS2 shell with a python.org CPython 3.12,
# e.g. make gen-helper RANDO_PY="/c/Users/<you>/AppData/Local/Programs/Python/Python312/python.exe"
ifeq ($(PLATFORM),macos)
RANDO_PY  ?= $(firstword $(wildcard build/deps/python/bin/python3.12) python3.12)
export KEYSTONE_LIB ?= $(wildcard $(CURDIR)/build/deps/lib/libkeystone.dylib)
RANDO_VPY := build/rando-venv/bin/python
else
RANDO_PY  ?= py -3.12
RANDO_VPY := build/rando-venv/Scripts/python.exe
endif

# The game code generator, the same way (tools/skywardgen.spec): build/helper/skywardgen/, shipped as skywardgen/ next to the exe or
# in Contents/Resources. The start screen's setup runs it on the player's own game files (runtime/gamebuild.c).
gen-helper: build/rando-venv/.ok build/rando-venv/.gen-ok
	$(if $(filter windows,$(PLATFORM)),USERPROFILE="$$(cygpath -w ~ 2>/dev/null || echo $$HOME)") \
	$(RANDO_VPY) -m PyInstaller --noconfirm --clean --log-level WARN --distpath build/helper --workpath build/pyinstaller \
	    tools/skywardgen.spec
	$(if $(filter windows,$(PLATFORM)),$(RANDO_VPY) tools/pe_no_cfg.py build/helper/skywardgen/skywardgen.exe)
	@du -sh build/helper/skywardgen

# The game package extractor, the same way (tools/skywardextract.spec): build/helper/skywardextract/, shipped as
# skywardextract/ next to the exe. The start screen's setup runs it on a picked .nsp (runtime/ui/launcher.mm,
# extract_nsp). Needs the cryptography and zstandard packages in the venv. Not patched with pe_no_cfg.py (#40): only the
# generator runs unicorn; the extractor exe stays as PyInstaller wrote it.
extract-helper: build/rando-venv/.ok build/rando-venv/.extract-ok
	$(if $(filter windows,$(PLATFORM)),USERPROFILE="$$(cygpath -w ~ 2>/dev/null || echo $$HOME)") \
	$(RANDO_VPY) -m PyInstaller --noconfirm --clean --log-level WARN --distpath build/helper --workpath build/pyinstaller \
	    tools/skywardextract.spec
	@du -sh build/helper/skywardextract

build/rando-venv/.extract-ok: build/rando-venv/.ok
	$(RANDO_VPY) -m pip install -q cryptography
	@$(RANDO_VPY) -m pip install -q zstandard || echo "extract-helper: no zstandard wheel for this Python: a .nup with compressed files is refused with a message"
	touch $@

build/rando-venv/.gen-ok: build/rando-venv/.ok
	$(if $(filter aarch64,$(ARCH)),bash tools/win_arm64_pkgs.sh $(RANDO_VPY),\
$(RANDO_VPY) -m pip install -q capstone==5.0.9 unicorn==2.1.4 lz4==4.4.5)
	touch $@

build/rando-venv/.ok:
	$(RANDO_PY) -m venv build/rando-venv
	$(RANDO_VPY) -m pip install -q pyinstaller==6.22.3
	touch $@

# Linux: build/dist/SkywardRecomp-<version>-linux-<arch>.AppImage, built in Ubuntu 22.04 containers (podman) with SDL3, LGPL
# FFmpeg, shaderc and the seed generator helper inside; the Vulkan loader and GPU drivers are the system's.
# `make appimage` (ARCH: this machine's, or aarch64 cross-compiled), `make appimages` both. See docs/linux.md.
appimage:
	tools/linux/appimage.sh $(ARCH)
appimages:
	tools/linux/appimage.sh x86_64
	tools/linux/appimage.sh aarch64
.PHONY: tools-venv dmg all gen gen-helper gen-objs runtime-objs deps deps-windows app dist appimage appimages test_texpack test_audio_downmix test_fatal_timeout

build/test_shaders: tools/test_shaders.m runtime/nvn/maxwell/translate.c runtime/nvn/maxwell/shader.h
	clang -O1 -fobjc-arc -framework Metal -framework Foundation -o $@ tools/test_shaders.m runtime/nvn/maxwell/translate.c

test_audio_downmix:
	mkdir -p build
	clang -O1 -std=gnu11 -Wall -I. -o build/test_audio_downmix tools/test_audio_downmix.c -lm
	./build/test_audio_downmix

# (the harness checks the kill was the watchdog's own and came within seconds, which make cannot see in an exit code)
test_fatal_timeout:
	python3 tools/test_fatal_timeout.py

test_texpack:
	mkdir -p build
	clang -O1 -std=c11 -Wall -I. -Iruntime -Iruntime/nvn -o build/test_xxh3_128 tools/test_xxh3_128.c runtime/nvn/xxh3_128.c
	clang -O1 -std=c11 -Wall -I. -Iruntime -Iruntime/nvn -o build/test_texpack_packs tools/test_texpack_packs.c runtime/nvn/texpack_packs.c -lz
	./build/test_xxh3_128
	./build/test_texpack_packs