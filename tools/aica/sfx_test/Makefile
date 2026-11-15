# sfx_test (sfx_test.c): the game's sound calls from a script, on the console and on the host.
# From the repository root:
#
#   gmake -f tools/aica/sfx_test/Makefile host   build/sfxtest/sfx_test      (needs AFX_STAGE)
#   gmake -f tools/aica/sfx_test/Makefile dc     build/sfxtest/sfx_test.elf  (source KOS's environ.sh first)
#
# AFX_STAGE: a stage from tools/aica/sm64_audio_assets.sh; the host build reads its afx/ in place,
# the console's from /pc/afx (tools/dc_prof_run.zsh copies AFX_STAGE/afx into the run).
AFX_STAGE ?= build/afx/stage14
AICAFLOW_DIR ?= third_party/aicaflow
GEN ?= build/rumble/us_dc
OUT ?= build/sfxtest
SRCS := tools/aica/sfx_test/sfx_test.c src/pc/audio/sm64_aicaflow.c $(OUT)/aicaflow_firmware.c
DEPS := $(SRCS) src/pc/audio/sm64_aicaflow.h $(GEN)/sm64_sfx_reverb.h
COMMON := -std=gnu11 -O2 -g -Wall -Wno-unused-function -DDC_AICAFLOW -DDC_AICAFLOW_REVERB=1 \
  -Iinclude -Isrc -I$(GEN) -I$(AICAFLOW_DIR)/driver/include -I$(AICAFLOW_DIR)/driver/format/include \
  -I$(AICAFLOW_DIR)/driver/sh4/include

host: $(OUT)/sfx_test
dc: $(OUT)/sfx_test.elf
.PHONY: host dc

$(OUT)/aicaflow_firmware.c: $(AICAFLOW_DIR)/firmware/aicaflow.drv
	@mkdir -p $(OUT)
	python3 -c 'import sys; d = open(sys.argv[1], "rb").read(); print("const unsigned char gAicaflowFirmware[] __attribute__((aligned(32))) = {" + ",".join(str(b) for b in d) + "};\nconst unsigned int gAicaflowFirmwareSize = sizeof(gAicaflowFirmware);")' $< > $@

$(OUT)/sfx_test: $(DEPS) tools/aica/sfx_test/hostinc/kos.h FORCE_HOST_LIB
	clang $(COMMON) -DSFX_TEST_HOST -DTARGET_PC_ENDJINN -DDC_AICAFLOW_ROOT=\"$(abspath $(AFX_STAGE))/afx\" \
	  -Itools/aica/sfx_test/hostinc -I$(AICAFLOW_DIR)/driver/host/include -I$(AICAFLOW_DIR)/driver/host $(SRCS) \
	  $(AICAFLOW_DIR)/driver/host/libaicaflow_pc.a -pthread -lm -o $@
FORCE_HOST_LIB:
	$(MAKE) -C $(AICAFLOW_DIR)/driver/host libaicaflow_pc.a
FORCE_SH4_LIB:
	$(MAKE) -C $(AICAFLOW_DIR)/driver/sh4
.PHONY: FORCE_HOST_LIB FORCE_SH4_LIB

$(OUT)/sfx_test.elf: $(DEPS) FORCE_SH4_LIB
	kos-cc $(COMMON) $(SRCS) $(AICAFLOW_DIR)/driver/sh4/libaicaflow_host.a -o $@
