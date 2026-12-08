#!/bin/zsh
# Records what a build shows on the shared Dreamcast: runs the ELF with enDjinn's dctool-run (its
# console queue) and records the HDMI output (640x480, 60 fps, H.264) from the moment the program
# sets its video mode until it exits. Pair two recordings with tools/dc_visual_compare.py.
#
#   gmake TARGET_DC=1 DC_60FPS=1 DC_EXIT_SECONDS=100 BUILD_DIR_BASE=build/vis/mine -j8
#   tools/dc_visual_run.zsh build/vis/mine/us_dc/sm64.us.f3dex2e
#
# 100 s covers the title screen, the white fade, the star iris into the first attract demo and
# that demo. The build must have DC_EXIT_SECONDS (a plain build never exits, and dctool-run never
# resets the console: a run that does not end stops the queue with the console in the game).
# The recording is build/hw/visual-<build folder>-<time>/video.mp4. AFX_STAGE=<dir> copies
# <dir>/afx into the run as /pc/afx for DC_AICAFLOW builds. The capture device is always free to
# use (Daniel, 2026-10-24).
elf=$1
[[ -f $elf ]] || { echo "usage: tools/dc_visual_run.zsh ELF (built with DC_EXIT_SECONDS=n)"; exit 1; }
grep -q -a "DCEXIT after" $elf || { echo "refusing $elf: built without DC_EXIT_SECONDS, it would never exit"; exit 1; }
name=visual-${${elf:A:h:h}:t}
elf=${elf:A}
stage=()
[[ -n $AFX_STAGE ]] && stage=(--stage "${AFX_STAGE:A}/afx")

cd "${0:A:h}/.." || exit 1
source ~/projects/dreamcast/enDJinn/environ.sh || exit 1
exec dctool-run --out "$PWD/build/hw" --fast -T ${HW_TIMEOUT:-900} $stage \
  --video --video-size 640x480 --video-bitrate 4M --capture-after vid_set_mode "$name=$elf"
