# DC_AICAFLOW=1 on the host builds (pc_endjinn.mk, web_endjinn.mk), before enDjinn is chosen.
# AICAflow's host backend (a software AICA running the firmware's executor, driver/host) is in the
# pinned third_party/aicaflow, and enDjinn's audio source hook (enj_host_audio_source_set) in the
# pinned third_party/endjinn: both submodules, as the Dreamcast build uses.
ifeq ($(DC_AICAFLOW),1)
AICAFLOW_DIR ?= $(abspath third_party/aicaflow)
endif
