// DC_SELFTEST=n: a console run that plays the game by itself through the real debug menu (its rows'
// own callbacks) and a pad of its own, and prints what it sees as SELFTEST lines for
// tools/dc_selftest_check.py. Included at the end of enj_loop.inc.c (the menu's rows are static
// there); the game's hooks are in selftest.h. The probe finds no VMU, so nothing is written to one.
//
//   1  menu: the debug menu open 15 s (DC_PROF: the hang watchdog must not end the run), Save:
//      120 stars without a VMU, Show star from the castle grounds and back, All 120 stars from the
//      intro, then a DDD section through its instant warp (Mario's interpolated frame on the warp).
//   2  ending: Bowser 3, Peach, the credits' song, "The End", TAS replay Off back to the title (the
//      core pack must come back), four minutes of attract demos (each Mario head load's heap), then
//      a new file's intro.
//   3  lakitu: on the title, Lakitu's song (0x22, volume 0 in the game's table) as
//      camera_lakitu.inc.c starts it; then the title's song again.
//
//   gmake TARGET_DC=1 DC_PROF=1 DC_60FPS=1 DC_FSAA=1 DC_AICAFLOW=1 DC_DEBUG_MENU=1 DC_TAS_MENU=1
//         DC_SELFTEST=1 BUILD_DIR_BASE=build/st1 -j10
//   AFX_STAGE=build/afx/stage16b tools/dc_prof_run.zsh build/st1/us_dc/sm64.us.f3dex2e
// (variants 2 and 3 without DC_PROF: the release build's RAM). dc_prof_run.zsh runs the checks.
//
// Pitfalls met making it: in pc_main.c's unit kos.h's START_BUTTON is the Dreamcast's bit (0x0008,
// the N64's C-up), so the pad gets the N64 values written out; "The End" is entered by
// EXIT_AND_EXECUTE, gCurrLevelNum never says LEVEL_ENDING (selftest_at_end does); Lakitu's song
// plays when camera Lakitu comes near Mario at the castle, not in the intro (0x1D, 0x1E).
#include <malloc.h>
#include "game/area.h"
#include "game/level_update.h"
#include "audio/external.h"
#include "game/object_list_processor.h"
#include "level_table.h"
#include "seq_ids.h"
#include "pc/loop/selftest.h"

#define ST(...) do { printf("SELFTEST t=%llu ", (unsigned long long) timer_ms_gettime64()); \
                     printf(__VA_ARGS__); printf("\n"); } while (0)

#define N64_START 0x1000
#define N64_A 0x8000

enum { STM_NONE, STM_SAVE120, STM_SHOW, STM_TAS };

static int sStPhase = -1;
static uint64_t sStSince;         // when the phase began (ms)
static int sStStart;              // Start pressed every 20 pad reads until the file select
static int sStMash;               // A every 20 pad reads: through a letter's and Lakitu's lines
static int sStStick, sStJump;     // pad reads left of stick forward, then of A
static unsigned sStPadReads;
static int sStHeads;              // Mario head loads seen
static uint64_t sStHeadAt;
static int sStWarps;
static u32 sStWarpTimer = 0xFFFFFFFF;
static int sStAtEnd;
static UNUSED int sStShowSeen;
static int sStMenuAction;
static const char *sStMenuTas;    // STM_TAS: the TAS replay entry's label prefix (NULL: Off)
static uint64_t sStMenuOpened;
static u8 sStGainLog[2];          // a song's first gains, per player

static uint64_t st_now(void) {
    return timer_ms_gettime64();
}

static uint64_t st_in(void) {
    return st_now() - sStSince;
}

static void st_phase(int p) {
    sStPhase = p;
    sStSince = st_now();
    ST("phase %d (level %d area %d)", p, gCurrLevelNum, gCurrAreaIndex);
}

static void st_exit(void) {
    ST("done");
#ifdef DC_PROF
    dc_prof_request_exit();
#else
    exit(0);
#endif
}

static enj_menu_row_t *st_row(const char *name) {
    for (int i = 0; i < sDbgMenu.row_count; i++)
        if (strcmp(sDbgRows[i].name, name) == 0) return &sDbgRows[i];
    return NULL;
}

static int st_label(const char *const *labels, int count, const char *prefix) {
    for (int i = 0; i < count; i++)
        if (labels[i] != NULL && strncmp(labels[i], prefix, strlen(prefix)) == 0) return i;
    return -1;
}

// Opened from the game's frame, on the first port with a controller (the run needs one plugged in).
static UNUSED int st_open_menu(int action, const char *tas) {
    enj_ctrlr_state_t **states = enj_ctrl_get_states();
    for (int p = 0; p < 4; p++) {
        if (states[p] == NULL) continue;
        if (!enj_debug_menu_open(states[p])) {
            ST("menu did not open");
            return 0;
        }
        sStMenuAction = action;
        sStMenuTas = tas;
        sStMenuOpened = st_now();
        ST("menu open on port %d", p);
        return 1;
    }
    ST("no controller: the menu cannot open");
    return 0;
}

// Closed as enDjinn closes it for an unplugged controller: its port becomes one without a state,
// and the held back on_change calls and on_close run.
static void st_close_menu(void) {
    enj_ctrlr_state_t **states = enj_ctrl_get_states();
    for (int p = 3; p >= 0; p--) {
        if (states[p] == NULL) {
            sDbgMenu.port = p;
            ST("menu closing after %llu ms", (unsigned long long) (st_now() - sStMenuOpened));
            sStMenuAction = STM_NONE;
            return;
        }
    }
    ST("no empty port to close the menu from");
}

static void st_press_tas(const char *prefix) {
    enj_menu_row_t *row = st_row("TAS replay");
    int i = prefix == NULL ? 0 : st_label(row->choice.labels, row->choice.count, prefix);
    if (i < 0) {
        ST("no TAS entry %s", prefix);
        return;
    }
    sDbgTas = i;
    dbg_tas_changed(row, NULL);
    ST("TAS replay '%s'", row->choice.labels[i]);
    dbg_tas_pressed(row, NULL);
}

// Each frame the menu is open (dbg_menu_behind): the row is set and pressed as A would.
static void selftest_menu_frame(void) {
    uint64_t open = st_now() - sStMenuOpened;
    switch (sStMenuAction) {
        case STM_SAVE120:
            if (open > 15000) {   // over DC_HANG_SECONDS
                sDbgStarSave = 1;
                st_row("Save")->changed = 1;   // apply_on_close: on_change runs as the menu closes
                ST("menu open %llu ms, no hang; Save: 120 stars", (unsigned long long) open);
                st_close_menu();
            }
            break;
        case STM_SHOW:
            if (open > 1500) {
                enj_menu_row_t *row = sDbgShowRow;
                int i = st_label(row->choice.labels, row->choice.count, "Toad");
                sDbgShow = i < 0 ? 0 : i;
                dbg_show_changed(row, NULL);
                ST("Show star '%s'", row->choice.labels[sDbgShow]);
                dbg_show_pressed(row, NULL);
                st_close_menu();
            }
            break;
        case STM_TAS:
            if (open > 1500) {
                st_press_tas(sStMenuTas);
                st_close_menu();
            }
            break;
    }
}

void selftest_pad(OSContPad *pad) {
    sStPadReads++;
    if (sStStart && sStPadReads % 20 < 2) pad->button |= N64_START;
    if (sStMash && sStPadReads % 20 >= 10 && sStPadReads % 20 < 12) pad->button |= N64_A;
    if (sStStick > 0) {
        sStStick--;
        pad->stick_y = 80;
        pad->stick_x = sStStick < 15 ? 40 : 0;
    } else if (sStJump > 0) {
        sStJump--;
        pad->button |= N64_A;
    }
}

s32 selftest_pick_file(void) {
    static uint64_t seen;
    if (seen == 0) {
        seen = st_now();
        sStStart = 0;
        ST("file select");
    }
    if (st_now() - seen > 1500) {
        seen = 0;
        ST("file A chosen: probe %d, file A stars %d", gEepromProbe,
           save_file_get_total_star_count(0, COURSE_MIN - 1, COURSE_MAX - 1));
        return 1;
    }
    return 0;
}

void selftest_head(int runsFreed) {
    struct mallinfo mi = mallinfo();
    sStHeads++;
    sStHeadAt = st_now();
    ST("head load %d: %d kept runs freed, heap in use %u", sStHeads, runsFreed, (unsigned) mi.uordblks);
}

void selftest_instant_warp(s32 area, const s16 *disp) {
    sStWarps++;
    sStWarpTimer = gGlobalTimer;
    ST("instant warp in level %d to area %d, timer %u, displacement %d %d %d", gCurrLevelNum, (int) area,
       (unsigned) gGlobalTimer, disp[0], disp[1], disp[2]);
}

// Mario as drawn on the warp's step (its interpolated frame must not be halfway) and the next.
void selftest_object_drawn(const struct Object *obj, const f32 *posInterpolated) {
    if (obj != gMarioObject || (gGlobalTimer != sStWarpTimer && gGlobalTimer != sStWarpTimer + 1)) {
        return;
    }
    const f32 *pos = obj->header.gfx.pos;
    ST("mario drawn timer %u%s: interpolated %d %d %d, exact %d %d %d, camera skip %d", (unsigned) gGlobalTimer,
       gGlobalTimer == sStWarpTimer ? " (the warp)" : "", (int) posInterpolated[0], (int) posInterpolated[1],
       (int) posInterpolated[2], (int) pos[0], (int) pos[1], (int) pos[2],
       gGlobalTimer == gLakituState.skipCameraInterpolationTimestamp);
}

void selftest_song(u8 player, u8 seq) {
    ST("song %02X started on player %u", seq, player);
    if (player < 2) sStGainLog[player] = 2;
}

void selftest_song_gain(u8 player, u8 seq, f32 gain) {
    if (player < 2 && sStGainLog[player]) {
        sStGainLog[player]--;
        ST("song %02X gain %d/1000", seq, (int) (gain * 1000.0f));
    }
}

void selftest_audio_init(void) {
    ST("aicaflow init (a capture starts here)");
}

void selftest_at_end(void) {
    if (!sStAtEnd) ST("the end screen");
    sStAtEnd = 1;
}

static UNUSED void st_mario(const char *what) {
    ST("%s: Mario at %d %d %d, level %d", what, (int) gMarioState->pos[0], (int) gMarioState->pos[1],
       (int) gMarioState->pos[2], gCurrLevelNum);
}

// Each game frame (enj_frame).
static void selftest_frame(void) {
    if (sStPhase < 0) {
        ST("start: variant %d, probe %d", DC_SELFTEST, gEepromProbe);
        st_phase(0);
    }
#if DC_SELFTEST == 1
    switch (sStPhase) {
        case 0:   // the title: the menu open over the watchdog's limit, then Save: 120 stars
            if (sStHeads >= 1 && st_now() - sStHeadAt > 4000 && st_open_menu(STM_SAVE120, NULL)) st_phase(1);
            break;
        case 1:
            if (st_in() > 3000) {
                ST("after Save: probe %d, file A stars %d", gEepromProbe,
                   save_file_get_total_star_count(0, COURSE_MIN - 1, COURSE_MAX - 1));
                sStStart = 1;
                st_phase(2);
            }
            break;
        case 2:   // file A: the castle grounds, the player's own first level
            if (gCurrLevelNum == LEVEL_CASTLE_GROUNDS && gCurrentArea != NULL) st_phase(3);
            else if (st_in() > 25000) {
                ST("no castle grounds");
                st_phase(10);
            }
            break;
        case 3:   // the player moves (the way back must replay it), then Show star
            if (st_in() > 5000) {
                sStStick = 50;
                sStJump = 4;
                st_phase(4);
            }
            break;
        case 4:
            if (st_in() > 4000) {
                st_mario("Show star pressed");
                if (st_open_menu(STM_SHOW, NULL)) st_phase(5);
            }
            break;
        case 5:
            if (tas_show_active()) sStShowSeen = 1;
            if (sStShowSeen && !tas_show_active() && sStMenuAction == STM_NONE) {
                st_mario("show over");
                st_phase(6);
            } else if (st_in() > 300000) {
                st_phase(6);
            }
            break;
        case 6:   // the whole run from its start: the intro
            if (st_in() > 4000 && st_open_menu(STM_TAS, "All")) st_phase(7);
            break;
        case 7:   // a section through an instant warp
            if (st_in() > 85000 && st_open_menu(STM_TAS, "DDD")) st_phase(8);
            break;
        case 8:
            if ((sStWarps > 0 && gGlobalTimer > sStWarpTimer + 300) || st_in() > 240000) {   // 10 s on
                st_phase(10);
            }
            break;
        case 10:
            st_exit();
            st_phase(11);
            break;
    }
#elif DC_SELFTEST == 2
    switch (sStPhase) {
        case 0:   // at the title: Bowser 3, from the file's first level
            if (sStHeads >= 1 && st_now() - sStHeadAt > 4000 && st_open_menu(STM_TAS, "Bowser 3")) st_phase(1);
            break;
        case 1:
            if (st_in() > 3000) {
                sStStart = 1;
                st_phase(2);
            }
            break;
        case 2:   // the fight, Peach, the credits, "The End"
            if (sStAtEnd) st_phase(3);
            else if (st_in() > 900000) st_phase(7);
            break;
        case 3:   // TAS replay Off: the title, as after a whole run
            if (st_in() > 12000 && st_open_menu(STM_TAS, NULL)) st_phase(4);
            break;
        case 4:   // the attract demos: Mario head loads
            if (st_in() > 240000) {
                sStStart = 1;
                st_phase(5);
            }
            break;
        case 5:   // a new file after the credits: the intro
            if (gCurrLevelNum == LEVEL_CASTLE_GROUNDS && gCurrentArea != NULL) {
                sStMash = 1;
                st_phase(6);
            } else if (st_in() > 60000) {
                st_phase(7);
            }
            break;
        case 6:
            if (st_in() > 45000) {
                sStMash = 0;
                st_phase(7);
            }
            break;
        case 7:
            st_exit();
            st_phase(8);
            break;
    }
#elif DC_SELFTEST == 3
    switch (sStPhase) {
        case 0:
            if (sStHeads >= 1 && st_now() - sStHeadAt > 6000) {
                play_music(SEQ_PLAYER_LEVEL, SEQUENCE_ARGS(15, SEQ_EVENT_CUTSCENE_LAKITU), 0);
                st_phase(1);
            }
            break;
        case 1:
            if (st_in() > 12000) {
                play_music(SEQ_PLAYER_LEVEL, SEQUENCE_ARGS(15, SEQ_MENU_TITLE_SCREEN), 0);
                st_phase(2);
            }
            break;
        case 2:
            if (st_in() > 6000) {
                st_exit();
                st_phase(3);
            }
            break;
    }
#else
#error "DC_SELFTEST is 1, 2 or 3"
#endif
}
