#!/bin/zsh
# Runs DC_PROF and DC_SELFTEST builds on the shared Dreamcast with enDjinn's dctool-run (its
# console queue, docs/console-queue.md there) and prints each run's report.
#
#   gmake TARGET_DC=1 DC_PROF=1 DC_AICAFLOW=1 BUILD_DIR_BASE=build/x -j10
#   AFX_STAGE=build/afx/stage16b tools/dc_hw_run.zsh build/x/us_dc/sm64.us.f3dex2e [NAME=another.elf ...]
#
# Each run gets build/hw/<variant>-<time>/ (the variant is the build folder, x above), mounted as
# /pc on the console: it holds console.log, run.txt (ELF, sha256, commit, times) and the
# sm64_prof.csv the build writes before it exits. AFX_STAGE=<dir> copies <dir>/afx into the run
# folder, where a DC_AICAFLOW build reads /pc/afx. HW_TIMEOUT (seconds, default 3000) is only a
# backstop: the build exits by itself after DC_AUTO_EXIT_SECONDS.
#
# Other dctool-run options go through, before the ELFs, for instance:
#   --video --video-size 640x480 --video-bitrate 4M   the whole run as video.mp4 (60 fps;
#                                                    about 30 MB a minute)
#   --stills 8 --capture-after 'AICAFLOW: init'       a 640x480 still every 8 s from the game's start
#   --audio                                          the console's sound, every sample, to audio.wav
# The console is never restarted: if dc-load-ip does not answer, dctool-run stops (hang.png).
#
# dctool-run calls this script again with --report DIR after each run.
if [[ $1 == --report ]]; then
  cd "${0:A:h}/.." || exit 1
  dir=$2
  echo "== ${dir:t} ($dir)"
  python3 tools/dc_prof_report.py $dir/console.log || echo "no DCPROF report in $dir/console.log"
  # A DC_SELFTEST build: its checks (src/pc/loop/selftest.inc.c).
  if grep -q "SELFTEST t=" $dir/console.log 2>/dev/null; then
    python3 tools/dc_selftest_check.py $dir || true
  fi
  exit 0
fi

# Paths are taken from the caller's folder; the runs go in this checkout's build/hw.
args=()
for a in "$@"; do
  if [[ $a != -* && $a != *=* && -f $a ]]; then
    args+=("${${a:A:h:h}:t}=${a:A}")   # build/<variant>/us_dc/sm64.us.f3dex2e -> <variant>
  elif [[ $a != -* && $a == *=* && -f ${a#*=} ]]; then
    args+=("${a%%=*}=${${a#*=}:A}")    # NAME=ELF names the run folder itself
  else
    args+=("$a")
  fi
done
stage=()
[[ -n $AFX_STAGE ]] && stage=(--stage "${AFX_STAGE:A}/afx")

cd "${0:A:h}/.." || exit 1
source ~/projects/dreamcast/enDJinn/environ.sh || exit 1
exec dctool-run --out "$PWD/build/hw" --fast -T ${HW_TIMEOUT:-3000} $stage \
  --report "${(q)0:A} --report" "${args[@]}"
