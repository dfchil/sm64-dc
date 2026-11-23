/* sfx_test: plays a script of the game's sound calls through the game's own AICAflow layer
 * (src/pc/audio/sm64_aicaflow.c), on the Dreamcast or on the host backend, so the two can be heard
 * and compared sound by sound. tools/aica/sfx_test.py makes the script from a game log
 * (SM64_SFX_LOG) and compares the recordings.
 *
 *   Dreamcast: script and assets from /pc/afx (sfx_test.txt); listen or capture HDMI.
 *   Host:      sfx_test <script> <out.wav>; assets from DC_AICAFLOW_ROOT. The WAV is the AICA's
 *              output in tick time, 1470 samples (44100 / 30) per tick, as SM64_AFX_WAV renders.
 *
 * A script line is "<tick> <op> <args>", ticks ascending; a tick's lines run, then sm64_afx_tick,
 * as the game's audio_signal_game_loop_tick runs update_game_sound, the music, then the tick. The
 * ops are the log's (sm64_aicaflow.c SFXLOG), with floats as their bits in hex:
 *   L level            gCurrLevelNum           Q level        sm64_afx_scene_prepare
 *   N                  sm64_afx_menu_enter     R window gain  sm64_afx_reverb
 *   E on               gDcReverbOn, returns    O mono         sm64_afx_mono
 *   M muted            sm64_afx_mute           A              sm64_afx_stop_all
 *   S ch bits          sm64_afx_sfx_start      X ch           sm64_afx_sfx_stop
 *   F ch ticks         sm64_afx_sfx_fade       H silent       sm64_afx_silence
 *   P ch bits vol pan pitch echo reverb        sm64_afx_sfx_place (reverb: sm64_sound_reverb's value)
 *   Y player seq       sm64_afx_play_sequence  Z player       sm64_afx_music_stop
 *   G player gain      sm64_afx_music_gain     C player mask s0..s15  sm64_afx_music_channels
 *   T text             a mark: printed (and on the console its time), nothing else */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pc/audio/sm64_aicaflow.h"

#ifdef SFX_TEST_HOST
#include <aicaflow/host_audio.h>
#include <sched.h>
#include <unistd.h>
#include "emu/aica.h"
aica_t *afx_host_debug_chip(void);
/* SFX_TEST_REGS=<from>-<to>: each active voice's 18 register words at the ticks in that range. */
static void dump_regs(unsigned long tick) {
    static long from = -1, to = -1;
    if (from < 0) {
        const char *r = getenv("SFX_TEST_REGS");
        if (r == NULL || sscanf(r, "%ld-%ld", &from, &to) != 2) from = to = -2;
    }
    if ((long) tick < from || (long) tick > to) return;
    aica_t *chip = afx_host_debug_chip();
    for (unsigned ch = 0; ch < AICA_VOICES; ch++) {
        if (!chip->voice[ch].active) continue;
        printf("REGS %lu ch%02u", tick, ch);
        for (int i = 0; i < 18; i++) printf(" %04X", chip->reg[ch * 32 + i]);
        printf(" att %.0f feg %.0f\n", chip->voice[ch].att, chip->voice[ch].feg_level);
    }
}
void thd_sleep(int ms) { usleep((useconds_t) ms * 1000u); }
void thd_pass(void) { sched_yield(); }   /* the bank upload's waits */
#else
#include <kos.h>
#endif
#ifndef DC_AICAFLOW_ROOT
#define DC_AICAFLOW_ROOT "/pc/afx"
#endif

s16 gCurrLevelNum = 1;
static u8 sReverb;
u8 sm64_sound_reverb(u32 soundBits, f32 volume, u8 scriptReverb) {
    (void) soundBits;
    (void) volume;
    (void) scriptReverb;
    return sReverb;
}
/* sm64_afx_init asks for preset 0: the script's own R lines set the reverb. */
void sm64_sound_reverb_preset(u8 presetId) {
    (void) presetId;
}

static f32 fbits(const char *hex) {
    u32 bits = (u32) strtoul(hex, NULL, 16);
    f32 value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

static char *read_all(const char *path, u32 *bytes) {
    FILE *f = fopen(path, "rb");
    if (f == NULL) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *data = malloc((size_t) n + 1);
    if (data != NULL && fread(data, 1, (size_t) n, f) != (size_t) n) {
        free(data);
        data = NULL;
    }
    fclose(f);
    if (data != NULL) data[n] = 0;
    *bytes = (u32) n;
    return data;
}

#ifdef SFX_TEST_HOST
static FILE *sWav;
static u32 sWavFrames;
static void wav_header(void) {
    u32 rate = afx_host_audio_rate(), bytes = sWavFrames * 4u, chunk = 36u + bytes, fmt = 16;
    u16 pcm = 1, channels = 2, align = 4, bits = 16;
    u32 byte_rate = rate * 4u;
    fseek(sWav, 0, SEEK_SET);
    fwrite("RIFF", 1, 4, sWav); fwrite(&chunk, 4, 1, sWav); fwrite("WAVEfmt ", 1, 8, sWav);
    fwrite(&fmt, 4, 1, sWav); fwrite(&pcm, 2, 1, sWav); fwrite(&channels, 2, 1, sWav);
    fwrite(&rate, 4, 1, sWav); fwrite(&byte_rate, 4, 1, sWav); fwrite(&align, 2, 1, sWav);
    fwrite(&bits, 2, 1, sWav); fwrite("data", 1, 4, sWav); fwrite(&bytes, 4, 1, sWav);
    fseek(sWav, 0, SEEK_END);
}
/* One tick of output: 44100 / 30 samples. */
static void tick_wait(void) {
    static int16_t buffer[1470 * 2];
    afx_host_audio_render(buffer, 1470);
    fwrite(buffer, 4, 1470, sWav);
    sWavFrames += 1470;
}
static void tick_rebase(void) {}
/* SFX_TEST_SLOW=1: ticks whose calls took 40 ms or more of wall time. With nothing rendering for
 * 50 ms, the host backend runs the chip on to the wall clock and drops what it renders. */
#include <time.h>
static double wall_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}
#else
/* 30 ticks a second from the SH4's clock. After a stall (a scene pack read from /pc) the
 * schedule starts again from now, so the ticks after it keep their spacing. */
static uint64_t sNextUs;
static void tick_rebase(void) {
    sNextUs = timer_us_gettime64();
}
static void tick_wait(void) {
    static u32 sPart;
    sPart = (sPart + 1) % 3;
    sNextUs += sPart ? 33333 : 33334;
    uint64_t now = timer_us_gettime64();
    if (now > sNextUs + 20000) {
        sNextUs = now;
        return;
    }
    while (timer_us_gettime64() < sNextUs) thd_pass();
}
#endif

int main(int argc, char **argv) {
#ifdef SFX_TEST_HOST
    if (argc != 3) {
        fprintf(stderr, "usage: sfx_test script.txt out.wav\n");
        return 2;
    }
    const char *script_path = argv[1];
    sWav = fopen(argv[2], "wb");
    if (sWav == NULL) return 1;
    wav_header();
#else
    (void) argc;
    (void) argv;
    const char *script_path = DC_AICAFLOW_ROOT "/sfx_test.txt";
#endif
    u32 bytes;
    char *script = read_all(script_path, &bytes);
    if (script == NULL) {
        printf("SFXTEST: cannot read %s\n", script_path);
        return 1;
    }
    if (sm64_afx_init()) return 1;
    printf("SFXTEST: start (%lu bytes of script)\n", (unsigned long) bytes);
    tick_rebase();
    u32 tick = 0, lines = 0;
    for (char *line = script; line && *line;) {
        char *next = strchr(line, '\n');
        if (next) *next++ = 0;
        char op[4] = { 0 }, a[18][16];
        unsigned long at = 0;
        int n = 0;
        for (char *field = strtok(line, " \r"); field && n < 20; field = strtok(NULL, " \r"), n++) {
            if (n == 0) at = strtoul(field, NULL, 10);
            else if (n == 1) snprintf(op, sizeof(op), "%s", field);
            else snprintf(a[n - 2], sizeof(a[0]), "%s", field);
        }
        line = next;
        if (n < 2) continue;
        while (tick < at) {
            sm64_afx_tick();
#ifdef SFX_TEST_HOST
            static double sTickBegan;
            double took = wall_ms() - sTickBegan;
            if (sTickBegan > 0 && took >= 40.0 && getenv("SFX_TEST_SLOW")) printf("SFXTEST: tick %lu took %.1f ms\n", (unsigned long) tick, took);
#endif
            tick_wait();
#ifdef SFX_TEST_HOST
            dump_regs(tick);
            sTickBegan = wall_ms();
#endif
            tick++;
        }
        lines++;
        int i0 = n > 2 ? atoi(a[0]) : 0;
        switch (op[0]) {
            case 'L': gCurrLevelNum = (s16) i0; break;
            case 'Q':
                sm64_afx_scene_prepare((s16) i0);
                tick_rebase();
                break;
            case 'N': sm64_afx_menu_enter(); break;
            case 'R': sm64_afx_reverb((u16) i0, (u16) atoi(a[1])); break;
            case 'E': gDcReverbOn = i0; sm64_afx_reverb_returns(); break;
            case 'O': sm64_afx_mono((u8) i0); break;
            case 'M': sm64_afx_mute((u8) i0); break;
            case 'A': sm64_afx_stop_all(); break;
            case 'H': break;   /* Show star's fast-forward silence: not a sound */
            case 'D': break;   /* the game saw a sound end by itself */
            case 'S':
                sm64_afx_sfx_start((u8) i0, (u32) strtoul(a[1], NULL, 16));
                tick_rebase();   /* a sound not in the pack loads from its own files */
                break;
            case 'X': sm64_afx_sfx_stop((u8) i0); break;
            case 'F': sm64_afx_sfx_fade((u8) i0, (u16) atoi(a[1])); break;
            case 'P':
                sReverb = (u8) atoi(a[6]);
                sm64_afx_sfx_place((u8) i0, (u32) strtoul(a[1], NULL, 16), fbits(a[2]), fbits(a[3]), fbits(a[4]),
                                   atoi(a[5]));
                break;
            case 'Y': sm64_afx_play_sequence((u8) i0, (u8) atoi(a[1])); tick_rebase(); break;
            case 'Z': sm64_afx_music_stop((u8) i0); break;
            case 'G': sm64_afx_music_gain((u8) i0, fbits(a[1])); break;
            case 'C': {
                f32 scale[16];
                for (int k = 0; k < 16; k++) scale[k] = fbits(a[2 + k]);
                sm64_afx_music_channels((u8) i0, (u16) strtoul(a[1], NULL, 16), scale);
                break;
            }
            case 'T': printf("SFXTEST: mark %lu %s\n", at, n > 2 ? a[0] : ""); break;
            default: printf("SFXTEST: unknown op %s at tick %lu\n", op, at); break;
        }
    }
    printf("SFXTEST: done, %lu lines, %lu ticks\n", (unsigned long) lines, (unsigned long) tick);
#ifdef SFX_TEST_HOST
    wav_header();
    fclose(sWav);
#endif
    return 0;
}
