#ifndef SELFTEST_H
#define SELFTEST_H

// DC_SELFTEST=n (Makefile): a console run that plays the game through the real debug menu, with no
// one at the controller, and prints what tools/dc_selftest_check.py checks. The hooks the game
// calls; src/pc/loop/selftest.inc.c has the runs.
#ifdef DC_SELFTEST
#include <PR/ultratypes.h>
#include <PR/os_cont.h>

struct Object;

void selftest_pad(OSContPad *pad);                       // controller_entry_point.c, after the pad
s32 selftest_pick_file(void);                            // file_select.c: nonzero picks file A
void selftest_head(int runsFreed);                       // gd_native_release: a Mario head load
void selftest_instant_warp(s32 area, const s16 *disp);   // level_update.c check_instant_warp
void selftest_object_drawn(const struct Object *obj, const f32 *posInterpolated);   // geo_process_object
void selftest_song(u8 player, u8 seq);                   // sm64_aicaflow.c: a song started
void selftest_song_gain(u8 player, u8 seq, f32 gain);    // sm64_aicaflow.c: its gain set
void selftest_audio_init(void);                          // sm64_aicaflow.c: the capture's time zero
void selftest_at_end(void);                              // tas_slice.c: "The End" waits
#endif

#endif
