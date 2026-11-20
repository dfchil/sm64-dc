#!/usr/bin/env python3
"""Checks a DC_SELFTEST console run (src/pc/loop/selftest.inc.c) from its console.log: one PASS or
FAIL line per check, exit status 1 if any failed.

    tools/dc_selftest_check.py build/hw/<run>/console.log   (or the run's directory)
"""
import re
import sys
from pathlib import Path

path = Path(sys.argv[1])
if path.is_dir():
    path = path / "console.log"
lines = path.read_text(errors="replace").splitlines()
text = "\n".join(lines)
results = []


def check(name, ok, detail=""):
    results.append(ok)
    print(f"{'PASS' if ok else 'FAIL'}  {name}" + (f": {detail}" if detail else ""))


def after(marker):
    """The lines from the first one containing marker on (all of them if it is missing)."""
    for i, line in enumerate(lines):
        if marker in line:
            return lines[i:]
    return []


m = re.search(r"SELFTEST t=\d+ start: variant (\d)", text)
if not m:
    sys.exit(f"{path}: no SELFTEST start line")
variant = int(m.group(1))
profiled = "DCPROF" in text
print(f"{path}: self-test variant {variant}{' (DC_PROF build)' if profiled else ''}")

check("the run got to its end", "SELFTEST" in text and re.search(r"SELFTEST t=\d+ done", text) is not None)
check("no hang", "DCPROF HANG" not in text)
different = re.findall(r"TAS: slice \d+ ended DIFFERENT", text)
check("every TAS slice played ended as in the movie", not different, f"{len(different)} different" if different else "")

if variant == 1:
    m = re.search(r"menu open (\d+) ms, no hang", text)
    if profiled:
        check("hang watchdog: the debug menu open over 10 s", m is not None and int(m.group(1)) >= 12000,
              f"{m.group(1)} ms" if m else "the menu never stayed open")
    check("Save: 120 stars without a VMU", "after Save: probe 1, file A stars 120" in text)
    check("file A from the file select has the 120 stars", "file A chosen: probe 1, file A stars 120" in text)
    m = re.search(r"SHOW: back after (\d+) reads, (.*)", text)
    check("Show star from the castle grounds and back", m is not None and m.group(2) == "exactly where the player was",
          m.group(0) if m else "no way back")
    check("an instant warp was taken", "instant warp in level" in text)
    m = re.search(r"mario drawn timer \d+ \(the warp\): interpolated (-?\d+) (-?\d+) (-?\d+), exact (-?\d+) (-?\d+) (-?\d+), "
                  r"camera skip (\d)", text)
    check("the warp's frame is not interpolated (Mario, camera)",
          m is not None and m.group(1, 2, 3) == m.group(4, 5, 6) and m.group(7) == "1",
          m.group(0).split(": ", 1)[1] if m else "no drawn line on the warp's step")

elif variant == 2:
    check("Bowser 3 to the end screen", "the end screen" in text)
    check("the credits' song played", re.search(r"song 1A started", text) is not None)
    off = after("TAS replay 'Off'")
    core = [l for l in off if "AICAFLOW: pack scene_core:" in l]
    m = re.search(r"scene_core: (\d+) assets", core[0]) if core else None
    check("the core pack came back after the credits", m is not None and int(m.group(1)) > 0,
          core[0].split("AICAFLOW: ")[1] if core else "no scene_core load after the credits")
    heads = [(int(a), int(b)) for a, b in re.findall(r"head load \d+: (\d+) kept runs freed, heap in use (\d+)",
                                                      "\n".join(off))]
    if len(heads) >= 3:
        first, last = heads[1][1], heads[-1][1]
        check("the Mario head's loads free their runs", all(runs > 0 for runs, _ in heads), f"{[r for r, _ in heads]}")
        check("the heap does not grow over the head loads", last <= first + 128 * 1024,
              f"{', '.join(f'{h // 1024} KB' for _, h in heads)}")
    else:
        check("the Mario head loaded again (attract demos)", False, f"{len(heads)} loads after the credits")
    newfile = after("file A chosen: probe 0")
    check("a new file starts after the credits, with its intro's songs",
          any(re.search(r"song 1[DE] started", l) for l in newfile))
    oom = text.count("Out of memory")
    if profiled:
        print(f"note  {oom} 'Out of memory' (a DC_PROF build is tight at the ending)")
    else:
        check("no allocation failed", oom == 0, f"{oom} 'Out of memory'" if oom else "")

elif variant == 3:
    check("Lakitu's song started", re.search(r"song 22 started", text) is not None and "sequence 22" not in text)
    m = re.search(r"song 22 gain (\d+)/1000", text)
    check("Lakitu's song plays at full gain", m is not None and int(m.group(1)) == 1000,
          f"gain {m.group(1)}/1000" if m else "no gain line")

failed = results.count(False)
print(f"{len(results) - failed} of {len(results)} checks passed")
sys.exit(1 if failed else 0)
