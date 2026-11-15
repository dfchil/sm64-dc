// pc-endjinn host build only (pc_endjinn.mk): the main loop that src/pc/pc_main.c is on the
// Dreamcast. No vblank interrupt, audio thread or MMU here.
//
// Environment:
//   SM64_HEADLESS=1   no window and no rendering: the game logic runs uncapped, as fast as it can
//   SM64_TAS=<file>   play a Mupen64 movie instead of the controller (controller_entry_point.c)
//   SM64_TRACE=<file> with a movie: one line per movie sample, the state the game reads it in
//                     (tools/tasref compares it with Mupen64Plus running the N64 game)
//   SM64_LOG_EVERY=n  TASLOG period in game frames (default 300)
//   SM64_MAX_FRAMES=n stop after n game frames (default: 600 frames after a movie ends; none without)
//   SM64_UNCAPPED=1   windowed: no 60 Hz pacing
//   SM64_AFX_WAV=<file.wav> DC_AICAFLOW, headless: the sound to a WAV, in game time
//   SM64_SCREENSHOT=<file.ppm> SM64_SCREENSHOT_AT=n  windowed: capture game frame n (pc_endjinn/capture.h)
//   SM64_MENU_AT=n    windowed, a check of the debug menu: open it after game frame n, capture it
//                     to SM64_SCREENSHOT a few frames later, and end the run
//   SM64_TAS_PLAY=n[@f], SM64_LEVEL_PLAY=n[@f]   DC_TAS_MENU, windowed: at game frame f (default
//                     the start), what A on entry n of the menu's TAS replay or Level select row
//                     does. With SM64_TAS the movie plays from power-on until then.
//   SM64_SHOW_AT=n    DC_TAS_MENU, windowed: at game frame n, A on Show star (its selected star)
//
// Windowed, the native build (DC_ENJ_LOOP, pc_endjinn.mk) runs the Dreamcast's frame loop:
// enDjinn's enj_state_run with the game as a mode and the debug menu over it
// (src/pc/loop/enj_loop.inc.c). M opens the menu, as both triggers and Up+X+Y do on a
// controller. Headless, and in the browser, the plain loops below run instead.
//
// Every 300 game frames (SM64_LOG_EVERY) and on every level or area change it prints a TASLOG line (a game frame is
// one game loop iteration, i.e. one controller read, i.e. one movie sample).
#include <stdio.h>
#ifdef __APPLE__
#include <mach-o/getsect.h>
#include <mach-o/ldsyms.h>
#endif
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#else
#define EMSCRIPTEN_KEEPALIVE   // WEB_TAS_ONLY's page calls, built natively for a headless test
#endif
#include <stdlib.h>
#include <string.h>

#include "sm64.h"
#include "game/memory.h"
#include "game/area.h"
#include "game/level_update.h"
#include "game/game_init.h"
#include "game/camera.h"
#include "game/tas_trace.h"
#include "game/object_list_processor.h"
#include "object_fields.h"
#include "audio/external.h"
#include "platform_info.h"

#include "pc/gfx/gfx_pc.h"
#include "pc/audio/audio_api.h"
#include "pc/audio/audio_null.h"
#include "pc/configfile.h"
#include "pc/dc_video_options.h"

#include <kos.h>
#include <pc_endjinn/capture.h>
#if DC_ENJ_LOOP
#include <SDL.h>
#include <enDjinn/enj_ctrl.h>
#include <enDjinn/enj_mode.h>
#include <enDjinn/enj_render.h>
#include <enDjinn/enj_state.h>
#if DC_DEBUG_MENU
#include <enDjinn/enj_debug_menu.h>
#endif
#undef bool
#undef true
#undef false
#define bool uint8_t
#define false 0
#define true 1
#include "pc/dc_prof.h"
#include "pc/dc_overlay.h"
#ifdef DC_TAS_MENU
#include "game/tas_slice.h"
#endif
#endif

// ---- what src/pc/pc_main.c defines on the Dreamcast ----
uint64_t gSysFrameCount = 0;
OSMesg D_80339BEC;
OSMesgQueue gSIEventMesgQueue;
s8 gResetTimer;
s8 D_8032C648;
s8 gDebugLevelSelect;
s8 gShowProfiler;
s8 gShowDebugText;
void *main_pc_pool = NULL;
void *main_pc_pool_gd = NULL;
int gDcFrameMode = DC_FRAME_MODE;

extern void thread5_game_loop(void *arg);
extern void game_loop_one_iteration(void);
extern void create_next_audio_buffer(s16 *samplesL, s16 *samplesR, u32 num_samples);
extern s32 mtx_patch_interpolated(void);
extern unsigned int dc_tas_frame(void);
extern unsigned int dc_tas_samples(void);

static int sHeadless;
static uint64_t sGameFrames;
#if DC_ENJ_LOOP
static int sFrameQueued;   // send_display_list ran in this frame (src/pc/loop/enj_loop.inc.c)
#endif

void dispatch_audio_sptask(UNUSED struct SPTask *spTask) {
}

void set_vblank_handler(UNUSED s32 index, UNUSED struct VblankHandler *handler, UNUSED OSMesgQueue *queue,
                        UNUSED OSMesg *msg) {
}

void send_display_list(struct SPTask *spTask) {
#ifdef DC_TAS_MENU
    extern s32 tas_show_fast(void);
    extern s32 mtx_patch_interpolated(void);
    if (tas_show_fast()) {   // Show star's way back: the steps run, nothing is drawn
        mtx_patch_interpolated();   // empties its table, which points into this display list
        return;
    }
#endif
#if DC_ENJ_LOOP
    sFrameQueued = 1;
#endif
    if (sHeadless || gDcFrameMode == DC_FRAME_MODE_30) {
        // The exact matrices now (and the table emptied: it points into this display list).
        mtx_patch_interpolated();
    }
    if (!sHeadless) {
        gfx_run((Gfx *) spTask->task.t.data_ptr);
    }
}

// The credits sync the cake to the music in wall-clock time (mario_actions_cutscene.c). Here the
// clock is the game's: 30 frames a second, so a run is the same however fast it goes.
u64 pc_realtime_us(void) {
    return sGameFrames * 1000000ull / 30u;
}

static void taslog(void) {
    struct MarioState *m = gMarioState;
    printf("TASLOG frame=%llu level=%d area=%d stars=%d pos=%.3f,%.3f,%.3f action=0x%08X\n",
           (unsigned long long) sGameFrames, gCurrLevelNum, gCurrAreaIndex, m->numStars, m->pos[0], m->pos[1],
           m->pos[2], (unsigned) m->action);
    fflush(stdout);
}

// SM64_TRACE: at each movie sample, before the game frame that reads it. Floats as their bits,
// so the comparison with tools/tasref's trace of the N64 game is exact.
static FILE *sTrace;

void pc_tas_trace(unsigned int sample) {
    if (sTrace == NULL) {
        return;
    }
    // SM64_DUMP_AT=n[,n...]: gLakituState at those samples (sm64_lakitu_<n>.bin), to compare with
    // an N64 RAM dump (tools/tasref, TASREF_DUMP_AT).
    for (const char *at = getenv("SM64_DUMP_AT"); at != NULL && *at;) {
        char *end;
        if (strtoul(at, &end, 10) == sample) {
            extern struct LakituState gLakituState;
            char name[64];
            snprintf(name, sizeof(name), "sm64_lakitu_%u.bin", sample);
            FILE *f = fopen(name, "wb");
            if (f != NULL) {
                fwrite(&gLakituState, 1, 0xC0, f);
                fclose(f);
            }
        }
        at = *end == ',' ? end + 1 : NULL;
    }
    // SM64_DUMP_GLOBALS_AT=n: the executable's whole __DATA segment (every global and static) to
    // sm64_globals_<n>.bin, to find what differs between two runs at one sample (a slice replay
    // against the full movie): tools/tasref/diff_globals.py maps the bytes to symbols.
#ifdef __APPLE__
    const char *globalsAt = getenv("SM64_DUMP_GLOBALS_AT");
    if (globalsAt != NULL && (unsigned) atoi(globalsAt) == sample) {
        unsigned long size;
        uint8_t *data = getsegmentdata(&_mh_execute_header, "__DATA", &size);
        char name[64];
        snprintf(name, sizeof(name), "sm64_globals_%u.bin", sample);
        FILE *f = fopen(name, "wb");
        if (f != NULL && data != NULL) {
            fwrite(data, 1, size, f);
            fclose(f);
        }
    }
#endif
    // SM64_DUMP_OBJS_AT=n: every active object at sample n to sm64_objs_<n>.txt (pool slot,
    // behavior as an offset from bhvMario, action, timer, position, the first raw fields).
    const char *objsAt = getenv("SM64_DUMP_OBJS_AT");
    if (objsAt != NULL && (unsigned) atoi(objsAt) == sample) {
        extern struct Object gObjectPool[];
        extern const BehaviorScript bhvMario[];
        char name[64];
        snprintf(name, sizeof(name), "sm64_objs_%u.txt", sample);
        FILE *f = fopen(name, "w");
        for (int i = 0; f != NULL && i < OBJECT_POOL_CAPACITY; i++) {
            struct Object *o = &gObjectPool[i];
            if (!(o->activeFlags & ACTIVE_FLAG_ACTIVE)) {
                continue;
            }
            fprintf(f, "beh %+ld act %d timer %d pos %.3f %.3f %.3f raw", (long) ((const char *) o->behavior - (const char *) bhvMario),
                    o->oAction, o->oTimer, o->oPosX, o->oPosY, o->oPosZ);
            for (int k = 0x1B; k < 0x22; k++) {
                fprintf(f, " %08x", (unsigned) o->rawData.asS32[k]);
            }
            fprintf(f, " slot %d\n", i);
        }
        if (f != NULL) {
            fclose(f);
        }
    }
    char line[256];
    tas_trace_line(line, sizeof(line), sample);
    fprintf(sTrace, "%s\n", line);
}

static uint64_t env_u64(const char *name, uint64_t def) {
    const char *v = getenv(name);
    return v != NULL && *v ? strtoull(v, NULL, 0) : def;
}

#define POOL_SIZE DOUBLE_SIZE_ON_64_BIT(0x165000 + 0x70800)
static u8 sPool[POOL_SIZE] __attribute__((aligned(16384)));

static s16 sAudioBuffer[2][448 * 2 * 2 * 3];

// One audio update per game frame: the sequences and the game's sound requests advance (heard
// nowhere: audio_null). DC_AICAFLOW: no sequencer; the game loop's tick (audio_signal_game_loop_tick)
// already ran the sounds, and AICAflow's host backend is heard through enDjinn's audio output.
#if defined(DC_AICAFLOW) && !defined(__EMSCRIPTEN__)
#include <aicaflow/host_audio.h>
// SM64_AFX_WAV=<file.wav>, headless: the AICA's output to a WAV, one game frame's share (44100/30
// samples) after each game frame, so the sound keeps to the game however fast it runs.
static FILE *sAfxWav;
static uint32_t sAfxWavFrames, sAfxWavRest;

static void afx_wav_header(void) {
    uint32_t rate = afx_host_audio_rate(), bytes = sAfxWavFrames * 4u, chunk = 36u + bytes, fmt = 16;
    uint16_t pcm = 1, channels = 2, align = 4, bits = 16;
    uint32_t byte_rate = rate * 4u;
    fseek(sAfxWav, 0, SEEK_SET);
    fwrite("RIFF", 1, 4, sAfxWav); fwrite(&chunk, 4, 1, sAfxWav); fwrite("WAVEfmt ", 1, 8, sAfxWav);
    fwrite(&fmt, 4, 1, sAfxWav); fwrite(&pcm, 2, 1, sAfxWav); fwrite(&channels, 2, 1, sAfxWav);
    fwrite(&rate, 4, 1, sAfxWav); fwrite(&byte_rate, 4, 1, sAfxWav); fwrite(&align, 2, 1, sAfxWav);
    fwrite(&bits, 2, 1, sAfxWav); fwrite("data", 1, 4, sAfxWav); fwrite(&bytes, 4, 1, sAfxWav);
    fseek(sAfxWav, 0, SEEK_END);
}

static void afx_wav_close(void) {
    afx_wav_header();
    fclose(sAfxWav);
}

static void afx_wav_frame(void) {
    static int opened;
    static int16_t buffer[2 * 2048];
    if (!opened) {
        const char *path = getenv("SM64_AFX_WAV");
        opened = 1;
        if (sHeadless && path != NULL && *path && (sAfxWav = fopen(path, "wb")) != NULL) {
            afx_wav_header();
            atexit(afx_wav_close);
        }
    }
    if (sAfxWav == NULL) return;
    uint32_t total = afx_host_audio_rate() + sAfxWavRest;
    uint32_t n = total / 30u;
    sAfxWavRest = total % 30u;
    afx_host_audio_render(buffer, n);
    fwrite(buffer, 4, n, sAfxWav);
    sAfxWavFrames += n;
}
#endif

static void host_audio_frame(void) {
#ifndef DC_AICAFLOW
    create_next_audio_buffer(sAudioBuffer[0], sAudioBuffer[1], 448);
#elif !defined(__EMSCRIPTEN__)
    afx_wav_frame();
#endif
}

#ifdef __EMSCRIPTEN__
// The browser calls web_frame once per display refresh (requestAnimationFrame) and the page must
// return to it to present: no loop of our own. A 60 Hz clock stands in for the Dreamcast's vblank:
// a refresh that comes before the next field does nothing (the canvas keeps the last frame), so a
// 120 Hz display runs the game at the same speed. Fields alternate as in the native loop below: a
// game step (drawn with matrices interpolated halfway from the last step), then the exact frame.
static int sExactNext;
static uint64_t sNextField;

static void web_field(void) {
    if (sExactNext) {
        sExactNext = 0;
        if (mtx_patch_interpolated()) {
            gfx_start_frame();
            gfx_run((Gfx *) gGfxSPTask->task.t.data_ptr);
            gfx_end_frame();
        }
        return;
    }
    gfx_start_frame();
    game_loop_one_iteration();
    gfx_end_frame();
    host_audio_frame();
    sGameFrames++;
    gSysFrameCount++;
    // TASLOG as the native loop: every 300 game frames and on each level or area change, to
    // compare a browser run with a native one (the page's console).
    static s16 sLastLevel = -1, sLastArea = -1;
    if (sGameFrames % 300 == 0 || gCurrLevelNum != sLastLevel || gCurrAreaIndex != sLastArea) {
        taslog();
        sLastLevel = gCurrLevelNum;
        sLastArea = gCurrAreaIndex;
    }
    // DC_FRAME_MODE_30: the second field shows the same frame.
    sExactNext = !gResetTimer;
}

static void web_frame(void) {
    static int sUncapped = -1;
    if (sUncapped < 0) sUncapped = getenv("SM64_UNCAPPED") != NULL && atoi(getenv("SM64_UNCAPPED")) != 0;
    const uint64_t field = 1000000000ull / 60u;
    uint64_t t = timer_ns_gettime64();
    if (!sUncapped) {
        if (sNextField == 0 || t > sNextField + 4 * field) sNextField = t;
        // 40% of a field early still counts: refresh times jitter around 1/60 s.
        if (t + field * 2 / 5 < sNextField) return;
        sNextField += field;
    }
    if (gDcFrameMode == DC_FRAME_MODE_30 && sExactNext) {
        sExactNext = 0;
        return;
    }
    web_field();
}
#endif

#if DC_ENJ_LOOP
// The Dreamcast's frame loop and debug menu (src/pc/loop/enj_loop.inc.c), with the host's own work at
// each game step and each frame.
extern unsigned int gfx_dc_vbl_late;   // gfx_pc_endjinn.c: frames presented after their 1/60 s

// DC_FRAME_MODE_60_DROP: the step's interpolated frame missed its 1/60 s.
static int first_frame_late(unsigned int late_before) {
    return gfx_dc_vbl_late != late_before;
}

static const char *sHostShot;
static uint64_t sHostShotAt, sHostMaxFrames, sHostLogEvery = 300, sHostMenuAt;
static int sHostMenuShown = -1;   // SM64_MENU_AT: frames shown since it opened the menu

static void host_frame_step(void) {
    static s16 sLastLevel = -1, sLastArea = -1;
    extern int gTasSlicesDone;
    host_audio_frame();
    sGameFrames++;
    if (sGameFrames % sHostLogEvery == 0 || gCurrLevelNum != sLastLevel || gCurrAreaIndex != sLastArea) {
        taslog();
        sLastLevel = gCurrLevelNum;
        sLastArea = gCurrAreaIndex;
    }
    if (sHostShot != NULL && sGameFrames == sHostShotAt) {
        enj_pc_capture_next_frame(sHostShot);
    }
    if ((sHostMaxFrames != 0 && sGameFrames >= sHostMaxFrames) || gTasSlicesDone) {
        enj_state_flag_shutdown(NULL);
    }
}

#ifdef WEB_TAS_ONLY
// web_endjinn.mk WEB_TAS_ONLY: the page's Previous, Next and section list (web_tas_shell.html). A
// press waits for the next frame; a section starts from a running level (not the title, a loading
// one or the end screen). Previous within its first 3 seconds goes to the section before, else to
// its start.
static int sWebStep;
static int sWebGoto = -1;

EMSCRIPTEN_KEEPALIVE void web_tas_step(int direction) {
    sWebStep = direction;
}

EMSCRIPTEN_KEEPALIVE void web_tas_goto(int k) {
    sWebGoto = k;
}

// Every section, for the page's list, as JSON: label, course and stars, start (movie seconds).
EMSCRIPTEN_KEEPALIVE const char *web_tas_sections(void) {
    static char *text;
    if (text == NULL) {
        size_t room = (size_t) tas_section_count() * 192 + 8, n = 0;
        text = malloc(room);
        if (text == NULL) {
            return "[]";
        }
        n += (size_t) snprintf(text + n, room - n, "[");
        for (s32 k = 0; k < tas_section_count() && n + 192 < room; k++) {
            char title[128], quoted[160];
            size_t q = 0;
            tas_section_title(k, title, sizeof(title));
            for (const char *c = title; *c && q + 3 < sizeof(quoted); c++) {
                if (*c == '"' || *c == '\\') quoted[q++] = '\\';
                quoted[q++] = (unsigned char) *c < 0x20 ? ' ' : *c;
            }
            quoted[q] = '\0';
            n += (size_t) snprintf(text + n, room - n, "%s{\"label\":\"%s\",\"title\":\"%s\",\"t\":%u}",
                                   k ? "," : "", tas_section_label(k), quoted, tas_section_sample(k) / 30u);
        }
        snprintf(text + n, room - n, "]");
    }
    return text;
}

// For the page, as JSON: whether the buttons work now, the section (0-based, -1 before the first),
// how many there are, its label, and the movie's time in seconds.
EMSCRIPTEN_KEEPALIVE const char *web_tas_status(void) {
    static char text[160];
    s32 k = tas_section_now();
    snprintf(text, sizeof(text), "{\"ready\":%d,\"k\":%d,\"n\":%d,\"label\":\"%s\",\"t\":%u}",
             (int) tas_menu_in_level(), (int) k, (int) tas_section_count(), tas_section_label(k),
             dc_tas_frame() / 30u);
    return text;
}

static void web_tas_apply(void) {
    int direction = sWebStep, chosen = sWebGoto;
    sWebStep = 0;
    sWebGoto = -1;
    if ((direction == 0 && chosen < 0) || !tas_menu_in_level()) {
        return;
    }
    s32 k = tas_section_now(), to;
    if (chosen >= 0) {
        to = chosen;
    } else if (direction < 0) {
        to = k >= 0 && dc_tas_frame() > tas_section_sample(k) + 90 ? k : k - 1;
    } else {
        to = k + 1;
    }
    if (to < 0) {
        to = 0;
    }
    if (to < tas_section_count()) {
        printf("TAS: section %d of %d, %s\n", (int) to + 1, (int) tas_section_count(), tas_section_label(to));
        tas_section_play(to);
    }
}
#endif

static void host_frame_begin(void) {
#ifdef WEB_TAS_ONLY
    web_tas_apply();
    return;   // no menu, no test switches: the page plays the movie
#endif
    enj_ctrlr_state_t *port_a = enj_ctrl_get_states()[0];
    if (port_a == NULL) {
        return;
    }
#ifndef __EMSCRIPTEN__   // in a page, Escape leaves full screen and the game goes on
    // Escape or closing the window hold A+B+X+Y+Start on port A (enDjinn's host input), the soft
    // reset that ends a host program. The game's mode takes no soft reset, so it ends here.
    if (enj_ctrlr_button_combo_raw(port_a->button.raw, enj_state_get()->exit_pattern)) {
        enj_state_flag_shutdown(NULL);
        return;
    }
#endif
#ifdef DC_TAS_MENU
    // The test switches: the menu's rows without the menu.
    static int sTestDone;
    if (!sTestDone) {
        const char *tas = getenv("SM64_TAS_PLAY"), *level = getenv("SM64_LEVEL_PLAY");
        const char *v = tas != NULL ? tas : level;
        const char *at = v != NULL ? strchr(v, '@') : NULL;
        if (v == NULL) {
            sTestDone = 1;
        } else if (sGameFrames >= (at != NULL ? strtoull(at + 1, NULL, 0) : 0)) {
            sTestDone = 1;
            printf("MENU TEST at frame %llu: %s %d\n", (unsigned long long) sGameFrames,
                   tas != NULL ? "TAS replay" : "Level select", atoi(v));
            if (tas != NULL) {
                tas_menu_start(atoi(v));
            } else {
                tas_level_start(atoi(v));
            }
        }
    }
    static uint64_t sShowAt = ~0ull;
    if (sShowAt == ~0ull) {
        sShowAt = env_u64("SM64_SHOW_AT", 0);
    }
    if (sShowAt != 0 && sGameFrames >= sShowAt) {
        s32 count, selected;
        const char *const *labels = tas_show_labels(&count, &selected);
        printf("SHOW TEST at frame %llu: %s (%d of %d): %s\n", (unsigned long long) sGameFrames,
               labels[selected], (int) selected + 1, (int) count, tas_show_help(selected));
        tas_show_start(selected);
        sShowAt = 0;
    }
#endif
#if DC_DEBUG_MENU
    if (sHostMenuAt != 0 && sGameFrames == sHostMenuAt && sHostMenuShown < 0 && enj_debug_menu_open(port_a)) {
        sHostMenuShown = 0;
    }
    // M opens the debug menu, as holding both triggers and pressing Up+X+Y does.
    static int sMenuKeyDown;
    const Uint8 *keys = SDL_GetKeyboardState(NULL);
    const int down = keys != NULL && keys[SDL_SCANCODE_M];
    if (down && !sMenuKeyDown) {
        enj_debug_menu_open(port_a);
    }
    sMenuKeyDown = down;
#endif
}

// SM64_MENU_AT: the menu, captured once it has drawn a few frames, ends the run.
static void host_frame_shown(void) {
    if (sHostMenuShown < 0) {
        return;
    }
    sHostMenuShown++;
    if (sHostMenuShown == 8 && sHostShot != NULL) {
        enj_pc_capture_next_frame(sHostShot);
    } else if (sHostMenuShown == 12) {
        enj_state_flag_shutdown(NULL);
    }
}

#define ENJ_HOST_FRAME_SHOWN host_frame_shown
#define ENJ_HOST_FRAME_STEP host_frame_step
#define ENJ_HOST_FRAME_BEGIN host_frame_begin
#include "pc/loop/enj_loop.inc.c"
#endif

int main(UNUSED int argc, UNUSED char *argv[]) {
    sHeadless = env_u64("SM64_HEADLESS", 0) != 0;
    const char *shot = getenv("SM64_SCREENSHOT");
    uint64_t shotAt = env_u64("SM64_SCREENSHOT_AT", 300);

    main_pc_pool = sPool;
    main_pc_pool_gd = sPool + DOUBLE_SIZE_ON_64_BIT(0x165000);
    main_pool_init(sPool, sPool + sizeof(sPool));
    gEffectsMemoryPool = mem_pool_init(0x4000, MEMORY_POOL_LEFT);

    configfile_load("sm64config.txt");
    if (getenv("SM64_TRACE") != NULL) {
        sTrace = fopen(getenv("SM64_TRACE"), "w");
    }

    if (!sHeadless) {
        extern struct GfxRenderingAPI gfx_pvr_api;
        extern struct GfxWindowManagerAPI gfx_pc_endjinn_wm;
        gfx_init(&gfx_pc_endjinn_wm, &gfx_pvr_api, "Super Mario 64", false);
    }

    audio_init();
    sound_init();
#ifdef DC_AICAFLOW
    // The music and sounds as AICAflow flows (src/pc/audio/sm64_aicaflow.c), as on the Dreamcast.
    {
        extern int sm64_afx_init(void);
        sm64_afx_init();
    }
#endif
    thread5_game_loop(NULL);

#ifdef __EMSCRIPTEN__
#if DC_ENJ_LOOP
    enj_loop_run();   // the browser's animation frames, paced to 60 a second by enDjinn
#else
    emscripten_set_main_loop(web_frame, 0, 1);
#endif
    return 0;
#endif
    uint64_t maxFrames = env_u64("SM64_MAX_FRAMES", 0);
    if (maxFrames == 0 && dc_tas_samples() != 0) {
        maxFrames = dc_tas_samples() + 600;
    }
    uint64_t logEvery = env_u64("SM64_LOG_EVERY", 300);
    if (logEvery == 0) logEvery = 300;
    s16 lastLevel = -1, lastArea = -1;
    uint64_t t0 = timer_ns_gettime64();

#if DC_ENJ_LOOP
    if (!sHeadless) {
        sHostShot = shot;
        sHostShotAt = shotAt;
        sHostMaxFrames = maxFrames;
        sHostLogEvery = logEvery;
        sHostMenuAt = env_u64("SM64_MENU_AT", 0);
        if (sHostMenuAt != 0) {
            sHostShotAt = 0;   // the screenshot is the menu's
        }
        enj_loop_run();   // until the run ends, or Escape
    }
    for (; sHeadless;) {
#else
    for (;;) {
#endif
        if (!sHeadless) gfx_start_frame();
        game_loop_one_iteration();
        if (!sHeadless) gfx_end_frame();
        host_audio_frame();
        sGameFrames++;
        gSysFrameCount++;

        if (sGameFrames % logEvery == 0 || gCurrLevelNum != lastLevel || gCurrAreaIndex != lastArea) {
            taslog();
            lastLevel = gCurrLevelNum;
            lastArea = gCurrAreaIndex;
        }
        if (!sHeadless && shot != NULL && sGameFrames == shotAt) {
            enj_pc_capture_next_frame(shot);
        }
        if (!sHeadless && gDcFrameMode != DC_FRAME_MODE_30 && !gResetTimer) {
            // 60 fps over the 30 Hz logic, as pc_main.c: the frame just drawn had matrices
            // interpolated halfway from the last step; patch the exact ones in and draw again.
            if (mtx_patch_interpolated()) {
                gfx_start_frame();
                gfx_run((Gfx *) gGfxSPTask->task.t.data_ptr);
                gfx_end_frame();
            } else {
                extern void gfx_pc_endjinn_hold_frame(void);
                gfx_pc_endjinn_hold_frame();
            }
        }
        extern int gTasSlicesDone;
        if ((maxFrames != 0 && sGameFrames >= maxFrames) || gTasSlicesDone) {
            break;
        }
    }
    if (sTrace != NULL) {
        fclose(sTrace);
    }
    uint64_t ns = timer_ns_gettime64() - t0;
    taslog();
    printf("HOST: %llu game frames in %.2f s (%.0f frames/s), movie at sample %u of %u\n",
           (unsigned long long) sGameFrames, ns / 1e9, sGameFrames / (ns / 1e9), dc_tas_frame(), dc_tas_samples());
    return 0;
}
