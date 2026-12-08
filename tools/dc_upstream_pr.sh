#!/bin/sh
# The upstream PR tree: this branch's code with each build option fixed at the value we ship, the
# other branches of every #if removed (unifdef), and the development tools left out (profiler, TAS
# replay, PVR hashes, host port, console scripts). Local tool: it deletes itself from the result.
#
#   tools/dc_upstream_pr.sh [dest worktree, default ../sm64-dc-upstream] [rev, default HEAD]
#
# The worktree's branch (upstream-pr) is reset to <rev> each run; then the hand-made part (Makefile, headers)
# (tools/dc_upstream_pr.patch) is applied with a 3-way merge.
set -e
SRC=$(CDPATH= cd "$(dirname "$0")/.." && pwd)
DEST=${1:-$SRC/../sm64-dc-upstream}
REV=${2:-HEAD}
REV=$(git -C "$SRC" rev-parse "$REV")
cp "$SRC/tools/dc_upstream_pr.patch" /tmp/dc_upstream_pr.$$.patch 2>/dev/null || true

cd "$DEST"
git reset -q --hard "$REV"
git clean -qfd -e baserom.us.z64 -e third_party/aicaforge
git submodule update -q --init

# AICAforge builds the songs and sounds from the ROM (tools/aica/afx_sm64.c), at its main.
AICAFORGE_URL=https://github.com/dfchil/AICAforge.git
AICAFORGE_REV=db4278c   # AFM songs (ABI 14): afx_c_compile_song
if [ ! -e third_party/aicaforge/.git ]; then
    git clone -q --dissociate --reference-if-able "$SRC/../AICAforge" "$AICAFORGE_URL" third_party/aicaforge
fi
git -C third_party/aicaforge fetch -q origin 2>/dev/null || true
git -C third_party/aicaforge checkout -q "$AICAFORGE_REV"
git submodule add -q -f "$AICAFORGE_URL" third_party/aicaforge 2>/dev/null || true
git add .gitmodules third_party/aicaforge

# Development only: profiler, TAS trace and its N64 reference, host port and browser build, console
# run scripts, the sound test.
# (The TAS replay and level select stay: debug menu rows, src/game/tas_slice.c.)
git rm -q -r --ignore-unmatch \
    pc_endjinn.mk web_endjinn.mk src/pc/pc_endjinn \
    src/pc/dc_prof.c src/pc/dc_prof.h src/game/dc_bench_paths.h \
    src/game/tas_trace.c src/game/tas_trace.h \
    tools/tasref tools/dc_bench_paths.py tools/dc_hdmi_audio.swift tools/dc_icache_sets.py \
    tools/dc_prof_report.py tools/dc_prof_run.zsh tools/dc_prof_samples.py \
    tools/dc_pvr_hash_compare.py tools/dc_visual_compare.py tools/dc_visual_run.zsh \
    tools/aica/sm64_scene_packs.py tools/aica/sfx_test.py tools/aica/sfx_test \
    tools/dc_upstream_pr.sh tools/dc_upstream_pr.patch \
    src/pc/loop/selftest.inc.c src/pc/loop/selftest.h tools/dc_selftest_check.py

# Fixed: what the Makefile passed in the shipped build (DC_60FPS DC_FSAA DC_AICAFLOW DC_TAS_MENU,
# debug menu).
ON="-DDC_TAS=1 -DDC_TAS_MENU=1 -DDC_60FPS=1 -DDC_FSAA=1 -DDC_OPAQUE_LAVA=1 -DDC_HOLD_IDENTICAL=1 -DDC_ENJ_LOOP=1 -DDC_ENJ_RENDER=1
    -DDC_DEBUG_MENU=1 -DDC_OVERLAY_CODE=1 -DDC_TRIG_TABLE=1 -DDC_SHZ_FSCA=1 -DDC_RAIL_TR=1
    -DDC_GRATE_TR=1 -DDC_COVERS=1 -DDC_MASK_MESH=1 -DDC_FADES=1 -DDC_AICAFLOW_REVERB=1 -DDC_SPLASH=1"
OFF="-UDC_PROF -UDC_PROF_SAMPLE -UDC_PROF_SAMPLE_LATE -UDC_PROF_SKIP -UDC_PROF_LISTS -UDC_PROF_TRANS
     -UDC_PROF_TITLE -UDC_PROF_TOUR -UDC_PROF_TOUR_MUSIC -UDC_PROF_TOUR_ONLY -UDC_PROF_TOUR_START
     -UDC_PROF_TOUR_TABLE -UDC_PROF_BENCH -UDC_SAMPLE_HZ -UDC_SAMPLE_CAP -UDC_AUTO_EXIT_SECONDS
     -UDC_HANG_SECONDS -UDC_PVR_HASH -UDC_PVR_HASH_EVERY -UDC_PVR_HASH_TEX -UDC_PVR_DUMP_EVERY
     -UDC_PVR_DUMP_FROM -UDC_PVR_DUMP_TO -DDC_TAS_TRACE_EVERY=0
     -UDC_LAYOUT_PAD -UTARGET_PC_ENDJINN -UDC_CUTOUT_KIND -UDC_AICAFLOW_DEBUG -UWEB_TAS_ONLY -UDC_SELFTEST"
# src/audio and the recorder keep the N64 sequencer path: tools/aica/recorder builds it without
# DC_AICAFLOW (and with DC_AUDIO_RECORD) to record every song and sound from the ROM.
# Only files that test one of the options (some upstream headers trip unifdef's parser).
FLAGS='[^A-Za-z0-9_](DC_[A-Z0-9_]+|TARGET_PC_ENDJINN|WEB_TAS_ONLY)'
CFILES=$(git grep -lE "^[[:space:]]*#[[:space:]]*(if|elif|ifdef|ifndef).*$FLAGS" -- '*.c' '*.h')
FILES=$(echo "$CFILES" | grep -vE '^src/audio/|^tools/aica/recorder/|^third_party/' || true)
AUDIO=$(echo "$CFILES" | grep -E '^src/audio/|^tools/aica/recorder/' || true)
# One file a call: in a multi-file call unifdef runs a file's last line on into the next file's
# first when it has no final newline (src/pc/controller/controller_dc.c), and a conditional there
# then reads as an "Inappropriate #endif".
for f in $FILES; do unifdef -m -B $ON $OFF -DDC_AICAFLOW=1 -UDC_AUDIO_RECORD "$f" || [ $? -eq 1 ]; done
for f in $AUDIO; do unifdef -m -B $ON $OFF "$f" || [ $? -eq 1 ]; done
# DC_EXACT_MATH stays a switch: the Makefile sets it for the game logic (src/game, src/engine, the
# TAS needs it) and include/sh4zam_port.h gives the rest sh4zam's approximations. math_util.c is
# always logic.
unifdef -m -B -DDC_EXACT_MATH=1 src/engine/math_util.c || [ $? -eq 1 ]

# unifdef leaves "defined(TARGET_DC) && DC_X" alone (TARGET_DC stays: the code is shared with the
# other ports), so the fixed options are taken out of such conditions here.
ONSYMS=$(echo $ON | tr ' ' '\n' | sed -E 's/^-D([A-Z0-9_]+)=1$/\1/' | tr '\n' '|' | sed 's/|$//')
perl -pi -e 'if (/^\s*#\s*(if|elif)\b/) { s/\s*&&\s*(?:'"$ONSYMS"')\b//g; s/\b(?:'"$ONSYMS"')\s*&&\s*//g; }' $CFILES
# The profiler's marks and counters (dc_prof.h, gone), the sound test's log (SFXLOG, host only) and
# the includes of removed headers.
PFILES=$(git grep -lE 'DC_PROF_(MARK|COUNT)\(|dc_prof_alive\(|SFXLOG\(|dc_prof\.h"|tas_trace\.h"|dc_prof_stop_audio_if_any' -- '*.c' '*.h')
perl -ni -e 'print unless /^\s*DC_PROF_(MARK|COUNT)\([^;]*\);\s*$/ || /^\s*dc_prof_alive\(\);/ || /^\s*SFXLOG\(.*\);\s*$/ || /^#define SFXLOG\(\.\.\.\) \(\(void\) 0\)$/ || /^#include "(pc\/)?dc_prof\.h"/ || /^#include "(game\/)?tas_trace\.h"/ || /^#define dc_prof_stop_audio_if_any\(\)/' $PFILES

# The console self-test's make switch (DC_SELFTEST, development only).
perl -0pi -e 's/# DC_SELFTEST=n .*?\nendif\n//s' Makefile

# The mechanical result as a commit of its own, so the hand-made part is `git diff HEAD` on top:
#   git -C <dest> diff -M --binary HEAD > tools/dc_upstream_pr.patch
git add -A
git commit -q --no-verify -m "upstream-pr: mechanical"
if [ -f /tmp/dc_upstream_pr.$$.patch ]; then
    git apply -3 /tmp/dc_upstream_pr.$$.patch
    rm -f /tmp/dc_upstream_pr.$$.patch
fi
git add -A
git status --short | wc -l
