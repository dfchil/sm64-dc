# DC_AICAFLOW=1 on the host builds: the game's music and sounds as AICAflow assets
# (src/pc/audio/sm64_aicaflow.c), played by AICAflow's host backend through enDjinn's audio output.
# The includer sets ENJ_TARGET (pc-endjinn or web-endjinn), AFX_BUILD (its build directory) and,
# for the browser, AFX_ROOT; it links $(AFX_LINK) with $(AFX_LDFLAGS).
#
#   AFX_STAGE=<dir>   a stage made by tools/aica/sm64_audio_assets.sh: its afx/ holds the assets
#                     (default build/showstar, as the console runs of 2026-11-13)
#   AFX_ROOT=<path>   where the game opens them (default: the stage's afx/ on this disk)
AFX_LINK :=
AFX_LDFLAGS :=
ifeq ($(DC_AICAFLOW),1)
ifeq ($(wildcard $(ENJDIR)include/enDjinn/enj_host_audio.h),)
$(error DC_AICAFLOW=1 needs enDjinn's enj_host_audio_source_set (feature/host-audio-source): ENJDIR=$(ENJDIR))
endif
ifeq ($(wildcard $(AICAFLOW_DIR)/driver/host/host.mk),)
$(error DC_AICAFLOW=1 needs AICAflow's host backend (feature/host-aica): AICAFLOW_DIR=$(AICAFLOW_DIR))
endif
AFX_STAGE ?= build/showstar
ifeq ($(wildcard $(AFX_STAGE)/afx/scene_core.smp),)
$(error AFX_STAGE=$(AFX_STAGE) has no afx/scene_core.smp: make one with tools/aica/sm64_audio_assets.sh)
endif
AFX_ROOT ?= $(abspath $(AFX_STAGE))/afx
include $(AICAFLOW_DIR)/driver/host/host.mk

AFX_GEN := $(AFX_BUILD)/afxgen
SM64_DEFINES += -DDC_AICAFLOW -DDC_AICAFLOW_REVERB=1 -DDC_AICAFLOW_ROOT=\"$(AFX_ROOT)\"
SM64_INCLUDES += $(AICAFLOW_HOST_INCLUDES) -I$(AFX_GEN)
AFX_OBJS := $(AFX_BUILD)/src/pc/audio/sm64_aicaflow.o $(AFX_GEN)/aicaflow_firmware.o
ALL_OBJS += $(AFX_OBJS)
AFX_LINK := $(AICAFLOW_HOST_GLUE) $(AICAFLOW_HOST_LIB)
ifeq ($(ENJ_TARGET),pc-endjinn)
AFX_LDFLAGS := -pthread
endif

# The firmware image afx_init uploads: it sets the layout the host's executor reports.
$(AFX_GEN)/aicaflow_firmware.c: $(AICAFLOW_DIR)/firmware/aicaflow.drv
	@mkdir -p $(dir $@)
	python3 -c 'import sys; d = open(sys.argv[1], "rb").read(); print("const unsigned char gAicaflowFirmware[] __attribute__((aligned(32))) = {" + ",".join(str(b) for b in d) + "};\nconst unsigned int gAicaflowFirmwareSize = sizeof(gAicaflowFirmware);")' $< > $@
$(AFX_GEN)/aicaflow_firmware.o: $(AFX_GEN)/aicaflow_firmware.c
	$(CC) -c -o $@ $<
# Each sound's script reverb, for the reverb send (as the Dreamcast Makefile).
$(AFX_GEN)/sm64_sfx_reverb.h: sound/sequences/00_sound_player.s tools/aica/sm64_sfx_reverb.py
	@mkdir -p $(dir $@)
	python3 tools/aica/sm64_sfx_reverb.py $< > $@
$(AFX_BUILD)/src/pc/audio/sm64_aicaflow.o: $(AFX_GEN)/sm64_sfx_reverb.h
endif
