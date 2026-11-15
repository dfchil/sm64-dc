# Browser build of the Dreamcast port on enDjinn's web-endjinn backend (Emscripten, WebGL 2, SDL2):
# the same sources as pc_endjinn.mk, compiled to WebAssembly. Host-only code is src/pc/pc_endjinn/
# (TARGET_PC_ENDJINN; __EMSCRIPTEN__ for the browser's main loop).
#
#   gmake TARGET_DC=1 DC_60FPS=1 BUILD_DIR_BASE=build/dc -j8     # once: generated sources and assets
#   gmake -f web_endjinn.mk -j8                                   # -> build/web-endjinn/sm64.html
#   emrun build/web-endjinn/sm64.html                             # local only: the build holds ROM assets
#   emrun build/web-endjinn/sm64.html?tas                         # with WEB_TAS=<movie.m64>: TAS playback
#
# Sound: DC_AICAFLOW=1 plays the music and sounds as on the console, AICAflow assets on its host
# backend's software AICA (src/pc/pc_endjinn/aicaflow_host.mk; the page preloads AFX_STAGE's afx/
# as /afx). Without it, no sound (audio_null): the sequences run, nothing sounds.
#
# Options:
#   DC_GEN=build/dc/us_dc   the Dreamcast build's generated tree (headers, textures, level data)
#   DC_EXACT_LOGIC=1|0      1 (default here): logic without -ffast-math, so a TAS replays exactly as on
#                           the console (checked to sample 8100, 5 stars); 0 as pc_endjinn.mk's default
#   WEB_TAS=<file.m64>      preload a Mupen64 movie as /tas/tas.m64 (played from power-on when the
#                           page URL has ?tas); with the TAS rows, WEB_TAS_ROOT's by default
#   DC_DEBUG_MENU=1 (default) enDjinn's frame loop with the Dreamcast's debug menu (M opens it), as
#                           pc_endjinn.mk; DC_TAS_MENU=1 (default with it) its Save, Show star, TAS
#                           replay and Level select rows, from WEB_TAS_ROOT's tas.m64 and
#                           tas_slices.bin (default build/showstar/afx), preloaded as /tas
#   DC_AICAFLOW=1 AFX_STAGE=<dir>   sound, from a stage of tools/aica/sm64_audio_assets.sh
#   WEB_TAS_ONLY=1          a page that only plays the 120-star movie, from power-on after a click:
#                           Previous / Next go a section back or on, a list jumps to any section
#                           (src/pc/pc_endjinn/web_tas_shell.html), #nosound plays it silent (no AICA
#                           emulated, for a slow machine), no debug menu, no keyboard or pad input.
#                           Needs the TAS rows (DC_DEBUG_MENU=1).

DC_AICAFLOW ?= 0
include src/pc/pc_endjinn/aicaflow_host_pre.mk
ENJDIR ?= $(abspath third_party/endjinn)/
DC_GEN ?= build/dc/us_dc
WEB_BUILD ?= build/web-endjinn
WEB_HTML ?= $(WEB_BUILD)/sm64.html
DC_TRIG_TABLE ?= 1
DC_EXACT_LOGIC ?= 1
WEB_OPT ?= -O2
WEB_TAS ?=
DC_DEBUG_MENU ?= 1
DC_TAS_MENU ?= $(DC_DEBUG_MENU)
WEB_TAS_ROOT ?= build/showstar/afx
ifeq ($(DC_TAS_MENU),1)
WEB_TAS := $(or $(WEB_TAS),$(WEB_TAS_ROOT)/tas.m64)
endif
SHZ_INCLUDE ?= $(if $(KOS_BASE),$(KOS_BASE),/opt/toolchains/dc/kos)/addons/include/sh4zam
SHZ_SRC ?= $(HOME)/projects/dreamcast/sh4zam-v0.10.0

ENJ_WEB_BUILD_DIR := $(WEB_BUILD)
.DEFAULT_GOAL := all
include $(ENJDIR)backends/web-endjinn/backend.mk

ifeq ($(wildcard $(DC_GEN)/include/level_headers.h),)
$(error $(DC_GEN) has no generated sources: run the Dreamcast build first (gmake TARGET_DC=1 DC_60FPS=1 BUILD_DIR_BASE=build/dc))
endif

CC := $(EMCC)
CXX := $(EMXX)

# ---- sources: pc_endjinn.mk's list ----
SRC_DIRS := src src/engine src/game src/audio src/menu src/buffers actors levels bin bin/us data assets \
            src/pc src/pc/gfx src/pc/audio src/pc/controller
LEVEL_C_FILES := $(wildcard levels/*/leveldata.c) $(wildcard levels/*/script.c) $(wildcard levels/*/geo.c)
C_FILES := $(foreach dir,$(SRC_DIRS),$(wildcard $(dir)/*.c)) $(LEVEL_C_FILES)
C_FILES := $(filter-out src/game/main.c,$(C_FILES))
C_FILES := $(filter-out src/pc/pc_main.c src/pc/dc_prof.c src/pc/dc_overlay.c src/pc/mixer.c \
           src/pc/gfx/gfx_dc.c src/pc/gfx/gfx_pvr.c src/pc/gfx/ram.c src/pc/audio/audio_dc.c src/pc/audio/dc_audio_kos.c \
           src/pc/audio/sm64_aicaflow.c src/audio/aica_synth.c,$(C_FILES))
C_FILES += $(filter-out src/pc/pc_endjinn/web_layout.c,$(wildcard src/pc/pc_endjinn/*.c))
ifeq ($(DC_DEBUG_MENU),1)
C_FILES += src/pc/dc_overlay.c   # the FPS overlay, and the quick font the menu draws with
endif
ULTRA_C_FILES := $(addprefix lib/src/,alBnkfNew.c guLookAtRef.c guMtxF2L.c guNormalize.c guOrthoF.c \
                 guPerspectiveF.c guRotateF.c guScaleF.c guTranslateF.c)
GODDARD_C_FILES := $(wildcard src/goddard/*.c) $(wildcard src/goddard/dynlists/*.c)
GEN_C_FILES := $(DC_GEN)/assets/mario_anim_data.c $(DC_GEN)/assets/demo_data.c \
  $(addprefix $(DC_GEN)/bin/,$(addsuffix _skybox.c,$(notdir $(basename $(wildcard textures/skyboxes/*.png)))))
SOUND_C_FILES := sound/sound_data.c

SRC_OBJS := $(patsubst %.c,$(WEB_BUILD)/%.o,$(C_FILES) $(ULTRA_C_FILES) $(GODDARD_C_FILES) $(SOUND_C_FILES))
GEN_OBJS := $(patsubst $(DC_GEN)/%.c,$(WEB_BUILD)/gen/%.o,$(GEN_C_FILES))
HOST_COMMON_OBJS := $(addprefix $(WEB_BUILD)/enDjinn/host-common/,$(notdir $(ENJ_HOST_COMMON_SRCS:.cpp=.o)))
WEB_BACKEND_OBJS := $(addprefix $(WEB_BUILD)/enDjinn/web-endjinn/,$(notdir $(WEB_ENDJINN_PLATFORM_SRCS:.cpp=.o)))
SHZ_OBJS := $(addprefix $(WEB_BUILD)/sh4zam/,shz_complex_sw.o shz_matrix_sw.o shz_xmtrx_sw.o)
ALL_OBJS := $(SRC_OBJS) $(GEN_OBJS) $(HOST_COMMON_OBJS) $(WEB_BACKEND_OBJS) $(SHZ_OBJS)
# DC_DEBUG_MENU: enDjinn's loop, render lists, menu and quick font (pc_endjinn.mk's list).
ENJ_CORE_SRCS :=
ifeq ($(DC_DEBUG_MENU),1)
ENJ_CORE_SRCS := enj_qfont.c enj_font.c enj_draw.c enj_bitmap.c enj_render.c enj_state.c enj_mode.c \
  enj_ctrl.c enj_rumble.c enj_pacing.c enj_debug_menu.c enj_debug_menu_mode.c
endif
ALL_OBJS += $(addprefix $(WEB_BUILD)/enDjinn/code/,$(ENJ_CORE_SRCS:.c=.o))

# ---- sound data: WebAssembly is 32-bit and little-endian, as the Dreamcast ----
SND_DIR := $(WEB_BUILD)/snd/sound
SND_BITS := --endian little --bitwidth 32
SOUND_SEQUENCE_FILES := $(wildcard sound/sequences/us/*.m64) $(wildcard sound/sequences/*.m64) \
  $(patsubst %.s,$(DC_GEN)/%.m64,$(wildcard sound/sequences/us/*.s) $(wildcard sound/sequences/*.s))
$(SND_DIR)/sound_data.ctl: $(wildcard sound/sound_banks/*.json)
	@mkdir -p $(dir $@)
	python3 tools/assemble_sound.py $(DC_GEN)/sound/samples/ sound/sound_banks/ $@ $(SND_DIR)/sound_data.tbl -DVERSION_US $(SND_BITS)
$(SND_DIR)/sound_data.tbl: $(SND_DIR)/sound_data.ctl
	@true
$(SND_DIR)/sequences.bin: $(wildcard sound/sound_banks/*.json) sound/sequences.json $(SOUND_SEQUENCE_FILES)
	@mkdir -p $(dir $@)
	python3 tools/assemble_sound.py --sequences $@ $(SND_DIR)/bank_sets sound/sound_banks/ sound/sequences.json $(SOUND_SEQUENCE_FILES) -DVERSION_US $(SND_BITS)
$(SND_DIR)/bank_sets: $(SND_DIR)/sequences.bin
	@true
$(SND_DIR)/%.inc.c: $(SND_DIR)/%
	hexdump -v -e '1/1 "0x%X,"' $< > $@
	echo >> $@
$(WEB_BUILD)/sound/sound_data.o: $(addprefix $(SND_DIR)/,sound_data.ctl.inc.c sound_data.tbl.inc.c sequences.bin.inc.c bank_sets.inc.c)
$(WEB_BUILD)/sound/sound_data.o: FIRST_INC := -I$(WEB_BUILD)/snd

# ---- flags (pc_endjinn.mk's defines) ----
SM64_DEFINES := -D_LANGUAGE_C -DVERSION_US -DNON_MATCHING -DAVOID_UB -DF3DEX_GBI_2E -DTARGET_DC \
  -DTARGET_PC_ENDJINN -DNDEBUG -DDC_VBL_WAIT=1 -DDC_60FPS -DDC_OPAQUE_LAVA=0 -DDC_OVERLAY=0 \
  -DDC_HOLD_IDENTICAL=1 -DDC_TRIG_TABLE=$(DC_TRIG_TABLE) -DDC_SHZ_FSCA=1 -DDC_RAIL_TR=1 -DDC_PT_CHUNK=64 \
  -DKOS_GENWAIT_3ARG -DGFX_BACKEND_PVR=1 -DDC_COVERS=1 -DNO_SEGMENTED_MEMORY -DENABLE_OPENGL -DDC_TAS
HOST_SHZ_DIR := $(WEB_BUILD)/shzinc
SM64_INCLUDES := -Isrc/pc/pc_endjinn/compat -Iinclude -I$(DC_GEN) -I$(DC_GEN)/include -Isrc -I. \
  -I$(HOST_SHZ_DIR) $(ENJ_WEB_CPPFLAGS)
SM64_CFLAGS := -std=gnu11 $(WEB_OPT) -Wno-error=incompatible-pointer-types -fno-strict-aliasing -fwrapv -fsigned-char -w
ifeq ($(DC_EXACT_LOGIC),1)
LOGIC_CFLAGS := -fno-fast-math -ffp-contract=off -DDC_EXACT_MATH=1
else
LOGIC_CFLAGS := -ffast-math -ffp-contract=fast
endif
ENJ_CXXFLAGS := -std=c++20 $(WEB_OPT) -w -I$(ENJDIR)include $(ENJ_WEB_CPPFLAGS)
ifeq ($(DC_DEBUG_MENU),1)
SM64_DEFINES += -DDC_ENJ_LOOP=1 -DDC_ENJ_RENDER=1 -DDC_DEBUG_MENU=1 -DENJ_DEBUG_MENU=1 -DENJ_CBASEPATH=\"./\" -DENJ_FSAA=0
SM64_INCLUDES += -I$(ENJDIR)include
endif
ifeq ($(DC_TAS_MENU),1)
SM64_DEFINES += -DDC_TAS_MENU -DDC_TAS_ROOT=\"/tas\" -DDC_TAS_TRACE_EVERY=0
endif
WEB_TAS_ONLY ?= 0
WEB_SHELL := src/pc/pc_endjinn/web_shell.html
WEB_RUNTIME := ENV
ifeq ($(WEB_TAS_ONLY),1)
ifneq ($(DC_TAS_MENU)$(DC_DEBUG_MENU),11)
$(error WEB_TAS_ONLY=1 needs DC_DEBUG_MENU=1 and DC_TAS_MENU=1: it plays the TAS rows' sections)
endif
SM64_DEFINES += -DWEB_TAS_ONLY
WEB_SHELL := src/pc/pc_endjinn/web_tas_shell.html
WEB_RUNTIME := ENV,callMain,UTF8ToString
endif
# enDjinn's loop paces the browser's animation frames to 60 a second (enj_state.c).
ENJ_CORE_CFLAGS := -std=gnu23 $(WEB_OPT) -w -I$(ENJDIR)include $(ENJ_WEB_CPPFLAGS) \
  -DENJ_CBASEPATH=\"./\" -DENJ_FSAA=0 -DENJ_DEBUG_MENU=1 -DENJ_FRAME_RATE=60
ENJ_QFONT_DEFINE := -DENJ_INJECT_QFONT=1
$(WEB_BUILD)/enDjinn/code/enj_state.o: ENJ_QFONT_DEFINE :=

# DC_AICAFLOW=1: music and sounds through AICAflow's host backend, its assets preloaded as /afx.
ENJ_TARGET := web-endjinn
AFX_BUILD := $(WEB_BUILD)
AFX_ROOT := /afx
include src/pc/pc_endjinn/aicaflow_host.mk

# The game's threads ran on the Dreamcast's own stacks; one browser stack carries them all.
WEB_LDFLAGS := $(WEB_OPT) $(ENJ_WEB_LDFLAGS) -sSTACK_SIZE=1048576 -sINITIAL_MEMORY=67108864 \
  -sEXPORTED_RUNTIME_METHODS=$(WEB_RUNTIME) --pre-js src/pc/pc_endjinn/web_pre.js --shell-file $(WEB_SHELL)
WEB_DEPS := src/pc/pc_endjinn/web_pre.js $(WEB_SHELL) $(AFX_LINK)
ifeq ($(DC_AICAFLOW),1)
WEB_LDFLAGS += --preload-file $(AFX_STAGE)/afx@/afx
WEB_DEPS += $(wildcard $(AFX_STAGE)/afx/*)
endif
ifneq ($(WEB_TAS),)
WEB_LDFLAGS += --preload-file $(WEB_TAS)@/tas/tas.m64
WEB_DEPS += $(WEB_TAS)
endif
ifeq ($(DC_TAS_MENU),1)
WEB_LDFLAGS += --preload-file $(WEB_TAS_ROOT)/tas_slices.bin@/tas/tas_slices.bin
WEB_DEPS += $(WEB_TAS_ROOT)/tas_slices.bin
endif
# The preloaded files (28 MB with sound) kept in the browser's IndexedDB: a reload, the TAS page's
# Sound button or a later visit takes them from there, not from the server (a new build's package
# has a new id, so it is fetched once again).
ifneq ($(findstring --preload-file,$(WEB_LDFLAGS)),)
WEB_LDFLAGS += --use-preload-cache
endif

.PHONY: all clean
all: $(WEB_HTML)

$(HOST_SHZ_DIR)/sh4zam:
	@mkdir -p $(HOST_SHZ_DIR)
	ln -sfn $(SHZ_INCLUDE) $@

$(WEB_BUILD)/src/game/%.o $(WEB_BUILD)/src/engine/%.o: SM64_CFLAGS += $(LOGIC_CFLAGS)

$(WEB_BUILD)/%.o: %.c | $(HOST_SHZ_DIR)/sh4zam
	@mkdir -p $(dir $@)
	$(CC) $(SM64_CFLAGS) $(SM64_DEFINES) $(FIRST_INC) $(SM64_INCLUDES) -MMD -MP -c $< -o $@

$(WEB_BUILD)/gen/%.o: $(DC_GEN)/%.c | $(HOST_SHZ_DIR)/sh4zam
	@mkdir -p $(dir $@)
	$(CC) $(SM64_CFLAGS) $(SM64_DEFINES) $(SM64_INCLUDES) -MMD -MP -c $< -o $@

$(WEB_BUILD)/sh4zam/%.o: $(SHZ_SRC)/source/sw/%.c | $(HOST_SHZ_DIR)/sh4zam
	@mkdir -p $(dir $@)
	$(CC) -std=gnu11 $(WEB_OPT) -w -DSHZ_BACKEND=SHZ_SW -DSHZ_TLS_MODEL=SHZ_TLS_DISABLED -I$(HOST_SHZ_DIR) -MMD -MP -c $< -o $@

$(WEB_BUILD)/enDjinn/code/%.o: $(ENJDIR)code/%.c
	@mkdir -p $(dir $@)
	$(CC) $(ENJ_CORE_CFLAGS) $(ENJ_QFONT_DEFINE) -MMD -MP -c $< -o $@

$(WEB_BUILD)/enDjinn/host-common/%.o: $(ENJ_HOST_COMMON_DIR)/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(ENJ_CXXFLAGS) -MMD -MP -c $< -o $@

$(WEB_BUILD)/enDjinn/web-endjinn/%.o: $(WEB_ENDJINN_BACKEND_DIR)%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(ENJ_CXXFLAGS) -MMD -MP -c $< -o $@

# Two links (src/pc/gfx/native/gfx_native.inc.c, nat_is_static): the first with gWebBssStart 0, whose
# map says where .bss starts; the second with that address compiled in. Code is not in wasm's
# memory and the constant's size is fixed, so the data stays where it was: checked in the second
# map (on a mismatch the page is renamed .bad).
LAYOUT_O := $(WEB_BUILD)/web_layout
BSS_OF = $$(awk '$$4 == ".bss" { print "0x" $$1; exit }' $(1))
$(WEB_HTML): $(ALL_OBJS) src/pc/pc_endjinn/web_layout.c $(ENJ_WEB_EXTRA_DEPS) $(WEB_DEPS)
	$(CC) $(WEB_OPT) -c src/pc/pc_endjinn/web_layout.c -o $(LAYOUT_O)0.o
	$(CXX) -o $@ $(ALL_OBJS) $(AFX_LINK) $(LAYOUT_O)0.o $(WEB_LDFLAGS) -Wl,-Map=$(WEB_BUILD)/link0.map
	bss=$(call BSS_OF,$(WEB_BUILD)/link0.map); test -n "$$bss" || { echo "no .bss in the link map"; exit 1; }; \
	$(CC) $(WEB_OPT) -DWEB_BSS_START=$$bss -c src/pc/pc_endjinn/web_layout.c -o $(LAYOUT_O).o && \
	$(CXX) -o $@ $(ALL_OBJS) $(AFX_LINK) $(LAYOUT_O).o $(WEB_LDFLAGS) -Wl,-Map=$(WEB_BUILD)/link.map && \
	again=$(call BSS_OF,$(WEB_BUILD)/link.map); \
	if [ "$$again" != "$$bss" ]; then echo ".bss moved between the links: $$bss -> $$again"; mv $@ $@.bad; exit 1; fi; \
	echo "web: .bss starts at $$bss"

clean:
	rm -rf $(WEB_BUILD)

-include $(ALL_OBJS:.o=.d)
