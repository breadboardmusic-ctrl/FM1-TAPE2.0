/* SPDX-License-Identifier: GPL-3.0-only */
/* TAPES: sine waves or samples on the keys, a reverb and a delay on the FX button. An FM-1 firmware on Dinghy's platform.
 *
 *   keys        play, 5 notes at once; they go out over USB-MIDI too
 *   OCT- OCT+   the octave; both together: every note off
 *               on a SEQ page with REC off: the loop shown, an octave. SCALE page: ROOT transposes the keys and the loops
 *               that FOLLOW it (PRESETS picks a loop, SEL ticks it). ALGORITHM: ROOT FROM, a loop whose notes move the
 *               rest while it plays. Sound page, KNOB 4: the arpeggio's notes move too
 *   HOME        the MIXER page: the volume of each of the four loops
 *               again, the PROJECTS page: PRESETS or KNOB 1 pick one, SEL loads it, EDIT deletes it; INIT is the empty one
 *               once more, the keys (the page at power-on): PRESETS picks their sound, the sine or a sample (sample.h); KNOB 1 BEND, 2 MOD, 3 VOLUME
 *   ENV         the ENVELOPE of a track (the keys or a loop; PRESETS: another): ATTACK, DECAY, SUSTAIN, RELEASE
 *               again, its FILTER: TYPE (or ALGORITHM) off, low, high, band pass; CUTOFF, RESO
 *   LFO         the LFO of a track (again, the next track's; PRESETS too): RATE, DEPTH, WAVE, TO: pitch, volume, pan, cutoff, reso.
 *               ALGORITHM: RATE in Hz, or a note division at BPM, in step with PLAY
 *   ARP         the arpeggio of what the keys (and MIDI in) hold: MODE up, down, up and down, 2UP1DN, SKIP, WALK, random; RATE, RANGE, GATE. Again: on, off;
 *               SEL: HOLD. It keeps the beat of the loops while they run, else it starts with the first key. LIVE REC writes what it plays
 *   FX          the effects, in the order the sound goes through them, which is the user's (GLO, FX ORDER). As it comes: BIT + SAMPLE RATE: BITS, RATE; again, DRIVE: DRIVE, SATUR, TONE
 *               again, EQ: FREQ, GAIN, Q of a BAND (PRESETS too), four of them; ALGORITHM its type: bell, low shelf, high shelf
 *               again, the REVERB page: MIX, SIZE, DAMP, PREDELAY; ALGORITHM the type: room, hall, plate, shimmer; again, the DELAY page: MIX, TIME, REPEATS, WIDTH. MIX at 0 is off
 *               again, TAPE SIMULATION: HISS, EQ, FLUTTER, NOISE; all at 0 is off
 *   GLO         the GLOBAL page: BPM, DLY SYNC, CLICK and SWING (the loops' and the arpeggio's). With SYNC on, the delay's TIME is a note division, 1/32 to 1/2
 *               again, the SCALE page: SCALE and ROOT for the keys (one outside plays the nearest note in it) and the NOTE
 *               knob; CLOCK and NOTES: MIDI in, out, both or off. MIDI in plays as it comes, whatever the scale
 *               once more, BEND + MOD: how far BEND goes, whether it goes back on its own, what the mod wheel moves and by how much
 *               a fourth time, FX ORDER: KNOB 1 (or PRESETS) picks an effect, KNOB 2 moves it in the chain, KNOB 3 (or EDIT) ticks it, 5 of the 6 at most;
 *               FX goes round the ticked ones, the others take no time. SEL: as it came
 *   SEQ         SEQ 1; again, SEQ 2, 3, 4: four loops of 16 steps, a sixteenth each at BPM. KNOB 1 STEP, 2 NOTE, 3 LAST, 4 PAN;
 *               SELECT how many of its steps play, 1 to 16; ALGORITHM its speed, 1/4x to 2x; PRESETS its own sound, the sine or a sample, which the keys play too while REC is on.
 *               LAST is the length of the last step that plays: where the two differ, the loops drift apart a little every time round
 *     REC       STEP REC: the keys held together, up to 4, are written in the step; letting them go goes to the next
 *               again, LIVE REC: the loops play and each note goes to the nearest step, as long as it was held, with what is
 *               there already; CLICK on the GLOBAL page is the beat of this loop's steps, higher on step 1. A third time: off
 *     EDIT      empties the step and goes to the next; in LIVE REC, the steps that pass while it is held
 *     SEL       asks whether to copy this loop (notes, length, speed) to the next one (PRESETS: to another): OCT- no, OCT+ yes
 *   PLAY        starts all the loops together, from step 1; again, stops them
 *   top right   CPU: how much of its time the sound takes, the busiest block of the last half second (~: a guess, in the browser).
 *               Near its limit the loops' quietest notes give way, never the keys', and it says CPU MAX
 *   SAVE        asks for a name: the 27 keys type A to Z and a space, KNOB 1 the place, KNOB 2 the letter, EDIT erases one; SAVE
 *               again keeps the project in the flash (8 of them), HOME does not. While something sounds it waits, as the flash
 *               stops the sound
 *   lights      a button is lit where it does something on this page, dark where not; PLAY, REC and SAVE blink while they run or wait
 *   MIDI in     notes with velocity, pitch bend, sustain, volume (CC 7), all notes off; USB or the TRS jack
 *
 * A power-on shows a tape loop going round a room for four seconds (splash_room.h), the keys already playing, and starts from the project saved last, or from the values in `par`.
 * Integers only: the chip has no FPU (docs/RULES.md). tests/host.c runs this file on a computer. */
#include <stdint.h>
#define APP_NAME "TAPES"
#define STORE_MAGIC 0x454E4953u                 /* "SINE", the name it had to 0.8: what SAVE kept stays */
#define CV_MAX (240u * 100u)
static void app_idle(void);
static void clock_rt(uint32_t st);
#define MIDI_RT_HOOK(st) clock_rt(st)           /* clock and transport as they arrive: kit_clock.h */
#define LCD_IDLE app_idle                       /* the keys and MIDI go on while the screen's DMA runs */
#include "platform.c"
#ifndef SAVED_TEXT
#define SAVED_TEXT "SAVED"
#endif
#include "sine_tables.h"
#include "tapes_fx.h"
#include "sample.h"
#include "sample_usb.h"

/* ---- the controls: 0..127, but those par_min and par_max name */
enum { P_ATTACK, P_RELEASE, /* (to 1.4, as SATT and SREL: the sines', the samples') */ P_VOLUME, P_RV_MIX, P_RV_SIZE, P_RV_DAMP, P_DL_MIX, P_DL_TIME, P_DL_FB, P_DL_DIV, P_BPM, P_SYNC,
       P_LAST1, P_LAST4 = P_LAST1 + 3, P_PAN1, P_PAN4 = P_PAN1 + 3, P_SEQSND1, P_SEQSND4 = P_SEQSND1 + 3, P_SCALE, P_ROOT, P_CLOCK, P_NOTES,
       P_HISS, P_EQ, P_FLUT, P_NOISE, P_SRC, P_SND, P_SATT, P_SREL, P_CLICK, P_LEN1, P_LEN4 = P_LEN1 + 3, P_SPEED1, P_SPEED4 = P_SPEED1 + 3, P_VOL1, P_VOL4 = P_VOL1 + 3, P_RV_TYPE, P_RV_PRE, P_BITS, P_RATE, P_DRIVE, P_SATUR, P_TONE, P_DL_WIDE,
       P_ENV, P_FTYPE = P_ENV + 20, P_CUT = P_FTYPE + 5, P_RES = P_CUT + 5, P_BEND = P_RES + 5, P_BACK, P_MOD_TO, P_MOD_BY,      /* of the keys, then of each sequence: attack, decay, sustain, release; the filter */
       P_LFO, P_LSYNC = P_LFO + 20,             /* and the LFO: rate, depth, wave, what it moves; 0 or the division its rate is */
       P_PEQ = P_LSYNC + 5, P_CHAIN = P_PEQ + 16, P_USE = P_CHAIN + 6, P_SWING, P_AON, P_AMODE, P_ARATE, P_ARANGE, P_AGATE, P_AHOLD, P_FOLLOW, P_ROOTSEQ, P_ARPFOL,       /* the equalizer's bands: freq, gain, q, type; the effects in their order; the ticked ones, a bit each; the arpeggio */
       NPAR = P_ARPFOL + 1, P_STEP = NPAR, P_WHEEL, P_MOD, P_NOTE, P_PROJ, P_CURSOR, P_LETTER, P_BAND, P_FXAT, P_FXTO, P_FXUSE, P_NONE };   /* from STEP on: not in par */
#define USE_INIT 0x3Bu                          /* all but the equalizer: what there was to 1.7 */
#define USE_MAX 5u                              /* effects at once: all six would leave the notes too little time */
static volatile uint8_t par[NPAR] = {25, 60, 110, 0, 64, 45, 0, 93, 60, 7, 120, 0, 100, 104, 108, 112, 40, 88, 20, 108, 0, 0, 0, 0, 0, 0, 0, 3,   /* CLOCK, NOTES: 1 in, 2 out */
                                      0, 0, 0, 0, 0, 0, 0, 57, 1, 16, 16, 16, 16, 2, 2, 2, 2, 127, 127, 127, 127, RV_PLATE, 10, 0, 0, 0, 0, 100, 0,
                                      25, 70, 127, 60, 25, 70, 127, 60, 25, 70, 127, 60, 25, 70, 127, 60, 25, 70, 127, 60,
                                      0, 0, 0, 0, 0, 100, 100, 100, 100, 100, 30, 30, 30, 30, 30, 2, 1, 0, 95,
                                      64, 0, 0, 1, 64, 0, 0, 1, 64, 0, 0, 1, 64, 0, 0, 1, 64, 0, 0, 1, 0, 0, 0, 0, 0,
                                      24, EQ_FLAT, 31, EQ_LOW, 51, EQ_FLAT, 31, EQ_BELL, 83, EQ_FLAT, 31, EQ_BELL, 111, EQ_FLAT, 31, EQ_HIGH, 0, 1, 2, 3, 4, 5, USE_INIT, 50, 0, 0, 5, 1, 60, 0, 15, 0, 0};         /* SRC: 0 the sine, 1 the sample SND; SEQSND: 0 the sine, 1.. the samples */
#define NLETTER 38                              /* what a project's name is made of: space, A..Z, 0..9, - */
#define NOTE_LO 24                              /* C1 .. C8 */
#define NOTE_HI 108

/* ---- the scales: which semitones over the root belong, bit 0 the root (from the scale page made for AURORA) */
static const struct { const char *tag, *name; uint16_t mask; } SCALES[] = {
    {"OFF", "ALL NOTES", 0xFFF},
    {"MAJ", "MAJOR", 0xAB5}, {"MIN", "MINOR", 0x5AD}, {"HARM", "HARM MINOR", 0x9AD}, {"MEL", "MELO MINOR", 0xAAD},
    {"DOR", "DORIAN", 0x6AD}, {"PHR", "PHRYGIAN", 0x5AB}, {"LYD", "LYDIAN", 0xAD5}, {"MIX", "MIXOLYDIAN", 0x6B5}, {"LOC", "LOCRIAN", 0x56B},
    {"PEN+", "PENTA MAJOR", 0x295}, {"PEN-", "PENTA MINOR", 0x4A9}, {"BLUE", "BLUES", 0x4E9},
    {"WHOL", "WHOLE TONE", 0x555}, {"DIM", "DIMINISHED", 0xB6D}, {"PHRD", "PHRYG DOM", 0x5B3}, {"HIRA", "HIRAJOSHI", 0x18D},
};
#define NSCALE ((int32_t)(sizeof SCALES / sizeof SCALES[0]))
static int in_scale(int32_t note) { return SCALES[par[P_SCALE]].mask >> ((uint32_t)(note + 12 - par[P_ROOT]) % 12u) & 1; }
static int32_t scale_snap(int32_t note)         /* the nearest in the scale, the lower of two as near */
{
    int32_t d;
    for (d = 0; d < 12; d++) {
        if (note >= d && in_scale(note - d)) return note - d;
        if (note + d <= 127 && in_scale(note + d)) return note + d;
    }
    return note;
}
static int32_t scale_step(int32_t note, int32_t n)   /* n notes of the scale up or down */
{
    int32_t d = n < 0 ? -1 : 1;
    while (n) { do note += d; while (note > 0 && note < 127 && !in_scale(note)); n -= d; }
    return note;
}
enum { M_VIB, M_CUT, M_CUTS, M_DRIVE, M_BITS, M_RATE, M_REVERB, M_DELAY, M_FLUT, M_ALL };    /* what the mod wheel moves */
enum { LW_SINE, LW_TRI, LW_UP, LW_DOWN, LW_SQUARE, LW_RANDOM, LW_DRIFT, LW_ALL };
enum { LT_PITCH, LT_VOL, LT_PAN, LT_CUT, LT_RESO, LT_ALL };                                 /* what an LFO moves */
#define LDIVS 16
#define IS_LFO(id, what) ((id) >= P_LFO && (id) < P_LSYNC && ((id) - P_LFO) % 4u == (what))
#define IS_LSYNC(id) ((id) >= P_LSYNC && (id) < P_LSYNC + 5u)
#define IS_PEQ(id, what) ((id) >= P_PEQ && (id) < P_CHAIN && ((id) - P_PEQ) % 4u == (what))
enum { FX_REDUX, FX_DRIVE, FX_EQ, FX_REVERB, FX_DELAY, FX_TAPE, FX_ALL };                   /* the pages have the same order */
_Static_assert(P_USE == P_CHAIN + FX_ALL && NPAR < 255 - 16, "the ids are bytes");
enum { AM_UP, AM_DOWN, AM_BOTH, AM_2UP1DN, AM_SKIP, AM_WALK, AM_RANDOM, AM_ALL };                                    /* the arpeggio's MODE */
#define ARATES 8
#define IS_LAST(id) ((id) >= P_LAST1 && (id) <= P_LAST4)
static int32_t par_min(uint32_t id) { return id == P_SWING ? 50 : id == P_ARANGE ? 1 : id == P_AGATE ? 5 : id == P_BPM ? 40 : id == P_BEND ? 1 : id == P_WHEEL ? -128 : IS_LAST(id) ? 50 : id == P_NOTE ? NOTE_LO : id >= P_LEN1 && id <= P_LEN4 ? 1 : 0; }
static int32_t step_last(void);                 /* the last step of the loop shown that plays */
static int32_t proj_last(void), name_last(void);
static int32_t par_max(uint32_t id) { return id == P_BPM ? 240 : id == P_DL_DIV ? 11 : id == P_SYNC || id == P_CLICK ? 1 : IS_LAST(id) ? 200 : id == P_STEP ? step_last() : id == P_NOTE ? NOTE_HI : id == P_PROJ ? proj_last() : id == P_CURSOR ? name_last() : id == P_LETTER ? NLETTER - 1
                                       : id == P_SCALE ? NSCALE - 1 : id == P_RV_TYPE ? RV_TYPES - 1 : id == P_ROOT ? 11 : id == P_BITS ? 14 : id == P_BEND ? 12 : id == P_BACK ? 1 : id == P_MOD_TO ? M_ALL - 1 : id == P_WHEEL ? 128 : IS_LFO(id, 2u) ? LW_ALL - 1 : IS_LFO(id, 3u) ? LT_ALL - 1 : IS_LSYNC(id) ? LDIVS : IS_PEQ(id, 1u) ? 2 * EQ_FLAT : IS_PEQ(id, 3u) ? EQ_TYPES - 1 : id == P_BAND ? EQ_BANDS - 1 : id == P_USE ? 63 : id == P_FOLLOW ? 15 : id == P_ROOTSEQ ? 4 : id == P_ARPFOL ? 1 : id == P_SWING ? 75 : id == P_AON || id == P_AHOLD ? 1 : id == P_AMODE ? AM_ALL - 1 : id == P_ARATE ? ARATES - 1 : id == P_ARANGE ? 4 : id == P_AGATE ? 100 : id == P_FXUSE ? 1 : (id >= P_CHAIN && id < P_USE) || id == P_FXAT || id == P_FXTO ? FX_ALL - 1 : id >= P_FTYPE && id < P_CUT ? FT_TYPES - 1 : id == P_CLOCK || id == P_NOTES || (id >= P_SPEED1 && id <= P_SPEED4) ? 3 : id >= P_LEN1 && id <= P_LEN4 ? 16
                                       : id == P_SRC ? sound_n() > 0 : id >= P_SEQSND1 && id <= P_SEQSND4 ? sound_n() : id == P_SND ? (sound_n() > 0 ? sound_n() - 1 : 0) : 127; }

/* ---- the delay's time: its own, or a division of the beat at BPM */
static const uint8_t DIV_48[12] = {6, 8, 12, 16, 18, 24, 32, 36, 48, 64, 72, 96};   /* in 1/48 of a beat, short to long */
static const char *const DIV_NAME[12] = {"1/32", "1/16T", "1/16", "1/8T", "1/16.", "1/8", "1/4T", "1/8.", "1/4", "1/2T", "1/4.", "1/2"};
static void sq_clock(uint32_t tick, uint32_t ofs);
#define CLOCK_TICK(tick, ofs) sq_clock(tick, ofs)
#include "kit_clock.h"
static uint32_t div_frames(uint32_t d)          /* (44100 * 60 / 48; or a MIDI clock's quarter) */
{
    uint32_t q = clk_ext_quarter;
    return q ? q * DIV_48[d] / 48u : 55125u * DIV_48[d] / par[P_BPM];
}
static uint32_t div_now(void)                   /* the division picked, or at a slow BPM the longest that fits the line */
{
    uint32_t d = par[P_DL_DIV];
    while (d && div_frames(d) >= DLY_LEN) d--;
    return d;
}
static uint32_t delay_frames(void) { return par[P_SYNC] ? div_frames(div_now()) : DLY_FRAMES[par[P_DL_TIME]]; }
static uint32_t delay_ms(void) { return par[P_SYNC] ? (delay_frames() * 10u + 220u) / 441u : DLY_MS[par[P_DL_TIME]]; }

/* ---- the voices. The main loop writes note, ninc, nz, peak, gate and then trig; the rest is the audio ISR's */
#define NV 5u                                   /* the keys' and MIDI's */
#define SQV 4u                                  /* and for each sequence: a chord */
#define NSEQ 4u
#define NVALL (NV + NSEQ * SQV)
#define TICK 32u                                /* frames an envelope step */
#define NEVER 0xFFFFFFFFu
static struct {
    volatile uint32_t ninc, trig;
    const zone_t *volatile nz;                  /* the sample of the note to come, 0: the sine */
    volatile int32_t peak;                      /* the level the attack climbs to, 0..2^24, from the velocity */
    volatile uint8_t note, gate;
    uint32_t age;
    uint32_t seen, ph;                          /* ph: the sine's phase, or the place in the sample */
    uint32_t fr, inc;                           /* the place's fraction, Q16; the step: of the phase, or Q16 frames */
    const zone_t *z;
    int32_t dec, last, last_s;                  /* the sample's own decay, Q24; what the voice last gave (and its side): a new
                                                 * note fades that out in a tick, so it never clicks */
    volatile int32_t env;                       /* 0..2^24 */
    uint8_t rising;                             /* 1 to the peak, 2 down to SUSTAIN and there; 0 let go */
    volatile uint8_t arp;                       /* the arpeggio's: it ends by voff, not by gate */
    volatile uint8_t bus;                       /* a key's: 0, or the sequence it plays along with while REC is on */
} voice[NVALL];

static void note_play(uint32_t note, uint32_t vel);
static uint32_t from_panel;                     /* a key of ours, not MIDI in */
static void note_stop(uint32_t note);
static void all_off(void);
#define MIDI_NOTE(on, note, vel) do { if (!(on)) note_stop(note); else if (from_panel || par[P_NOTES] & 1u) note_play(note, vel); } while (0)
#define MIDI_PANIC() all_off()
#define BEND_RANGE ((int32_t)par[P_BEND])
#include "kit_midi.h"

/* the mod wheel: its place times MOD_BY goes on top of a control, never into it. The ISR sees the sum */
static int32_t mod_now;                         /* Q8, smoothed */
static uint32_t eff(uint32_t id)
{
    static const uint8_t TO[M_ALL] = {P_NONE, P_CUT, P_CUT, P_DRIVE, P_BITS, P_RATE, P_RV_MIX, P_DL_MIX, P_FLUT};
    uint32_t to = TO[par[P_MOD_TO]];
    int32_t v = par[id];
    if (!mod_now || (id != to && !(par[P_MOD_TO] == M_CUTS && id > P_CUT && id < P_CUT + 5u))) return (uint32_t)v;
    return (uint32_t)clamp(v + ((par[P_MOD_BY] - 64) * mod_now / 63 >> 8) * (id == P_BITS ? 14 : 127) / 127, 0, id == P_BITS ? 14 : 127);
}

static uint32_t fxp(uint32_t fx, uint32_t id) { return par[P_USE] >> fx & 1u ? eff(id) : 0u; }       /* an effect's knob; not ticked: 0, so it fades and stops */
static uint32_t use_n(uint32_t m) { uint32_t n = 0; for (; m; m >>= 1) n += m & 1u; return n; }

/* ---- the sound: the audio ISR, 256 frames every 5.8 ms */
static int32_t sum[1u + NSEQ][HALF_FRAMES], side[1u + NSEQ][HALF_FRAMES], mixbuf[2u * HALF_FRAMES];
static int32_t chord = 32767;                   /* Q15: n notes at 1 / (1 + (n - 1) / 3), so a chord keeps clear of the ceiling */
static volatile uint32_t loud_ms, loud_wait = 100u;           /* when the output was last above -44 dB; how long after it is silent */
static filt_t filt[1u + NSEQ];
static uint32_t bus_on;                         /* a voice sounds, on bus 0, 1, .. */
static glide_t level, level_ch, level_vol, pan_l[1u + NSEQ] = {{32767 << 8, 0}}, pan_r[1u + NSEQ] = {{32767 << 8, 0}};   /* level: the chord's and VOLUME in one; apart where the first effects come between them */

/* ---- the four sequences. kit_clock.h gives the beat, its own or a MIDI clock's; a sixteenth is 661500 units at any tempo, so
 * what LAST adds is never rounded away. A step starts on the tick (0.7 ms) it falls in, the remainder carried */
#define STEP_U 661500
#define CHORD 4u                                /* notes a step */
#define BEAT_U (4 * STEP_U)
typedef struct { volatile uint8_t on, cnt, n[CHORD], len[CHORD]; } step_t;   /* on 0: empty, its notes kept for the NOTE knob; len: 1..16 steps */
static step_t sq_step[NSEQ][16];
static struct {
    volatile uint32_t at;                       /* the step that sounds */
    volatile int32_t left, dur;                 /* to the next step; how long this one is in all */
    int32_t late;                               /* what its last steps added so far, within a beat */
    uint32_t speed;                             /* the speed of this step */
    uint32_t v, held, brief;                    /* the next of its voices; those that sound, a bit each; the ones a next step cuts short */
} sq[NSEQ];
static int32_t vgate[NVALL];                    /* to the note's end */
static volatile uint8_t skip_at[NSEQ] = {255, 255, 255, 255}, skip[NSEQ][CHORD];   /* LIVE REC: the step to come, its notes already played by hand */
static volatile int32_t sq_shift[NSEQ];         /* how far it started its round behind SEQ 1, 0..16 steps */
static int32_t step_u(uint32_t s) { return STEP_U * 4 >> par[P_SPEED1 + s]; }          /* a step at its speed */
static int32_t last_u(uint32_t s) { return step_u(s) / 50 * par[P_LAST1 + s] / 2; }    /* and its last one */
static uint32_t step_next(uint32_t s, uint32_t at) { return at + 1u >= par[P_LEN1 + s] ? 0u : at + 1u; }
/* ROOT FROM: while it plays, one loop's lowest note says how far above ROOT everything is (C: ROOT itself). An empty step keeps it */
static volatile int32_t seq_delta;
static int follows(uint32_t s) { return par[P_FOLLOW] >> s & 1u || s + 1u == par[P_ROOTSEQ]; }
static int32_t written(uint32_t s, int32_t note)        /* a note heard now, as loop s has to keep it */
{
    if (s + 1u != par[P_ROOTSEQ] && follows(s)) note -= seq_delta;       /* (the leading loop is not moved as it plays) */
    return note < NOTE_LO ? note + 12 : note;
}
static void root_lead(void)                     /* (the ISR) before anything starts on this tick */
{
    uint32_t r = par[P_ROOTSEQ] - 1u;
    if (!par[P_ROOTSEQ]) { seq_delta = 0; return; }
    if (sq[r].left <= 0) {
        const step_t *st = &sq_step[r][step_next(r, sq[r].at)];
        if (st->on) seq_delta = (st->n[0] % 12 - par[P_ROOT] + 12) % 12;
    }
}
static uint32_t von[NVALL], voff[NVALL];   /* this block: the frame a note starts and ends */

/* MIDI out from here goes by the main loop: SEQ 1 to 4 on the four channels after the keys' */
static volatile uint8_t mo_ev[256][3];
static volatile uint32_t mo_ew, mo_er;
static uint8_t vout[NVALL];                     /* this voice's note went out: its end will too */
static void mo_push(uint32_t st, uint32_t d1, uint32_t d2)
{
    uint32_t w = mo_ew;
    if (w - mo_er >= 256u) return;
    mo_ev[w & 255u][0] = (uint8_t)st; mo_ev[w & 255u][1] = (uint8_t)d1; mo_ev[w & 255u][2] = (uint8_t)d2;
    mo_ew = w + 1u;
}

static void voice_pitch(uint32_t v, uint32_t n, uint32_t snd)   /* the note to come: its step, and its sample; snd 0 the sine, 1.. */
{
    const zone_t *z = snd ? sound_zone((int32_t)snd - 1, n) : 0;
    voice[v].ninc = z ? (uint32_t)(((uint64_t)z->step * pitch_q16(((int32_t)n - z->root) * 4096)) >> 16) : NOTE_INC[n % 12u] >> (10u - n / 12u);
    voice[v].nz = z;
}

static uint32_t sq_start, sq_was;
static volatile uint8_t rec;                    /* REC, on a SEQ page: 1 STEP REC, 2 LIVE REC */
static uint32_t click_at = NEVER, click_ph, click_inc;   /* the frame of this block a click starts */
static int32_t click_env;
static uint32_t sq_sel;                         /* the sequence shown */
static int32_t key_off(void)                    /* what the keys are moved by; not by itself while the leading loop records */
{
    return par[P_ROOT] + (rec && sq_sel + 1u == par[P_ROOTSEQ] ? 0 : seq_delta);
}
/* ---- an LFO for the keys and for each sequence, a step each block. One at a division of the beat takes its place from the clock while
 * that runs: they all start with PLAY and stay with it. DEPTH at 0: it moves nothing */
static const uint16_t LDIV_48[1 + LDIVS] = {1, 1536, 768, 384, 192, 144, 96, 72, 64, 48, 36, 32, 24, 16, 12, 8, 6};     /* 1/48 of a beat */
static const char *const LDIV_NAME[1 + LDIVS] = {"", "8 BAR", "4 BAR", "2 BAR", "1 BAR", "1/2.", "1/2", "1/4.", "1/2T", "1/4", "1/8.", "1/4T", "1/8", "1/8T", "1/16", "1/16T", "1/32"};
static struct { uint32_t ph; int32_t fix, out, was, rnd; } lfo[1u + NSEQ];         /* out: Q15; was, rnd: the random one it leaves, the one it goes to */
static int32_t lfo_wave(uint32_t w, uint32_t ph, int32_t was, int32_t rnd)
{
    uint32_t p;
    switch (w) {
    case LW_SINE: return sine_i(ph);
    case LW_TRI: p = ph + 0x40000000u; p = p >> 31 ? ~p : p; return (int32_t)(p >> 15) - 32768 + (p < 0x8000u);
    case LW_UP: return (int32_t)(ph >> 16) - 32768 + (ph < 65536u);
    case LW_DOWN: return 32767 - (int32_t)(ph >> 16) + (ph >= 0xFFFF0000u);
    case LW_SQUARE: return ph >> 31 ? -32767 : 32767;
    case LW_RANDOM: return rnd;
    default: return was + ((((rnd - was) >> 1) * ((32767 - sine_i((ph >> 1) + 0x40000000u)) >> 1)) >> 14);     /* from one to the next without a corner */
    }
}
static uint32_t lfo_step(uint32_t t, uint32_t n)
{
    uint32_t d = par[P_LSYNC + t], q = clk_ext_quarter;
    return d ? 0xFFFFFFFFu / (q ? q * LDIV_48[d] / 48u : 55125u * LDIV_48[d] / par[P_BPM]) * n : LFO_INC[par[P_LFO + 4u * t]] / HALF_FRAMES * n;
}
static void lfo_next(uint32_t t)
{
    static uint32_t r = 0x2545F491u;
    r ^= r << 13; r ^= r >> 17; r ^= r << 5;
    lfo[t].was = lfo[t].rnd; lfo[t].rnd = (int32_t)(r >> 16) - 32768 + (r < 65536u);
}
static void lfo_clock(uint32_t tick, uint32_t ofs)
{
    uint32_t t;
    for (t = 0; t < 1u + NSEQ; t++) {
        uint32_t d = LDIV_48[par[P_LSYNC + t]], at;
        if (!par[P_LSYNC + t]) continue;
        at = 0xFFFFFFFFu / d * (tick * 2u % d) - lfo_step(t, ofs);
        lfo[t].fix = (int32_t)(at - lfo[t].ph);
        if (!tick || iabs(lfo[t].fix / 2) > 1 << 25) { lfo[t].ph = at; lfo[t].fix = 0; if (!tick) lfo_next(t); }
    }
}
static void lfo_block(void)
{
    uint32_t t;
    for (t = 0; t < 1u + NSEQ; t++) {
        uint32_t was = lfo[t].ph;
        int32_t by = (int32_t)lfo_step(t, HALF_FRAMES) + lfo[t].fix / 4;               /* (a MIDI clock's ticks are never quite even) */
        lfo[t].fix = 0;
        if (by < 1) by = 1;
        lfo[t].ph = was + (uint32_t)by;
        if (lfo[t].ph < was) lfo_next(t);
        lfo[t].out = lfo_wave(par[P_LFO + 4u * t + 2u], lfo[t].ph, lfo[t].was, lfo[t].rnd);
    }
}
/* what track t's LFO adds to `what`: Q15 x DEPTH */
static int32_t lfo_at(uint32_t t, uint32_t what) { return par[P_LFO + 4u * t + 3u] == what ? lfo[t].out * par[P_LFO + 4u * t + 1u] / 127 : 0; }
static int32_t lfo_semi(uint32_t t)             /* 1/4096 semitone: to 12 each way, finer near 0 */
{
    int32_t d = par[P_LFO + 4u * t + 1u];
    return par[P_LFO + 4u * t + 3u] == LT_PITCH ? lfo[t].out * (d * d) / 16129 * 3 / 2 : 0;
}

static void sq_clock(uint32_t tick, uint32_t ofs)   /* kit_clock.h: 24 a quarter while it runs */
{
    lfo_clock(tick, ofs);
    if (!tick) sq_start = 1;
    if (par[P_CLOCK] & 2u) {
        if (!tick) mo_push(0xFAu, 0, 0);
        mo_push(0xF8u, 0, 0);
    }
}
static void sq_release(uint32_t s, uint32_t t, uint32_t which)   /* those of its voices in `which` */
{
    uint32_t k, v = NV + s * SQV;
    which &= sq[s].held;
    for (k = 0; k < SQV; k++, v++)
        if (which >> k & 1u) {
            voff[v] = t;
            if (vout[v]) { mo_push(0x80u | ((midi_out_ch() + 1u + s) & 15u), voice[v].note, 0); vout[v] = 0; }
        }
    sq[s].held &= ~which;
}
/* the click goes with the loop shown, the one being recorded: a beat of its steps, 1500 Hz on step 1. (Counted from PLAY it would
 * slide off a loop with a longer LAST, or another length) */
static void sq_click(uint32_t s, uint32_t t, uint32_t at)
{
    static uint32_t since;
    uint32_t beat = 1u << par[P_SPEED1 + s];    /* 1/4x: each step is one; 2x: eight */
    since++;
    if (rec != 2u || !par[P_CLICK] || at % beat || (!at && par[P_LEN1 + s] < beat && since < beat)) return;    /* (a loop shorter than a beat: not at every turn) */
    since = 0;
    click_at = t; click_inc = at ? 97391549u : 146087323u;
}
static void sq_trigger(uint32_t s, uint32_t t, uint32_t at)
{
    const step_t *st = &sq_step[s][at];
    uint32_t i, k, cnt = st->cnt, by_hand = skip_at[s] == at;
    skip_at[s] = 255;
    if (!st->on) return;
    sq_release(s, t, sq[s].brief);              /* (a short last step: the notes before give way) */
    for (i = 0; i < cnt && i < CHORD; i++) {
        uint32_t n = st->n[i] & 127u, v;
        for (k = 0; by_hand && k < CHORD && skip[s][k] != n; k++) {}
        if (by_hand && k < CHORD) continue;
        if (s + 1u != par[P_ROOTSEQ] && follows(s)) { n += (uint32_t)seq_delta; if (n > 127u) n -= 12u; }
        for (k = 0; k < SQV; k++) if (voice[NV + s * SQV + k].note == n) sq_release(s, t, 1u << k);
        for (k = 0; k < SQV && sq[s].held >> sq[s].v & 1u; k++) sq[s].v = (sq[s].v + 1u) % SQV;   /* (all long: the oldest) */
        k = sq[s].v;
        v = NV + s * SQV + k;
        sq[s].v = (k + 1u) % SQV;
        sq_release(s, t, 1u << k);
        von[v] = t; voff[v] = NEVER;
        voice_pitch(v, n, par[P_SEQSND1 + s]);
        voice[v].note = (uint8_t)n;
        sq[s].held |= 1u << k;
        vgate[v] = st->len[i] * step_u(s) - step_u(s) / 4;
        if (st->len[i] > 1u) sq[s].brief &= ~(1u << k); else sq[s].brief |= 1u << k;
        if (par[P_NOTES] & 2u) { mo_push(0x90u | ((midi_out_ch() + 1u + s) & 15u), n, 100); vout[v] = 1; }
    }
}

/* SWING: in each eighth the first sixteenth takes that part of the time, 50 % even. It bends the beat itself, so whatever counts in it follows */
static int32_t swung(int32_t raw, int32_t sw)
{
    int32_t h = raw / (2 * STEP_U) * (2 * STEP_U), r = raw - h, first = 2 * STEP_U / 100 * sw;
    if (sw <= 50) return raw;
    return h + (r < first ? r * 50 / sw : STEP_U + (r - first) * 50 / (100 - sw));
}
/* ---- the arpeggio. The main loop keeps which notes are in it; the ISR plays them, one at a time, on the keys' voices */
static const int32_t ARP_U[ARATES] = {8 * STEP_U, 4 * STEP_U, 8 * STEP_U / 3, 2 * STEP_U, 4 * STEP_U / 3, STEP_U, 2 * STEP_U / 3, STEP_U / 2};
static const char *const ARP_RATE[ARATES] = {"1/2", "1/4", "1/4T", "1/8", "1/8T", "1/16", "1/16T", "1/32"}, *const ARP_MODE[AM_ALL] = {"UP", "DOWN", "UP+DN", "2UP1DN", "SKIP", "WALK", "RANDOM"};
static volatile uint32_t arp_set[4], arp_down[4];       /* the notes it plays; the keys down (HOLD keeps the first when they go), a bit each */
static uint8_t arp_vel[128], arp_base[128];      /* each note's velocity, and what key_off() was when it was played */
static volatile uint8_t key_busy;               /* the main loop is choosing a voice */
static struct { int32_t last, dir, idx, unit; uint32_t on, run, held, k; } arp;   /* the note it was on, the way it goes; the place in the beats, counted in RATE; its voices, a bit each */
static struct { uint8_t note, on; } arp_ev[16]; /* what it played, for LIVE REC */
static volatile uint32_t arp_ew, arp_er;
static uint32_t ages;
static int arp_any(const volatile uint32_t *m) { return (m[0] | m[1] | m[2] | m[3]) != 0; }
static int arp_has(const volatile uint32_t *set, uint32_t range, int32_t p)     /* is p held, in any octave of RANGE? */
{
    for (; range && p >= 0; range--, p -= 12) if (set[p >> 5] >> (p & 31) & 1u) return 1;
    return 0;
}
static int32_t arp_next(const volatile uint32_t *set, uint32_t mode, uint32_t range, int32_t *last, int32_t *dir, uint32_t *k, uint32_t rnd)       /* -1: none */
{
    int32_t lo = 999, hi = -1, up = 999, dn = -1, p, r;
    uint32_t o, i, n = 0, pass;
    for (pass = 0; pass < 2u; pass++) {
        if (pass) { if (mode != AM_RANDOM || !n) break; rnd %= n; n = 0; }
        for (o = 0; o < range; o++)
            for (i = 0; i < 128u; i++) {
                if (!(set[i >> 5] >> (i & 31u))) { i |= 31u; continue; }
                p = (int32_t)(i + 12u * o);
                if (!(set[i >> 5] >> (i & 31u) & 1u) || p > 127) continue;
                if (pass) { if (p != *last && n++ == rnd) return *last = p; continue; }
                n += p != *last;
                if (p < lo) lo = p;
                if (p > hi) hi = p;
                if (p > *last && p < up) up = p;
                if (p < *last && p > dn) dn = p;
            }
        if (hi < 0) return -1;
    }
    if (mode == AM_UP) r = up < 999 ? up : lo;
    else if (mode == AM_DOWN) r = dn >= 0 ? dn : hi;
    else if (mode == AM_RANDOM) r = lo;
    else if (mode == AM_WALK) {                 /* a step up or down; at an end, back */
        if (*last < 0) r = lo;
        else r = (rnd & 1u ? up < 999 : dn < 0) ? up : dn;
        if (r < 0 || r == 999) r = lo;          /* (one note) */
    } else if (mode == AM_2UP1DN || mode == AM_SKIP) {
        uint32_t t = *k, at = mode == AM_SKIP ? t / 2u + 2u * (t % 2u) : t / 3u + t % 3u, cnt = 0;   /* the place among the notes, low to high */
        int32_t p;
        *k = t + 1u;
        for (p = lo; p <= hi; p++) cnt += arp_has(set, range, p);
        if (!cnt) return -1;                    /* (let go just now) */
        for (at %= cnt, r = lo; r < hi && (!arp_has(set, range, r) || at--); r++) {}
    }
    else {                                      /* the ends once each */
        if (*dir > 0 && up == 999) *dir = -1; else if (*dir < 0 && dn < 0) *dir = 1;
        r = *dir > 0 ? up : dn;
        if (r < 0 || r == 999) r = lo;
    }
    return *last = r;
}
static uint32_t key_voice(uint32_t note)        /* the same note's, else a silent voice, else the oldest let go, else the oldest */
{
    uint32_t v, pick = 0, best = 0xFFFFFFFFu;
    for (v = 0; v < NV; v++) {
        uint32_t s = voice[v].note == note && (voice[v].gate || voice[v].env) ? 0u : voice[v].gate ? 0x80000000u + voice[v].age
                   : voice[v].env ? 0x40000000u + voice[v].age : 1u + v;
        if (s < best) { best = s; pick = v; }
    }
    return pick;
}
static void arp_event(uint32_t note, uint32_t on) { if (rec == 2u && arp_ew - arp_er < 16u) { arp_ev[arp_ew & 15u].note = (uint8_t)note; arp_ev[arp_ew & 15u].on = (uint8_t)on; arp_ew++; } }
static void arp_release(uint32_t t, uint32_t which)
{
    uint32_t v;
    for (v = 0; v < NV; v++)
        if (which & arp.held & 1u << v) {
            if (vout[v]) { mo_push(0x80u | midi_out_ch(), voice[v].note, 0); vout[v] = 0; }
            arp_event(voice[v].note, 0);
            if (voice[v].arp) { voff[v] = t; voice[v].gate = 0; }
        }
    arp.held &= ~which;
}
static void arp_tick(uint32_t t, uint32_t run, int32_t at, int32_t adv)     /* at: the place in four beats; run: the loops' */
{
    static uint32_t r = 0x9E3779B9u;
    int32_t unit = ARP_U[par[P_ARATE]], i = at / unit, n;
    uint32_t v, o;
    for (v = 0; v < NV; v++) if (arp.held >> v & 1u && (vgate[v] -= adv) <= 0) arp_release(t, 1u << v);
    if (!par[P_AON] || rec == 1u || smp_mute || !arp_any(arp_set)) { arp_release(t, ~0u); arp.on = 0; return; }
    if (key_busy) return;
    if (!arp.on) { arp.last = -1; arp.dir = 1; arp.k = 0; }
    if (!arp.on || arp.run != run) arp.idx = run && at % unit >= unit / 4 ? i : -1;       /* a key a little late still catches its place */
    else if (arp.unit != unit) arp.idx = i;
    arp.on = 1; arp.run = run; arp.unit = unit;
    if (i == arp.idx) return;
    arp.idx = i;
    r ^= r << 13; r ^= r >> 17; r ^= r << 5;
    n = arp_next(arp_set, par[P_AMODE], par[P_ARANGE], &arp.last, &arp.dir, &arp.k, r >> 8);
    if (n < 0) return;
    for (o = 0; o < 3u && n >= (int32_t)(12u * o + 12u) && !(arp_set[(uint32_t)(n - 12 * (int32_t)o) >> 5] >> ((uint32_t)(n - 12 * (int32_t)o) & 31u) & 1u); o++) {}
    int32_t src = n - 12 * (int32_t)o;
    if (par[P_ARPFOL]) n = clamp(n + key_off() - arp_base[src], 0, 127);     /* (ARP ROOT: as far as the root went since the key) */
    v = key_voice((uint32_t)n);
    arp_release(t, 1u << v);
    von[v] = t; voff[v] = NEVER;
    voice_pitch(v, (uint32_t)n, rec ? par[P_SEQSND1 + sq_sel] : par[P_SRC] ? par[P_SND] + 1u : 0u);
    voice[v].note = (uint8_t)n; voice[v].bus = (uint8_t)(rec ? 1u + sq_sel : 0u);
    voice[v].age = ++ages; voice[v].arp = 1; voice[v].gate = 1;
    voice[v].peak = (int32_t)((32u + arp_vel[src] * 95u / 127u) * 132104u);
    vgate[v] = unit / 100 * par[P_AGATE];
    arp.held |= 1u << v;
    if (par[P_NOTES] & 2u) { mo_push(0x90u | midi_out_ch(), (uint32_t)n, 100); vout[v] = 1; }
    arp_event((uint32_t)n, 1);
}
static void arp_free(uint32_t t)                /* the loops stand still: a beat of its own, from the first key */
{
    static uint32_t cnt, q, beat, sw;
    static int32_t pos;
    int32_t was, now;
    if (!arp.on || arp.run) { cnt = beat = 0; pos = 0; q = clock_quarter(); sw = par[P_SWING]; }
    was = pos + (int32_t)beat * BEAT_U;
    cnt += TICK;
    if (cnt >= q) { cnt -= q; q = clock_quarter(); sw = par[P_SWING]; beat = (beat + 1u) & 3u; }
    pos = swung((int32_t)(((uint64_t)cnt * (BEAT_U * 256u / q)) >> 8), (int32_t)sw);
    now = pos + (int32_t)beat * BEAT_U;
    arp_tick(t, 0, was, now < was ? now - was + 4 * BEAT_U : now - was);
}

static void seq_block(void)
{
    static int32_t raw_was, sw;                 /* SWING changes with the beat */
    static uint32_t beat;                       /* of four */
    static uint32_t q_seen, rate;               /* units a frame x 256 at this quarter */
    static int32_t pos;                         /* the place in the beat, in units */
    uint32_t s, t, v;
    for (v = 0; v < NVALL; v++) von[v] = voff[v] = NEVER;
    for (t = 0; t < HALF_FRAMES; t += TICK) {
        int32_t now, adv;
        for (v = 0; v < TICK; v += CLK_CTL) { clk_block(t + v); clk_frames += CLK_CTL; }
        if (sq_start) {
            seq_delta = 0; sq_start = 0; pos = 0; raw_was = BEAT_U; beat = 0; arp.idx = -1;
            for (s = 0; s < NSEQ; s++) { sq_shift[s] = 0; sq_release(s, t, ~0u); sq[s].at = 15; sq[s].left = sq[s].dur = sq[s].late = 0; sq[s].speed = par[P_SPEED1 + s]; skip_at[s] = 255; }
        }
        if (!clk_run || !clk_q) {
            if (sq_was) { for (s = 0; s < NSEQ; s++) sq_release(s, t, ~0u); if (par[P_CLOCK] & 2u) mo_push(0xFCu, 0, 0); }
            sq_was = 0;
            seq_delta = 0;
            arp_free(t);
            continue;
        }
        sq_was = 1;
        if (clk_q != q_seen) { q_seen = clk_q; rate = BEAT_U * 256u / q_seen; }
        now = (int32_t)(((uint64_t)clk_beat_cnt * rate) >> 8);   /* the clock's own place: the loops can never slide off it */
        if (now < raw_was) sw = par[P_SWING];
        raw_was = now;
        now = swung(now, sw);
        adv = now - pos;
        if (adv < 0) adv += BEAT_U;
        root_lead();
        arp_tick(t, 1, pos + (int32_t)beat * BEAT_U, adv);
        if (now < pos) beat = (beat + 1u) & 3u;
        pos = now;
        for (s = 0; s < NSEQ; s++) {
            for (v = 0; v < SQV; v++)
                if (sq[s].held >> v & 1u && (vgate[NV + s * SQV + v] -= adv) <= 0) sq_release(s, t, 1u << v);
            if (sq[s].speed != par[P_SPEED1 + s]) {             /* another speed: the next step where one of these falls, on the beat (and LAST's lateness) */
                int32_t st = step_u(s), p = (now - adv - sq[s].late + 2 * BEAT_U) % st;
                sq[s].speed = par[P_SPEED1 + s];
                sq[s].left = p < adv ? 0 : st - p;
                sq[s].dur = st;
            }
            if (sq[s].left <= 0) {
                uint32_t at = step_next(s, sq[s].at);
                if (!at && s && sq[0].dur) {    /* it starts again: how far SEQ 1 is into its own round (which has had this tick already) */
                    int32_t e = (int32_t)sq[0].at * step_u(0) + sq[0].dur - sq[0].left - adv + sq[s].left;
                    sq_shift[s] = e < 0 ? e + par[P_LEN1] * step_u(0) : e;
                }
                sq[s].at = at;
                sq[s].dur = at + 1u == par[P_LEN1 + s] ? last_u(s) : step_u(s);
                sq[s].late = (sq[s].late + sq[s].dur - step_u(s) + BEAT_U) % BEAT_U;
                sq[s].left += sq[s].dur;
                if (s == sq_sel) sq_click(s, t, at);
                sq_trigger(s, t, at);
            }
            sq[s].left -= adv;
        }
    }
}

static uint32_t side_fit, side_on;                        /* a stereo sample sounds, on bus 0, 1, 2 */

/* the note a voice was given begins (the ISR, on a tick). A sine that still sounds goes on from where it is; a sample starts
 * from its first frame, and what sounded fades out in this tick */
static void voice_begin(uint32_t v, uint32_t scale, uint32_t *inc)
{
    const zone_t *z = voice[v].nz;
    if (z || voice[v].z) { voice[v].env = 0; voice[v].ph = voice[v].fr = 0; voice[v].dec = 1 << 24; }
    else { if (!voice[v].env) voice[v].ph = 0; voice[v].last = voice[v].last_s = 0; }
    voice[v].z = z;
    voice[v].inc = voice[v].ninc;
    voice[v].rising = 1;
    *inc = (uint32_t)(((uint64_t)voice[v].inc * scale) >> 16);
}

/* a tick of a sample: a the level, d its step (Q8 x 20000). 0: it is over */
static int sample_tick(uint32_t v, const zone_t *z, uint32_t inc, int32_t a, int32_t d, int32_t *m, int32_t *sd)
{
    uint32_t i, pos = voice[v].ph, fr = voice[v].fr, len = z->len;
    int32_t x = 0, y = 0;
    for (i = 0; i < TICK; i++) {
        uint32_t nx = pos + 1u < len ? pos + 1u : z->loop ? z->loop : pos;
        int32_t f = (int32_t)(fr >> 1), g;
        a += d;
        g = (a >> 8) * 3 / 2;
        if (z->ch == 2u) {
            int32_t l0 = zone_get(z, 2u * pos), r0 = zone_get(z, 2u * pos + 1u), l1 = zone_get(z, 2u * nx), r1 = zone_get(z, 2u * nx + 1u);
            int32_t l = l0 + (((l1 - l0) * (f >> 1)) >> 14), r = r0 + (((r1 - r0) * (f >> 1)) >> 14);
            x = (((l + r) >> 1) * g) >> 12; y = (((l - r) >> 1) * g) >> 12;
            sd[i] += y;
        } else {
            int32_t s0 = zone_get(z, pos), s1 = zone_get(z, nx);
            x = ((s0 + (((s1 - s0) * (f >> 1)) >> 14)) * g) >> 12;
        }
        m[i] += x;
        fr += inc; pos += fr >> 16; fr &= 0xFFFFu;
        if (pos >= len) {
            if (!z->loop) { voice[v].last = voice[v].last_s = 0; return 0; }
            pos = z->loop + (pos - len) % (len - z->loop);
        }
    }
    voice[v].ph = pos; voice[v].fr = fr; voice[v].last = x; voice[v].last_s = y;
    return 1;
}

/* what a block costs, in % x 100 of its time: counted on a PC (instructions, valgrind), 1.5 cycles each on a 320 MHz core.
 * On an FM-1 the time each block took says how far off that is */
#define GUESS_BASE 840u                         /* what always runs */
#define GUESS_REVERB 1910u                      /* until MIX has been at 0 for a second */
#define GUESS_DELAY 170u
#define GUESS_VOICE 53u
#define GUESS_SAMPLE 99u
#define GUESS_STEREO 150u
#define GUESS_TAPE 1000u
#define GUESS_REDUX 80u                         /* BIT + SAMPLE RATE */
#define GUESS_DIRT 330u                         /* DRIVE's page, and more for each of its curves */
#define GUESS_HARD 155u
#define GUESS_SOFT 280u
#define GUESS_WIDE 160u
#define GUESS_LOW 95u                           /* a track's filter, and again for a stereo sound's side */
#define GUESS_HIGH 150u                         /* (the band pass too) */
#define GUESS_EQ 250u                           /* a band of the equalizer */
#define GUESS_SHIMMER 170u                      /* (the other types of reverb take the same) */
#define BUSY_MAX 85u                            /* % */
static uint32_t tape_on(void) { return fxp(FX_TAPE, P_HISS) | fxp(FX_TAPE, P_EQ) | fxp(FX_TAPE, P_FLUT) | fxp(FX_TAPE, P_NOISE); }
static uint32_t voice_cost(const zone_t *z) { return !z ? GUESS_VOICE : z->ch == 2u ? GUESS_STEREO : GUESS_SAMPLE; }
static uint32_t eq_on(void) { uint32_t b, n = 0; for (b = 0; b < EQ_BANDS; b++) n += (par[P_USE] >> FX_EQ & 1u && par[P_PEQ + 4u * b + 1u] != EQ_FLAT) || eqb[b].g; return n; }    /* how many bands */
static uint32_t dirt_cost(void)
{
    uint32_t b, f = 0, drv = fxp(FX_DRIVE, P_DRIVE), sat = fxp(FX_DRIVE, P_SATUR);
    for (b = 0; b < 1u + NSEQ; b++) if (par[P_FTYPE + b] && bus_on >> b & 1u) f += (side_on >> b & 1u ? 2u : 1u) * (par[P_FTYPE + b] == FT_LOW ? GUESS_LOW : GUESS_HIGH);     /* (as the last block had them) */
    return f + (fxp(FX_REDUX, P_BITS) | fxp(FX_REDUX, P_RATE) ? GUESS_REDUX : 0u) + (drv | sat ? GUESS_DIRT : 0u) + (drv ? GUESS_HARD : 0u)
         + (sat ? GUESS_SOFT : 0u) + (par[P_DL_WIDE] && !dly_off() ? GUESS_WIDE : 0u);
}
static uint32_t base_cost(void) { return GUESS_BASE + eq_on() * GUESS_EQ + (rv_off() ? 0u : GUESS_REVERB) + (dly_off() ? 0u : GUESS_DELAY) + dirt_cost() + (tape_on() ? GUESS_TAPE : 0u) + (par[P_RV_TYPE] == RV_SHIMMER && !rv_off() ? GUESS_SHIMMER : 0u); }
static uint32_t units, unit_real;               /* the last block's cost; what 1 of it really takes, Q12 (0: not known) */
static volatile uint32_t cut_ms, cuts;          /* the last time a note gave way */

/* before a block: the notes it will play, and if they would take more than BUSY_MAX of its time the loops' quietest go, those
 * let go first. A crackle would be worse, and past 100 % the screen and the keys would stop */
static void voices_fit(void)
{
    int32_t busy = audio_busy();
    uint32_t v, max;
    if (busy > 0 && units) {                    /* (up at once by half, down slowly: a block with interrupts in it is no rule) */
        uint32_t u = ((uint32_t)busy * 100u << 12) / units;
        unit_real = !unit_real ? u : u > unit_real ? unit_real + (u - unit_real + 1u) / 2u : unit_real - (unit_real - u) / 64u;
    }
    units = base_cost();
    for (v = 0; v < NVALL; v++) {
        int starts = (v < NV && voice[v].trig != voice[v].seen) || von[v] != NEVER;
        if (starts || voice[v].env || voice[v].rising) units += voice_cost(starts ? voice[v].nz : voice[v].z);
    }
    if (!unit_real) return;
    max = (BUSY_MAX * 100u << 12) / unit_real;
    while (units > max) {
        uint32_t pick = NEVER, best = NEVER;
        for (v = NV; v < NVALL; v++) {
            int starts = von[v] != NEVER;
            uint32_t rank = starts ? 0x40000000u + v : (uint32_t)voice[v].env + (voice[v].rising ? 0x20000000u : 0u);
            if ((starts || voice[v].env || voice[v].rising) && rank < best) { best = rank; pick = v; }
        }
        if (pick == NEVER) break;               /* only the keys' are left */
        units -= voice_cost(von[pick] != NEVER ? voice[pick].nz : voice[pick].z);
        if (voice[pick].env) {                  /* it fades in a tick, as under a new note */
            uint32_t b = 1u + (pick - NV) / SQV;
            if (voice[pick].last_s && !(side_fit >> b & 1u)) { for (v = 0; v < HALF_FRAMES; v++) side[b][v] = 0; side_fit |= 1u << b; }
            for (v = 0; v < TICK; v++) {
                sum[b][v] += voice[pick].last / (int32_t)TICK * (int32_t)(TICK - 1u - v);
                if (voice[pick].last_s) side[b][v] += voice[pick].last_s / (int32_t)TICK * (int32_t)(TICK - 1u - v);
            }
        }
        voice[pick].env = 0; voice[pick].rising = 0; voice[pick].last = voice[pick].last_s = 0;
        von[pick] = NEVER;
        cuts++; cut_ms = fm1_ms;
    }
}

static void voices_render(void)
{
    static uint32_t vib;
    int32_t by = par[P_MOD_TO] == M_VIB ? (par[P_MOD_BY] - 64) * mod_now / 63 / 32 : 0;                 /* to a semitone, 5.5 Hz */
    uint32_t v, t, i, scale, tune[2][1u + NSEQ];     /* the wheels: the keys' and MIDI in, never the loops */
    int32_t notes = 0, target, bent = bend_q12() + (by ? (sine_i(vib) * by) / 8192 : 0);
    vib += 137137000u;
    for (v = 0; v < 1u + NSEQ; v++) { by = lfo_semi(v); tune[1][v] = pitch_q16(bent + by); tune[0][v] = by ? pitch_q16(by) : 65536u; }
    for (v = 0; v < 1u + NSEQ; v++) for (i = 0; i < HALF_FRAMES; i++) sum[v][i] = 0;
    side_fit = 0;
    voices_fit();
    side_on = side_fit; bus_on = 0;
    for (v = 0; v < NVALL; v++) {
        uint32_t b = v < NV ? voice[v].bus : 1u + (v - NV) / SQV, inc = (uint32_t)(((uint64_t)voice[v].inc * (scale = tune[v < NV][b])) >> 16), start = NEVER;
        const volatile uint8_t *ep = &par[P_ENV + 4u * b];                /* attack, decay, sustain, release */
        int32_t *bus = sum[b], env, peak, up;
        if (v < NV) {
            uint32_t trig = voice[v].trig;
            start = von[v];                     /* (the arpeggio's) */
            if (trig != voice[v].seen) { voice[v].seen = trig; start = 0; }
        } else start = von[v];
        if (v < NV && !voice[v].gate && !voice[v].arp && start == NEVER) voice[v].rising = 0;
        if (!voice[v].env && !voice[v].rising && start == NEVER) continue;
        bus_on |= 1u << b;
        if ((voice[v].z && voice[v].z->ch == 2u) || (start != NEVER && voice[v].nz && voice[v].nz->ch == 2u)) {
            if (!(side_on >> b & 1u)) for (i = 0; i < HALF_FRAMES; i++) side[b][i] = 0;
            side_on |= 1u << b;
        }
        for (t = 0; t < HALF_FRAMES; t += TICK) {
            const zone_t *z;
            int32_t a, e, d, l0 = 0, s0 = 0;
            if (t == voff[v]) voice[v].rising = 0;
            if (t == start) {
                l0 = voice[v].last; s0 = voice[v].last_s;
                voice_begin(v, scale, &inc);
                if (!voice[v].last && !voice[v].last_s) l0 = s0 = 0;                 /* (a sine going on) */
                voice[v].last = voice[v].last_s = 0;
                if (v < NV && !voice[v].gate && !voice[v].arp) voice[v].rising = 0;
            }
            z = voice[v].z; env = voice[v].env; peak = v < NV ? voice[v].peak : (int32_t)(107u * 132104u);
            up = (peak >> 15) * (int32_t)(ATT_INC[ep[0]] >> 9);
            a = (env >> 7) * 39;                /* 2^24 -> 20000 x 256: a full note peaks at 10000 */
            if (voice[v].rising == 1u && env == peak && ep[2] < 127u) voice[v].rising = 2;
            if (voice[v].rising == 2u) {        /* DECAY: exponential, to SUSTAIN (and with it, when its knob goes up) */
                int32_t hold = ep[2] == 127u ? peak : (peak >> 14) * (ep[2] * ep[2]);
                if (env > hold) { env -= (((env - hold) >> 9) * REL_K[ep[1]]) >> 7; if (env - hold < 4096) env = hold; }
                else if (env < hold) { env += (hold - env) >> 5; if (hold - env < 64) env = hold; }
                if (!env) voice[v].rising = 0;
            } else if (voice[v].rising) {       /* a straight line to the peak (down to it, when a softer note takes over) */
                if (env < peak) { env += up + 1; if (env > peak) env = peak; }
                else if (env > peak) { env -= (env - peak) >> 5; if (env - peak < 64) env = peak; }
            } else if (env) {                   /* the release: exponential */
                env -= ((env >> 9) * REL_K[ep[3]]) >> 7;
                if (env < 4096) env = 0;
            }
            e = (env >> 7) * 39;
            if (z) {
                int32_t dec = voice[v].dec;
                a = mulq15w(a >> 1, dec >> 9) * 2;
                dec -= (int32_t)(((int64_t)dec * z->decay) >> 20);
                e = mulq15w(e >> 1, dec >> 9) * 2;
                voice[v].dec = dec;
                d = (e - a) / (int32_t)TICK;
                if (!sample_tick(v, z, inc, a, d, bus + t, side[b] + t) || dec < 4096) { env = 0; voice[v].rising = 0; }
            } else {
                uint32_t ph = voice[v].ph;
                int32_t x = 0;
                d = (e - a) / (int32_t)TICK;
                for (i = t; i < t + TICK; i++) {
                    a += d; ph += inc;
                    x = (sine_i(ph) * (a >> 8)) >> 12;   /* Q4 */
                    bus[i] += x;
                }
                voice[v].ph = ph; voice[v].last = x; voice[v].last_s = 0;
            }
            if (l0 | s0)
                for (i = 0; i < TICK; i++) {
                    bus[t + i] += l0 / (int32_t)TICK * (int32_t)(TICK - 1u - i);
                    if (side_on >> b & 1u) side[b][t + i] += s0 / (int32_t)TICK * (int32_t)(TICK - 1u - i);
                }
            voice[v].env = env;
            if (!env && !voice[v].rising) voice[v].last = voice[v].last_s = 0;
        }
        notes += voice[v].z ? mulq15w(voice[v].env >> 9, voice[v].dec >> 9) : voice[v].env >> 9;
    }
    target = notes > 32767 ? 32767 * 32768 / (32768 + (notes - 32767) / 3) : 32767;
    chord += target < chord ? (target - chord) >> 1 : (target - chord + 31) >> 5;
}

/* the output's ceiling: a gain that comes down over 32 frames before a loud moment and back slowly, so a loud chord with
 * reverb and delay is turned down and stays clean. The sound waits 32 frames (0.7 ms) for it */
#define CEILING 30000
static int32_t lim_wait[2u * TICK], lim_need = 32768, lim_gain = 32768;
static void limiter(int32_t *st, int32_t *out)
{
    uint32_t t, i;
    for (t = 0; t < HALF_FRAMES; t += TICK) {
        int32_t *s = st + 2u * t, pk = 0, need, end, g = lim_gain << 8, d;
        for (i = 0; i < 2u * TICK; i++) if (iabs(s[i]) > pk) pk = iabs(s[i]);
        need = pk > CEILING ? (int32_t)((uint32_t)CEILING * 32768u / (uint32_t)pk) : 32768;
        end = lim_gain + ((32768 - lim_gain + 255) >> 8);     /* back up: ~0.2 s */
        if (end > lim_need) end = lim_need;
        if (end > need) end = need;
        d = ((end << 8) - g) / (int32_t)TICK;
        for (i = 0; i < TICK; i++) {
            g += d;
            out[2u * (t + i)] += mulq15w(lim_wait[2u * i], g >> 8);
            out[2u * (t + i) + 1u] += mulq15w(lim_wait[2u * i + 1u], g >> 8);
            lim_wait[2u * i] = s[2u * i]; lim_wait[2u * i + 1u] = s[2u * i + 1u];
        }
        lim_gain = end; lim_need = need;
    }
}

static volatile uint32_t mute_seen;             /* blocks given in silence */
static void click_add(int32_t *mix, uint32_t n) /* 1500 Hz on step 1, 1000 Hz on the other beats, 20 ms */
{
    uint32_t i;
    int32_t x, vol = par[P_VOLUME];
    for (i = 0; i < n && (click_env || click_at != NEVER); i++) {
        if (i == click_at) { click_at = NEVER; click_ph = 0; click_env = vol * vol; }   /* (to 16129) */
        x = (sine_i(click_ph) * (click_env >> 2)) >> 15;
        click_ph += click_inc;
        click_env -= (click_env >> 8) + (click_env > 0);
        mix[2u * i] += x; mix[2u * i + 1u] += x;
    }
}
/* ---- the chain: the effects one after the other, in the user's order. BIT + RATE and DRIVE want the level a note has before VOLUME, so
 * VOLUME comes right after the later of the two, wherever it stands. Another order: a dip of two blocks, so nothing clicks */
static uint8_t chain[FX_ALL] = {0, 1, 2, 3, 4, 5};      /* as it runs */
static int chain_ok(const volatile uint8_t *c) { uint32_t i, m = 0; for (i = 0; i < FX_ALL; i++) if (c[i] < FX_ALL) m |= 1u << c[i]; return m == (1u << FX_ALL) - 1u; }
static void fx_run(uint32_t fx, uint32_t n)
{
    switch (fx) {
    case FX_REDUX: fx_redux(mixbuf, n, fxp(fx, P_BITS), fxp(fx, P_RATE)); break;
    case FX_DRIVE: fx_drive(mixbuf, n, fxp(fx, P_DRIVE), fxp(fx, P_SATUR), par[P_TONE]); break;
    case FX_EQ: fx_eq(mixbuf, n, &par[P_PEQ], par[P_USE] >> fx & 1u); break;
    case FX_REVERB:
        fx_reverb(mixbuf, n, (int32_t)fxp(fx, P_RV_MIX) * 258, (par[P_RV_TYPE] == RV_HALL ? RV_DECAY_HALL : RV_DECAY)[par[P_RV_SIZE]], 32767 - par[P_RV_DAMP] * 220,
                  par[P_RV_TYPE], par[P_RV_PRE] * 882u / 10u);
        break;
    case FX_DELAY: fx_delay(mixbuf, n, (int32_t)fxp(fx, P_DL_MIX) * 258, par[P_DL_FB] * 232, delay_frames(), par[P_DL_WIDE] * 194); break;    /* REPEATS to 0.9 */
    default: fx_tape(mixbuf, n, (int32_t)fxp(fx, P_HISS), (int32_t)fxp(fx, P_EQ), (int32_t)fxp(fx, P_FLUT), (int32_t)fxp(fx, P_NOISE));
    }
}
static void loud_look(uint32_t n) { uint32_t i; for (i = 0; i < 2u * n; i++) if (iabs(mixbuf[i]) > 200) { loud_ms = fm1_ms; break; } }

static void app_audio(int32_t *out, uint32_t n)
{
    static int32_t dip;                         /* 1: another order next block */
    uint32_t i, k, split = 0, late = 0, noisy = fxp(FX_TAPE, P_HISS) | fxp(FX_TAPE, P_NOISE);
    int32_t vol = par[P_VOLUME], p;
    uint32_t dirt, keys;                        /* keys: an LFO moves their volume or their place */
    glide_t *lev;
    if (smp_mute) {                             /* samples are being written: no voice may read them */
        for (i = 0; i < NVALL; i++) {
            voice[i].env = 0; voice[i].rising = 0; voice[i].seen = voice[i].trig; voice[i].z = voice[i].nz = 0;
            voice[i].last = voice[i].last_s = 0;
        }
        seq_block();                            /* (it sees the loops stop) */
        mute_seen++;
        return;
    }
    seq_block();
    { int32_t d = (int32_t)(midi_mod << 8) - mod_now; mod_now = iabs(d) < 64 ? (int32_t)(midi_mod << 8) : mod_now + d / 4; }
    lfo_block();
    voices_render();
    for (i = 0; i < 1u + NSEQ; i++) {
        if (bus_on >> i & 1u && par[P_FTYPE + i] && !(side_on >> i & 1u) && (filt[i].c1[1] | filt[i].c2[1])) {      /* (a stereo note is over: what its side still rings) */
            for (dirt = 0; dirt < HALF_FRAMES; dirt++) side[i][dirt] = 0;
            side_on |= 1u << i;
        }
        fx_filter(&filt[i], sum[i], side_on >> i & 1u ? side[i] : 0, n, par[P_FTYPE + i], (uint32_t)clamp((int32_t)(eff(P_CUT + i) << 8) + lfo_at(i, LT_CUT), 0, 127 << 8), (uint32_t)clamp(par[P_RES + i] + lfo_at(i, LT_RESO) / 256, 0, 127), bus_on >> i & 1u);
    }
    for (i = 0; i < 1u + NSEQ; i++) {           /* PAN: the middle is full on both sides, a turn takes the other side down */
        int32_t lv = i ? par[P_VOL1 + i - 1u] : 127;       /* (its volume with it: 127 changes nothing) */
        lv = lv == 127 ? 32768 : lv * lv * 2;
        if (par[P_LFO + 4u * i + 1u] && par[P_LFO + 4u * i + 3u] == LT_VOL) lv = mulq15w(lv, 32768 - (32767 * par[P_LFO + 4u * i + 1u] / 127 - lfo_at(i, LT_VOL)) / 2);     /* down from where it is, never over it */
        p = clamp((i ? par[P_PAN1 + i - 1u] : 64) * 256 + lfo_at(i, LT_PAN) / 2, 0, 127 * 256);
        glide_to(&pan_l[i], ((p <= 64 * 256 ? 32767 : (127 * 256 - p) * 65 / 32) * lv) >> 15);
        glide_to(&pan_r[i], ((p >= 64 * 256 ? 32767 : p * 511 / 256) * lv) >> 15);
    }
    keys = pan_l[0].now != 32767 << 8 || pan_r[0].now != 32767 << 8 || pan_l[0].step || pan_r[0].step;
    vol = mulq15(vol * vol * 2, midi_vol_q15());
    if (dip == 1) { for (i = 0; i < FX_ALL; i++) chain[i] = par[P_CHAIN + i]; dip = chain_ok(chain) ? 2 : 0; if (!dip) for (i = 0; i < FX_ALL; i++) chain[i] = (uint8_t)i; }
    else {
        dip = 0;
        if (chain_ok(&par[P_CHAIN])) for (i = 0; i < FX_ALL; i++) dip |= chain[i] != par[P_CHAIN + i];
    }
    for (k = 0; k < FX_ALL; k++) if (chain[k] <= FX_DRIVE) split = k + 1u;
    for (k = 0; k < split; k++) late |= chain[k] > FX_DRIVE;
    dirt = late | fxp(FX_REDUX, P_BITS) | fxp(FX_REDUX, P_RATE) | drive_on(fxp(FX_DRIVE, P_SATUR), fxp(FX_DRIVE, P_DRIVE));
    glide_to(&level, mulq15(vol, chord)); glide_to(&level_ch, chord); glide_to(&level_vol, vol);
    lev = dirt ? &level_ch : &level;
    if (dirt) level.now += level.step * (int32_t)n; else { level_ch.now += level_ch.step * (int32_t)n; level_vol.now += level_vol.step * (int32_t)n; }
    for (i = 0; i < n; i++)
    {
        int32_t g = glide(lev), l = sum[0][i], r = l;
        uint32_t q;
        if (side_on & 1u) { l += side[0][i]; r -= side[0][i]; }
        if (keys) { l = mulq15w(l, glide(&pan_l[0])); r = mulq15w(r, glide(&pan_r[0])); }
        for (q = 0; q < NSEQ; q++) {
            int32_t a = sum[1u + q][i], d = side_on >> (1u + q) & 1u ? side[1u + q][i] : 0;
            l += mulq15w(a + d, glide(&pan_l[1u + q]));
            r += mulq15w(a - d, glide(&pan_r[1u + q]));
        }
        l = clamp(l, -8300000, 8300000); r = clamp(r, -8300000, 8300000);         /* (resonances together) */
        mixbuf[2u * i] = (mulq15w(l, g) + 8) >> 4;
        mixbuf[2u * i + 1u] = (mulq15w(r, g) + 8) >> 4;
    }
    loud_wait = 100u;
    for (k = 0; k < FX_ALL; k++) {
        if (chain[k] == FX_TAPE && noisy) loud_look(n);     /* (before the tape: its hiss never ends; what rings after it goes unseen, so longer) */
        else if (noisy && loud_wait == 100u && k && chain[k - 1u] == FX_TAPE) loud_wait = 3000u;
        if (chain[k] > FX_DRIVE || dirt) fx_run(chain[k], n);
        if (dirt && k + 1u == split)
            for (i = 0; i < n; i++) { p = glide(&level_vol); mixbuf[2u * i] = mulq15w(mixbuf[2u * i], p); mixbuf[2u * i + 1u] = mulq15w(mixbuf[2u * i + 1u], p); }
    }
    if (!noisy) loud_look(n);
    if (dip) for (i = 0; i < n; i++) { int32_t g = (int32_t)(dip == 1 ? n - 1u - i : i) * (32768 / (int32_t)n); mixbuf[2u * i] = mulq15w(mixbuf[2u * i], g); mixbuf[2u * i + 1u] = mulq15w(mixbuf[2u * i + 1u], g); }
    click_add(mixbuf, n);
    limiter(mixbuf, out);
}

/* ---- notes (main loop) */
static uint32_t sq_cur[NSEQ], sq_edits;   /* each sequence's cursor; a count of the changes, for the screen */
static uint32_t rec_n;                          /* STEP REC: the notes being held for this step */
static uint8_t rec_held[CHORD];
static struct { step_t *st; uint32_t ms; uint8_t note, kept; } live[NV];   /* LIVE REC: the notes held, st 0: none */
static step_t *cur_step(void) { return &sq_step[sq_sel][sq_cur[sq_sel]]; }
static void sq_transpose(uint32_t s, int32_t d)         /* every note of a loop; past C1 or C8: an octave back in */
{
    uint32_t k, i;
    for (k = 0; k < 16u; k++)
        for (i = 0; i < CHORD; i++) {
            int32_t n = sq_step[s][k].n[i] + d;
            while (n < NOTE_LO) n += 12;
            while (n > NOTE_HI) n -= 12;
            sq_step[s][k].n[i] = (uint8_t)n;
        }
    sq_edits++;
}
static int sq_octave(uint32_t s, int32_t d)             /* a loop an octave up or down; 0: a note would leave C1..C8 */
{
    uint32_t k, i;
    for (k = 0; k < 16u; k++)
        for (i = 0; sq_step[s][k].on && i < sq_step[s][k].cnt; i++)
            if (sq_step[s][k].n[i] + d < NOTE_LO || sq_step[s][k].n[i] + d > NOTE_HI) return 0;
    sq_transpose(s, d);
    return 1;
}
static void root_moved(int32_t was)             /* ROOT turned: the loops that follow move with it (the keys add ROOT as they play) */
{
    uint32_t s;
    for (s = 0; s < NSEQ; s++) if (follows(s)) sq_transpose(s, (int32_t)par[P_ROOT] - was);
}
static int32_t step_last(void) { return par[P_LEN1 + sq_sel] - 1; }
static void cur_move(int32_t n) { int32_t len = step_last() + 1; sq_cur[sq_sel] = (uint32_t)((((int32_t)sq_cur[sq_sel] + n) % len + len) % len); rec_n = 0; sq_edits++; }
static int step_add(step_t *s, uint32_t note)   /* one more note in a step, low to high; 0: there already, or no room */
{
    uint32_t i, k, cnt = s->on ? s->cnt : 0u;
    for (i = 0; i < cnt; i++) if (s->n[i] == note) return 0;
    if (cnt >= CHORD) return 0;
    s->on = 0;
    for (i = 0; i < cnt && s->n[i] < note; i++) {}
    for (k = cnt; k > i; k--) { s->n[k] = s->n[k - 1u]; s->len[k] = s->len[k - 1u]; }
    s->n[i] = (uint8_t)note; s->len[i] = 1;
    s->cnt = (uint8_t)(cnt + 1u);
    s->on = 1;
    sq_edits++;
    return 1;
}
static void rec_on(uint32_t note)               /* the first key starts the step afresh, the ones held with it join */
{
    note = (uint32_t)clamp((int32_t)note, NOTE_LO, NOTE_HI);
    if (!rec_n) cur_step()->on = 0;
    if (step_add(cur_step(), (uint32_t)written(sq_sel, (int32_t)note))) rec_held[rec_n++] = (uint8_t)note;
}
static void live_on(uint32_t note)              /* into the step it is nearest to: the one that sounds, or the one to come */
{
    uint32_t s = sq_sel, at = sq[s].at, i;
    int32_t left = sq[s].left;
    uint32_t raw = note;
    if (!clk_run || note < NOTE_LO || note > NOTE_HI) return;
    note = (uint32_t)written(s, (int32_t)note);
    if (left <= sq[s].dur / 2) {
        at = step_next(s, at);
        if (skip_at[s] != at) { for (i = 0; i < CHORD; i++) skip[s][i] = 0; skip_at[s] = (uint8_t)at; }
        for (i = 0; i < CHORD && skip[s][i] && skip[s][i] != note; i++) {}
        if (i < CHORD) skip[s][i] = (uint8_t)note;      /* it sounds now: the loop leaves it out this once */
        if (sq[s].at == at) skip_at[s] = 255;           /* (the step came meanwhile) */
    }
    step_add(&sq_step[s][at], note);
    for (i = 0; i < NV && live[i].st; i++) {}
    if (i < NV) { live[i].st = &sq_step[s][at]; live[i].ms = fm1_ms; live[i].note = (uint8_t)raw; live[i].kept = (uint8_t)note; }
}
static void live_off(uint32_t note)             /* let go: how long it was, in steps */
{
    uint32_t i, k;
    for (i = 0; i < NV; i++)
        if (live[i].st && live[i].note == note) {
            uint32_t ms = fm1_ms - live[i].ms, half = 8u >> par[P_SPEED1 + (uint32_t)(live[i].st - sq_step[0]) / 16u];   /* half sixteenths a step */
            uint32_t len = ms > 60000u ? 16u : (ms * 2u / half * clock_bpm10() + 75000u) / 150000u;
            for (k = 0; k < live[i].st->cnt; k++) if (live[i].st->n[k] == live[i].kept) live[i].st->len[k] = (uint8_t)clamp((int32_t)len, 1, 16);
            live[i].st = 0;
            sq_edits++;
        }
}
static void rec_off(uint32_t note)              /* the last one let go: the next step */
{
    uint32_t i;
    note = (uint32_t)clamp((int32_t)note, NOTE_LO, NOTE_HI);
    for (i = 0; i < rec_n; i++)
        if (rec_held[i] == note) {
            rec_held[i] = rec_held[--rec_n];
            if (!rec_n) cur_move(1);
            return;
        }
}
static uint8_t hearing;                         /* the NOTE knob lets its note be heard */
static int arp_takes(void) { return par[P_AON] && rec != 1u && !hearing; }       /* (STEP REC writes the chord held, as it is) */
static void arp_key(uint32_t on, uint32_t note, uint32_t vel)
{
    uint32_t i = note >> 5, bit = 1u << (note & 31u), k, fresh;
    if (on) {
        fresh = par[P_AHOLD] && !arp_any(arp_down);            /* HOLD: the first key after all were let go starts another chord */
        arp_base[note] = (uint8_t)key_off(); arp_vel[note] = (uint8_t)vel; arp_down[i] |= bit; arp_set[i] |= bit;           /* (never empty in between: the beat goes on) */
        if (fresh) for (k = 0; k < 4u; k++) arp_set[k] = arp_down[k];
    } else {
        arp_down[i] &= ~bit;
        if (!par[P_AHOLD]) arp_set[i] &= ~bit;
    }
}
static void arp_unhold(void) { uint32_t k; for (k = 0; k < 4u; k++) arp_set[k] = arp_down[k]; }
static void arp_clear(void) { uint32_t k; for (k = 0; k < 4u; k++) arp_set[k] = arp_down[k] = 0; }
static void arp_turn(uint32_t on)               /* the notes held go over to it */
{
    uint32_t v;
    arp_clear();
    if (on) for (v = 0; v < NV; v++) if (voice[v].gate && !voice[v].arp && !voice[v].bus) { arp_key(1, voice[v].note, 100); voice[v].gate = 0; }
    par[P_AON] = on != 0;
}
static void note_play(uint32_t note, uint32_t vel)   /* with the keys' own sound; while REC is on, the loop's */
{
    uint32_t pick;
    if (note > 127u || !vel) return;
    if (vel > 127u) vel = 127u;
    if (arp_takes()) { arp_key(1, note, vel); return; }
    if (rec == 1u) rec_on(note); else if (rec) live_on(note);
    key_busy = 1;
    pick = key_voice(note);
    voice[pick].arp = 0;
    voice[pick].note = (uint8_t)note;
    voice[pick].bus = (uint8_t)(rec || hearing ? 1u + sq_sel : 0u);          /* (with REC on it sounds as the loop will: its envelope, filter, pan, volume) */
    voice[pick].age = ++ages;
    voice_pitch(pick, note, rec || hearing ? par[P_SEQSND1 + sq_sel] : par[P_SRC] ? par[P_SND] + 1u : 0u);
    voice[pick].peak = (int32_t)((32u + vel * 95u / 127u) * 132104u);   /* a soft note at a quarter */
    voice[pick].gate = 1;
    voice[pick].trig++;
    key_busy = 0;
}
static void note_stop(uint32_t note)
{
    uint32_t v;
    if (rec_n) rec_off(note);
    if (!arp_takes()) live_off(note);
    if (note < 128u) arp_key(0, note, 0);
    for (v = 0; v < NV; v++) if (voice[v].note == note && !voice[v].arp) voice[v].gate = 0;
}
static void all_off(void)
{
    uint32_t v;
    arp_clear();
    for (v = 0; v < NV; v++) { voice[v].gate = 0; live[v].st = 0; }
    clock_stop();
}

/* ---- the keys and MIDI in, from the main loop and while the screen draws */
#define KEY0 53u                                /* the first key: F3 */
static int32_t octave;
static uint32_t keys_was, idle_ok;
static uint32_t typed;                          /* the keys whose press was a letter of a name: no note, so no note off */
static uint8_t naming, type_q[8];
static uint32_t type_w, type_r;
static uint8_t held[27], held_out[27];          /* the note each key started, and whether it went out: OCT, SCALE may change meanwhile */
static void play_poll(uint32_t drawing)
{
    uint32_t keys = fm1_in.notes, k, chg = keys ^ keys_was;
    keys_was = keys;
    for (k = 0; k < 27u; k++)
        if (chg >> k & 1u) {
            uint32_t on = keys >> k & 1u, j;
            if (on && naming) { typed |= 1u << k; if (type_w - type_r < 8u) type_q[type_w++ & 7u] = (uint8_t)k; continue; }
            if (typed >> k & 1u) { typed &= ~(1u << k); continue; }
            if (on) { held[k] = (uint8_t)(scale_snap((int32_t)(KEY0 + k) + 12 * octave + par[P_ROOT]) + key_off() - par[P_ROOT]); held_out[k] = par[P_NOTES] & 2u && !arp_takes(); }         /* (the arpeggio sends its own) */
            else {                              /* under a scale two keys can play one note: it ends with the second */
                for (j = 0; j < 27u && !(j != k && (keys & ~typed) >> j & 1u && !(j > k && chg >> j & 1u) && held[j] == held[k]); j++) {}     /* (not one pressed just now: its note is not known yet) */
                if (j < 27u) continue;
            }
            if (held_out[k]) midi_send((on ? 0x90u : 0x80u) | midi_out_ch(), held[k], on ? 100u : 0u);
            from_panel = 1; mk_note(on, held[k], 100); from_panel = 0;
        }
    midi_poll(drawing);
    for (; arp_er != arp_ew; arp_er++) if (rec == 2u) { if (arp_ev[arp_er & 15u].on) live_on(arp_ev[arp_er & 15u].note); else live_off(arp_ev[arp_er & 15u].note); }
    while (mo_er != mo_ew) {                    /* what the loops and the clock left to send */
        uint32_t r = mo_er & 255u;
        midi_send(mo_ev[r][0], mo_ev[r][1], mo_ev[r][2]);
        mo_er++;
    }
}

/* ---- the projects: NBLOB of them, a sector each. A save erases one, some 50 ms with the interrupts off, so only when
 * nothing is heard. The power-on loads the one saved last */
#define SAVE_VER 11u                            /* another meaning of par or the steps: another number */
#define NAME_MAX 12u
static struct {                                 /* par: npar of them, the rest is room for later ones */
    uint32_t stamp;                             /* counts the saves */
    uint16_t snd[1u + NSEQ];                    /* the sounds chosen, by name: the list may be another one by then. 0: the sine */
    uint8_t ver, npar;
    char name[NAME_MAX + 1u];
    uint8_t par[192], step[NSEQ][16][2u + 2u * CHORD];
    int8_t octave;
} store;
/* 1.3 and 1.4 (9), 1.5 to 1.7 (10): less room for par, the rest the same */
static const struct { uint8_t ver, room; } OLD_PAR[2] = {{10, 128}, {9, 64}};
_Static_assert(NPAR <= sizeof store.par && sizeof store <= SECTOR_MAX, "a project");
static struct { uint32_t stamp; char name[NAME_MAX + 1u]; } proj[NBLOB];        /* stamp 0: free */
static uint8_t par_init[NPAR];                  /* INIT: what par starts as */
static int32_t proj_now = -1;                   /* the one loaded, -1: INIT */
static uint32_t clean, import_old;              /* what was loaded or saved last, to see a change; a save of 1.0..1.2 came in */

static uint32_t hash(uint32_t h, const void *p, uint32_t n) { const uint8_t *b = p; while (n--) h = (h ^ *b++) * 16777619u; return h; }
static uint16_t snd_hash(uint32_t i)            /* of sound i, 0 the sine */
{
    uint32_t h, n = 0;
    const char *t;
    if (!i || (int32_t)i > sound_n()) return 0;
    for (t = sound_name((int32_t)i - 1); t[n]; n++) {}
    h = hash(2166136261u, t, n);
    h = (h ^ h >> 16) & 0xFFFFu;
    return (uint16_t)(h ? h : 1u);
}
static uint32_t snd_find(uint32_t h)            /* the sine, if it is gone */
{
    uint32_t i;
    for (i = 1; h && (int32_t)i <= sound_n(); i++) if (snd_hash(i) == h) return i;
    return 0;
}
static void project_pack(void)                  /* the music into store */
{
    uint32_t i, k;
    memset(&store, 0, sizeof store);
    store.ver = SAVE_VER; store.npar = NPAR;
    for (i = 0; i < NPAR; i++) store.par[i] = par[i];
    store.snd[0] = snd_hash(par[P_SND] + 1u);
    for (i = 0; i < NSEQ; i++) store.snd[1u + i] = snd_hash(par[P_SEQSND1 + i]);
    for (i = 0; i < NSEQ * 16u; i++) {
        const step_t *s = &sq_step[i >> 4][i & 15u];
        uint8_t *p = store.step[i >> 4][i & 15u];
        p[0] = s->on; p[1] = s->cnt;
        for (k = 0; k < CHORD; k++) { p[2u + k] = s->n[k]; p[2u + CHORD + k] = s->len[k]; }
    }
}
static uint32_t project_sum(void) { project_pack(); return hash(2166136261u, &store, sizeof store); }
static int project_changed(void) { return project_sum() != clean; }
static void project_unpack(const uint8_t *from, uint32_t np, const uint8_t *p)   /* np parameters, the rest as INIT has them; p: the steps, 0: none */
{
    uint32_t i, k;
    for (i = 0; i < NPAR; i++) par[i] = (uint8_t)clamp(i < np ? from[i] : par_init[i], par_min(i), par_max(i));
    if (np <= P_FOLLOW && np > P_AMODE && from[P_AMODE] >= 3u && from[P_AMODE] <= 6u)       /* (2.0, 2.1: RANDOM was 3) */
        par[P_AMODE] = from[P_AMODE] == 3u ? AM_RANDOM : (uint8_t)(from[P_AMODE] - 1u);
    if (!chain_ok(&par[P_CHAIN])) for (i = 0; i < FX_ALL; i++) par[P_CHAIN + i] = (uint8_t)i;
    if (use_n(par[P_USE]) > USE_MAX) par[P_USE] = USE_INIT;
    for (i = 0; i < NSEQ * 16u; i++) {
        step_t *s = &sq_step[i >> 4][i & 15u];
        s->on = 0;
        s->cnt = (uint8_t)(p ? clamp(p[1], 1, CHORD) : 1);
        for (k = 0; k < CHORD; k++) { s->n[k] = (uint8_t)(p ? clamp(p[2u + k], NOTE_LO, NOTE_HI) : 60); s->len[k] = (uint8_t)(p ? clamp(p[2u + CHORD + k], 1, 16) : 1); }
        if (p) { s->on = p[0] != 0; p += 2u + 2u * CHORD; }
    }
    for (i = 0; i < NSEQ; i++) sq_cur[i] = 0;
}
static int project_read(uint32_t i)
{
    if (blob_load(i, &store, sizeof store)) {
        uint32_t k, o, gap = 0, end = (uint32_t)((uint8_t *)&store.octave - (uint8_t *)&store) + 1u;
        uint8_t *b = (uint8_t *)&store;
        for (o = 0; o < 2u; o++) {
            gap = sizeof store.par - OLD_PAR[o].room;
            if (!blob_load(i, &store, sizeof store - gap) && store.ver == OLD_PAR[o].ver) break;
        }
        if (o == 2u) return -1;
        for (k = end; k-- > (uint32_t)(store.step[0][0] - b);) b[k] = b[k - gap];
        for (k = OLD_PAR[o].room; k < sizeof store.par; k++) store.par[k] = 0;
        store.ver = SAVE_VER;
    }
    return store.ver != SAVE_VER || !store.stamp ? -1 : 0;
}
/* a sound has the envelope it had as long as nobody turned it: a sample comes in at once, a sine a little softer */
static void env_default(uint32_t track, uint32_t snd) { volatile uint8_t *e = &par[P_ENV + 4u * track]; e[0] = snd ? 0 : 25; e[1] = 70; e[2] = 127; e[3] = snd ? 57 : 60; }
static int env_is_default(uint32_t track, uint32_t snd) { const volatile uint8_t *e = &par[P_ENV + 4u * track]; return e[0] == (snd ? 0 : 25) && e[1] == 70 && e[2] == 127 && e[3] == (snd ? 57 : 60); }
static uint32_t track_snd(uint32_t t) { return t ? par[P_SEQSND1 + t - 1u] : par[P_SRC] ? par[P_SND] + 1u : 0u; }
static void track_snd_set(uint32_t t, uint32_t snd)
{
    int plain = env_is_default(t, track_snd(t));
    if (t) par[P_SEQSND1 + t - 1u] = (uint8_t)snd;
    else { if (snd) par[P_SND] = (uint8_t)(snd - 1u); par[P_SRC] = snd > 0; }
    if (plain) env_default(t, snd);
}
static void env_from_old(void)                  /* to 1.4 one envelope for every sine, one for every sample */
{
    uint32_t t;
    for (t = 0; t < 1u + NSEQ; t++) {
        uint32_t z = track_snd(t);
        env_default(t, z);
        par[P_ENV + 4u * t] = par[z ? P_SATT : P_ATTACK]; par[P_ENV + 4u * t + 3u] = par[z ? P_SREL : P_RELEASE];
    }
}
static int project_load(int32_t i)              /* the loops stand still; -1: INIT */
{
    uint32_t k, c = par[P_CLOCK], n = par[P_NOTES];
    if (i >= 0) {
        if (project_read((uint32_t)i)) return -1;
        project_unpack(store.par, store.npar, store.step[0][0]);
        k = snd_find(store.snd[0]);
        if (k) par[P_SND] = (uint8_t)(k - 1u); else { par[P_SND] = 0; par[P_SRC] = 0; }
        for (k = 0; k < NSEQ; k++) par[P_SEQSND1 + k] = (uint8_t)snd_find(store.snd[1u + k]);
        if (store.npar <= P_ENV) env_from_old();
        octave = clamp(store.octave, -2, 2);
    } else {
        project_unpack(par_init, NPAR, 0);
        par[P_CLOCK] = (uint8_t)c; par[P_NOTES] = (uint8_t)n;           /* (how the synth is wired, not music) */
        octave = 0;
    }
    arp_clear();
    proj_now = i; midi_mod = 0; midi_bend = 0;
    clean = project_sum();
    return 0;
}
static int project_save(uint32_t i, const char *name)
{
    static const uint8_t moved = SAVE_VER;
    uint32_t k, top = 0;
    int rc;
    if (i >= NBLOB) return -1;
    for (k = 0; k < NBLOB; k++) if (proj[k].stamp > top) top = proj[k].stamp;
    clean = project_sum();
    for (k = 0; name[k]; k++) store.name[k] = name[k];
    store.stamp = top + 1u;
    store.octave = (int8_t)octave;
    rc = blob_save(i, &store, sizeof store);
    if (rc) { proj[i].stamp = 0; clean = ~clean; proj_now = -1; return rc; }           /* (the sector was erased: what was in it is gone) */
    proj[i].stamp = store.stamp;
    memcpy(proj[i].name, store.name, sizeof proj[i].name);
    proj_now = (int32_t)i;
    if (import_old) { import_old = 0; settings_save(&moved, 1); }       /* the old save has moved: not twice */
    return 0;
}
static int project_delete(uint32_t i)
{
    static const uint8_t none = 0;
    if (i >= NBLOB) return -1;
    proj[i].stamp = 0;
    if (proj_now == (int32_t)i) { proj_now = -1; clean = ~project_sum(); }              /* the music stays, saved nowhere */
    return blob_save(i, &none, 1);
}
static void load_all(void)                      /* at power-on */
{
    uint32_t i, k, last = 0;
    int32_t at = -1;
    uint8_t *b = (uint8_t *)&store;
    for (i = 0; i < NPAR; i++) par_init[i] = par[i];
    for (i = 0; i < NBLOB; i++)
        if (!project_read(i)) {
            proj[i].stamp = store.stamp;
            memcpy(proj[i].name, store.name, NAME_MAX);
            if (store.stamp > last) { last = store.stamp; at = (int32_t)i; }
        }
    project_load(at);
    if (at >= 0) return;
    /* what 1.0, 1.1 and 1.2 kept, one for all, in the settings: ver, par, the steps, the octave */
    static const struct { uint8_t ver, npar; } OLD[3] = {{8, P_BITS}, {7, P_VOL1}, {6, P_LEN1}};
    for (k = 0; k < 3u; k++) {
        uint32_t n = 1u + OLD[k].npar + sizeof store.step + 1u;
        if (settings_load(b, n) || b[0] != OLD[k].ver) continue;
        project_unpack(b + 1, OLD[k].npar, b + 1 + OLD[k].npar);
        env_from_old();
        octave = clamp((int8_t)b[n - 1u], -2, 2);
        clean = ~project_sum();
        import_old = 1;                         /* app_init has it saved as a project, once it is quiet */
        return;
    }
}

/* ---- the screen: a title, a picture, the knobs */
#define C_BG RGB(0, 0, 0)
#define C_TEXT RGB(224, 230, 236)
#define C_SOFT RGB(120, 130, 144)
#define C_RAIL RGB(48, 56, 68)
static const uint16_t KC[4] = {RGB(90, 220, 200), RGB(110, 160, 255), RGB(250, 180, 80), RGB(230, 130, 200)};
#define C_REC RGB(255, 80, 70)
static const char *const NAME[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
#define GH 100
enum { PG_HOME, PG_PROJ, PG_NAME, PG_REDUX, PG_DRIVE, PG_EQ, PG_REVERB, PG_DELAY, PG_TAPE, PG_GLOBAL, PG_SCALE, PG_WHEELS, PG_CHAIN, PG_MIXER, PG_ENV, PG_FILT, PG_LFO, PG_ARP, PG_SEQ1, PG_SEQ4 = PG_SEQ1 + 3, NPAGE };
static const struct { const char *title; uint8_t id[4]; const char *knob[4]; } PAGE[NPAGE] = {
    {"KEYS", {P_WHEEL, P_MOD, P_VOLUME, P_ARPFOL}, {"BEND", "MOD", "VOLUME", "ARP"}},
    {"PROJECTS", {P_PROJ, P_NONE, P_NONE, P_NONE}, {"PROJECT", "", "", ""}},
    {"PROJECT NAME", {P_CURSOR, P_LETTER, P_NONE, P_NONE}, {"PLACE", "LETTER", "", ""}},
    {"BIT + SAMPLE RATE", {P_BITS, P_RATE, P_NONE, P_NONE}, {"BITS", "RATE", "", ""}},
    {"DRIVE", {P_DRIVE, P_SATUR, P_TONE, P_NONE}, {"DRIVE", "SATUR", "TONE", ""}},
    {"EQ", {P_PEQ, P_PEQ + 1, P_PEQ + 2, P_BAND}, {"FREQ", "GAIN", "Q", "BAND"}},
    {"REVERB", {P_RV_MIX, P_RV_SIZE, P_RV_DAMP, P_RV_PRE}, {"MIX", "SIZE", "DAMP", "PREDLY"}},
    {"DELAY", {P_DL_MIX, P_DL_TIME, P_DL_FB, P_DL_WIDE}, {"MIX", "TIME", "REPEATS", "WIDTH"}},
    {"TAPE SIMULATION", {P_HISS, P_EQ, P_FLUT, P_NOISE}, {"HISS", "EQ", "FLUTTER", "NOISE"}},
    {"GLOBAL", {P_BPM, P_SYNC, P_CLICK, P_SWING}, {"BPM", "DL SYNC", "CLICK", "SWING"}},
    {"SCALE", {P_SCALE, P_ROOT, P_CLOCK, P_NOTES}, {"SCALE", "ROOT", "CLOCK", "NOTES"}},
    {"BEND + MOD", {P_BEND, P_BACK, P_MOD_TO, P_MOD_BY}, {"RANGE", "RETURN", "MOD TO", "AMOUNT"}},
    {"FX ORDER", {P_FXAT, P_FXTO, P_FXUSE, P_NONE}, {"EFFECT", "PLACE", "USE", ""}},
    {"MIXER", {P_VOL1, P_VOL1 + 1, P_VOL1 + 2, P_VOL1 + 3}, {"SEQ 1", "SEQ 2", "SEQ 3", "SEQ 4"}},
    {"ENVELOPE", {P_ENV, P_ENV + 1, P_ENV + 2, P_ENV + 3}, {"ATTACK", "DECAY", "SUSTAIN", "RELEASE"}},
    {"FILTER", {P_FTYPE, P_CUT, P_RES, P_NONE}, {"TYPE", "CUTOFF", "RESO", ""}},
    {"LFO", {P_LFO, P_LFO + 1, P_LFO + 2, P_LFO + 3}, {"RATE", "DEPTH", "WAVE", "TO"}},
    {"ARPEGGIO", {P_AMODE, P_ARATE, P_ARANGE, P_AGATE}, {"MODE", "RATE", "RANGE", "GATE"}},
    {"SEQ 1", {P_STEP, P_NOTE, P_LAST1, P_PAN1}, {"STEP", "NOTE", "LAST", "PAN"}},
    {"SEQ 2", {P_STEP, P_NOTE, P_LAST1 + 1, P_PAN1 + 1}, {"STEP", "NOTE", "LAST", "PAN"}},
    {"SEQ 3", {P_STEP, P_NOTE, P_LAST1 + 2, P_PAN1 + 2}, {"STEP", "NOTE", "LAST", "PAN"}},
    {"SEQ 4", {P_STEP, P_NOTE, P_LAST1 + 3, P_PAN1 + 3}, {"STEP", "NOTE", "LAST", "PAN"}},
};
static uint32_t page;
#define ON_SEQ (page >= PG_SEQ1)
static int32_t cpu = -1, cpu_guess;             /* %, -1: not known */
static int32_t load_guess(void)                 /* in the browser, where there is nothing to measure */
{
    uint32_t v, n = base_cost();
    for (v = 0; v < NVALL; v++) if (voice[v].env) n += voice_cost(voice[v].z);
    return (int32_t)(n + 50u) / 100;
}
/* the list of the projects: INIT, then the ones there are; and the name being written */
static int32_t proj_at;                         /* the line of the list, 0 INIT */
static char name_buf[NAME_MAX + 1u];
static uint32_t name_at, name_new;              /* the place; name_new: the name proposed is untouched, a letter starts another */
static int32_t proj_last(void) { uint32_t i; int32_t n = 0; for (i = 0; i < NBLOB; i++) n += proj[i].stamp != 0; return n; }
static int32_t proj_slot(int32_t at)            /* of line at; -1: INIT */
{
    uint32_t i;
    if (at > 0) for (i = 0; i < NBLOB; i++) if (proj[i].stamp && !--at) return (int32_t)i;
    return -1;
}
static int32_t proj_line(int32_t slot) { int32_t i, n = 0; if (slot < 0) return 0; for (i = 0; i <= slot; i++) n += proj[i].stamp != 0; return n; }
static const char *proj_name(int32_t slot) { return slot < 0 ? "INIT" : proj[slot].name; }
static int same(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }
static uint32_t name_len(void) { uint32_t n = 0; while (name_buf[n]) n++; return n; }
static int32_t name_last(void) { uint32_t n = name_len(); return (int32_t)(n < NAME_MAX ? n : NAME_MAX - 1u); }
static int32_t letter_of(char c) { return c >= 'A' && c <= 'Z' ? c - 'A' + 1 : c >= '0' && c <= '9' ? c - '0' + 27 : c == '-' ? 37 : 0; }
static char letter(int32_t i) { return (char)(!i ? ' ' : i < 27 ? 'A' + i - 1 : i < 37 ? '0' + i - 27 : '-'); }
static uint32_t rv_ms(void) { uint32_t t = par[P_RV_TYPE]; return RV_MS[par[P_RV_SIZE]] * (t == RV_ROOM ? 36u : t == RV_HALL ? 150u : 100u) / 100u; }
static uint32_t band, fx_at;                    /* the band of the equalizer, the place in the chain that are shown */
static const char *const FX_NAME[FX_ALL] = {"BIT+RATE", "DRIVE", "EQ", "REVERB", "DELAY", "TAPE"};
static int32_t val(uint32_t id) { return id == P_BAND ? (int32_t)band : id == P_FXUSE ? par[P_USE] >> par[P_CHAIN + fx_at] & 1 : id == P_FXAT || id == P_FXTO ? (int32_t)fx_at : id == P_STEP ? (int32_t)sq_cur[sq_sel] : id == P_NOTE ? cur_step()->n[0]
                                               : id == P_WHEEL ? midi_bend / 64 : id == P_MOD ? (int32_t)midi_mod : id == P_PROJ ? proj_at : id == P_CURSOR ? (int32_t)name_at : id == P_LETTER ? letter_of(name_buf[name_at]) : par[id]; }
static uint32_t trk;                            /* whose envelope and filter are shown: 0 the keys, 1.. the sequences */
static uint32_t knob_id(uint32_t k)             /* TIME turns the division while the delay is synced, an LFO's RATE too; ENVELOPE, FILTER and LFO have a set for each track */
{
    uint32_t id = PAGE[page].id[k];
    if (id != P_NONE && (page == PG_ENV || page == PG_LFO)) id += 4u * trk;
    if (page == PG_EQ && k < 3u) id += 4u * band;
    if (page == PG_LFO && !k && par[P_LSYNC + trk]) id = P_LSYNC + trk;
    if (id != P_NONE && page == PG_FILT) id += trk;
    return id == P_DL_TIME && par[P_SYNC] ? P_DL_DIV : id;
}

static char *put(char *p, const char *a);
static char *put_u(char *p, uint32_t v);
static char *put_note(char *p, uint32_t n) { p = put(p, NAME[n % 12u]); return n >= 12u ? put_u(p, n / 12u - 1u) : p; }
static char *put(char *p, const char *a) { while (*a) *p++ = *a++; *p = 0; return p; }
static char *put_u(char *p, uint32_t v)
{
    char b[10];
    uint32_t n = 0;
    do { b[n++] = (char)('0' + v % 10u); v /= 10u; } while (v);
    while (n) *p++ = b[--n];
    *p = 0;
    return p;
}
static void put_time(char *p, uint32_t ms)      /* 350 ms, 1.25 s, 12.5 s */
{
    if (ms < 1000u) { put(put_u(p, ms), " ms"); return; }
    p = put_u(p, ms / 1000u);
    *p++ = '.';
    *p++ = (char)('0' + ms / 100u % 10u);
    if (ms < 10000u) *p++ = (char)('0' + ms / 10u % 10u);
    put(p, " s");
}
static const char *const FT_NAME[FT_TYPES] = {"OFF", "LOW", "HIGH", "BAND"}, *const FT_LONG[FT_TYPES] = {"OFF", "LOW PASS", "HIGH PASS", "BAND PASS"};
static const char *const MOD_NAME[M_ALL] = {"VIBRATO", "CUTOFF", "CUT ALL", "DRIVE", "BITS", "RATE", "REVERB", "DELAY", "FLUTTER"};
static const char *const LW_NAME[LW_ALL] = {"SINE", "TRI", "SAW UP", "SAW DN", "SQUARE", "RANDOM", "DRIFT"}, *const LT_NAME[LT_ALL] = {"PITCH", "VOLUME", "PAN", "CUTOFF", "RESO"};
static void put_hz(char *s, uint32_t hz)        /* 820 Hz, 1.25k, 12.5k */
{
    if (hz < 1000u) { put(put_u(s, hz), " Hz"); return; }
    s = put_u(s, hz / 1000u); *s++ = '.'; *s++ = (char)('0' + hz / 100u % 10u);
    if (hz < 10000u) *s++ = (char)('0' + hz / 10u % 10u);
    put(s, "k");
}
static void value_text(uint32_t id, char *s)
{
    uint32_t v = (uint32_t)val(id);
    if (id == P_STEP) put_u(s, v + 1u);
    else if (id == P_NOTE) {                       /* a chord: its lowest note, and how many more */
        const step_t *st = cur_step();
        if (!st->on) put(s, "--");
        else { s = put_note(s, v); if (st->cnt > 1u) put_u(put(s, "+"), st->cnt - 1u); }
    }
    else if (id == P_PROJ) { if (v) put_u(s, v); else put(s, "INIT"); }
    else if (id == P_CURSOR) put_u(s, v + 1u);
    else if (id == P_LETTER) { s[0] = letter((int32_t)v); s[1] = 0; if (!v) put(s, name_buf[name_at] ? "SPACE" : "--"); }
    else if (id == P_SCALE) put(s, SCALES[v].tag);
    else if (id == P_ROOT) put(s, NAME[v]);
    else if (id == P_CLOCK || id == P_NOTES) put(s, v == 0u ? "OFF" : v == 1u ? "IN" : v == 2u ? "OUT" : "IN+OUT");
    else if (IS_LAST(id)) put(put_u(s, v), "%");
    else if ((id >= P_PAN1 && id <= P_PAN4)) {
        if (v == 64u) put(s, "MID"); else put_u(put(s, v < 64u ? "L" : "R"), v < 64u ? ((64u - v) * 100u + 32u) / 64u : ((v - 64u) * 100u + 31u) / 63u);
    }
    else if (id >= P_ENV && id < P_FTYPE && (id - P_ENV) % 4u != 2u) put_time(s, (id - P_ENV) % 4u ? REL_MS[v] : ATT_MS[v]);
    else if (id >= P_FTYPE && id < P_CUT) put(s, FT_NAME[v]);
    else if (id >= P_CUT && id < P_RES) put_hz(s, CUT_HZ[v]);
    else if (IS_LFO(id, 0u)) {                  /* 0.65 Hz, 12.5 Hz */
        v = LFO_CHZ[v]; s = put_u(s, v / 100u); *s++ = '.'; *s++ = (char)('0' + v / 10u % 10u);
        if (v < 1000u) *s++ = (char)('0' + v % 10u);
        put(s, " Hz");
    }
    else if (id == P_BAND || id == P_FXTO) put_u(s, v + 1u);
    else if (id == P_FXUSE) put(s, v ? "ON" : "OFF");
    else if (id == P_FXAT) put(s, FX_NAME[par[P_CHAIN + v]]);
    else if (IS_PEQ(id, 0u)) put_hz(s, CUT_HZ[v]);
    else if (IS_PEQ(id, 1u)) {                  /* +3.5 dB */
        uint32_t h = (uint32_t)iabs((int32_t)v - EQ_FLAT);
        s = put_u(put(s, v > EQ_FLAT ? "+" : h ? "-" : ""), h / 2u); *s++ = '.'; *s++ = h & 1u ? '5' : '0'; put(s, " dB");
    }
    else if (IS_PEQ(id, 2u)) { v = 30u * (pitch_q16((int32_t)v * 1958) >> 4) >> 12; s = put_u(s, v / 100u); *s++ = '.'; *s++ = (char)('0' + v / 10u % 10u); *s++ = (char)('0' + v % 10u); *s = 0; }
    else if (IS_LFO(id, 2u)) put(s, LW_NAME[v]);
    else if (id == P_ARPFOL) put(s, v ? "FOLLOW" : "OFF");
    else if (id == P_AMODE) put(s, ARP_MODE[v]);
    else if (id == P_ARATE) put(s, ARP_RATE[v]);
    else if (id == P_ARANGE) put(put_u(s, v), " OCT");
    else if (id == P_AGATE || id == P_SWING) put(put_u(s, v), "%");
    else if (IS_LFO(id, 3u)) put(s, LT_NAME[v]);
    else if (IS_LSYNC(id)) put(s, LDIV_NAME[v]);
    else if (id == P_BEND) put(put_u(s, v), " ST");
    else if (id == P_BACK) put(s, v ? "ON" : "OFF");
    else if (id == P_MOD_TO) put(s, MOD_NAME[v]);
    else if (id == P_MOD_BY) { int32_t by = ((int32_t)v - 64) * 100 / 63; if (by < -100) by = -100; put(put_u(put(s, by < 0 ? "-" : "+"), (uint32_t)iabs(by)), "%"); }
    else if (id == P_WHEEL) {                   /* semitones */
        uint32_t c = (uint32_t)(iabs(midi_bend) + 1) * par[P_BEND] * 25u / 2048u;                       /* 1/100 of one */
        s = put_u(put(s, c ? midi_bend < 0 ? "-" : "+" : ""), c / 100u);
        *s++ = '.'; *s++ = (char)('0' + c / 10u % 10u); *s++ = (char)('0' + c % 10u); *s = 0;
    }
    else if (id == P_RV_SIZE) put_time(s, rv_ms());
    else if (id == P_RV_PRE) put(put_u(s, v * 2u), " ms");
    else if (id == P_DL_TIME) put_time(s, DLY_MS[v]);
    else if (id == P_DL_DIV) put(s, DIV_NAME[div_now()]);
    else if (id == P_BPM) put_u(s, v);
    else if (id == P_SYNC || id == P_CLICK) put(s, v ? "ON" : "OFF");
    else if (!v && (id == P_RV_MIX || id == P_DL_MIX || (id >= P_HISS && id <= P_NOISE) || id == P_BITS || id == P_RATE || id == P_DRIVE || id == P_SATUR || id == P_DL_WIDE || (id >= P_VOL1 && id <= P_VOL4))) put(s, "OFF");
    else if (id == P_BITS) put(put_u(s, 16u - v), " BIT");
    else if (id == P_RATE) {
        v = (crush_inc(v) * 441u + 32768u) / 65536u;                  /* in 100 Hz */
        if (v < 10u) put(put_u(s, v * 100u), " Hz"); else { s = put_u(s, v / 10u); *s++ = '.'; *s++ = (char)('0' + v % 10u); put(s, "k"); }
    }
    else put(put_u(s, (v * 100u + 63u) / 127u), "%");
}
static void dot(int32_t x, int32_t y, int32_t r, uint16_t c)
{
    int32_t dx, dy;
    for (dy = -r; dy <= r; dy++) for (dx = -r; dx <= r; dx++) if (dx * dx + dy * dy <= r * r + r) cv_pset(x + dx, y + dy, c);
}
static void draw_knob(uint32_t k)
{
    uint32_t id = knob_id(k), i, on, w = PAGE[page].id[3] != P_NONE ? 60u : 80u;
    int32_t c = (int32_t)w / 2;
    char s[16];
    if (w * k >= 240u) return;
    cv_begin(w, 84, C_BG);
    if (id == P_NONE) { cv_blit(w * k, 150); return; }
    on = (uint32_t)((val(id) - par_min(id)) * 60 / (par_max(id) > par_min(id) ? par_max(id) - par_min(id) : 1));
    for (i = 0; i <= 60u; i++) {                /* three quarters of a turn, from bottom left */
        uint32_t ph = 0x60000000u + i * 0x03333333u;
        dot(c + ((sine_i(ph + 0x40000000u) * 20) >> 15), 24 + ((sine_i(ph) * 20) >> 15), i == on ? 4 : 1, i == on ? C_TEXT : i < on ? KC[k] : C_RAIL);
    }
    value_text(id, s);
    cv_text(c - (text_w(&FONT_S, s) >> 1), 48, &FONT_S, s, C_TEXT);
    cv_text(c - (text_w(&FONT_S, PAGE[page].knob[k]) >> 1), 66, &FONT_S, PAGE[page].knob[k], KC[k]);
    cv_blit(w * k, 150);
}
static const char *toast;                       /* for a moment instead of the title */
static uint32_t toast_ms;
enum { Q_NONE, Q_COPY, Q_LOAD, Q_DELETE, Q_REPLACE };
static uint8_t saving, deleting, asking;        /* SAVE and a DELETE wait for silence; the question on the screen */
static uint32_t save_to, delete_at;             /* the project they are about */
static char save_name[NAME_MAX + 1u];
static const char *title(void) { return page == PG_HOME ? proj_name(proj_now) : PAGE[page].title; }
static void draw_head(void)
{
    char s[12], *p = put(s, "OCT ");
    int32_t x, w;
    uint16_t c = cpu < 70 ? C_SOFT : cpu < 90 ? KC[2] : C_REC;   /* amber from 70, red from 90 */
    cv_begin(240, 24, C_BG);
    cv_text(8, 4, &FONT_S, saving ? "SAVES WHEN QUIET" : deleting ? "DELETES WHEN QUIET" : toast ? toast : title(), saving || deleting || toast ? KC[2] : C_TEXT);
    if (octave) { *p++ = octave < 0 ? '-' : '+'; *p++ = (char)('0' + iabs(octave)); } else *p++ = '0';
    *p = 0;
    w = text_w(&FONT_S, s);
    x = text_w(&FONT_S, title()) + 18;
    if (x < 112 - w / 2) x = 112 - w / 2;
    if (!saving && !deleting && !toast && !naming && x + w < 166) cv_text(x, 4, &FONT_S, s, C_SOFT);
    if (cuts && fm1_ms - cut_ms < 2000u) { put(s, "CPU MAX"); c = C_REC; }
    else if (cpu < 0) put(s, "CPU --"); else put(put_u(put(s, cpu_guess ? "CPU ~" : "CPU "), (uint32_t)cpu), "%");
    cv_text(232 - text_w(&FONT_S, s), 4, &FONT_S, s, c);
    cv_rect(0, 23, 240, 1, C_RAIL);
    cv_blit(0, 0);
}

static void knob_line(int32_t x, int32_t y, const char *knob, const char *v, uint16_t c);
static void draw_wave(void)                     /* HOME: the sound of the keys; the sum of what sounds, still, 440 Hz as four cycles (a sample's notes too, as sines); the notes under it */
{
    static int32_t ys[240];
    int32_t x, y, last = 50, pk = 34000;        /* a chord is fitted into the height */
    uint32_t v, n;
    char s[48], *p = s;
    knob_line(8, 0, "PRESETS", par[P_SRC] ? sound_name(par[P_SND]) : "SINE", KC[0]);
    cv_rect(0, 50, 240, 1, C_RAIL);
    for (x = 0; x < 240; x++) {
        for (y = 0, v = 0; v < NVALL; v++)
            if (voice[v].env) y += (sine_i((voice[v].z ? NOTE_INC[voice[v].note % 12u] >> (10u - voice[v].note / 12u) : voice[v].inc) / 3u * 5u * (uint32_t)x) * (voice[v].env >> 13)) >> 11;   /* Q15 a note */
        ys[x] = y;
        if (iabs(y) > pk) pk = iabs(y);
    }
    for (x = 0; x < 240; x++) {
        y = 50 - ys[x] / (pk / 28);
        if (!x) last = y;
        cv_line(x ? x - 1 : 0, last, x, y, KC[0]);
        cv_line(x ? x - 1 : 0, last + 1, x, y + 1, KC[0]);
        last = y;
    }
    *p = 0;
    for (n = 0; n < 128u; n++)                  /* low to high */
        for (v = 0; v < NV; v++)
            if (voice[v].gate && voice[v].note == n) {
                if (p != s) *p++ = ' ';
                p = put_note(p, n);
            }
    cv_text(120 - (text_w(&FONT_S, s) >> 1), 82, &FONT_S, s, C_TEXT);
}
static void draw_projects(void)                 /* INIT and the projects, four at a time */
{
    int32_t k, n = proj_last() + 1, top = clamp(proj_at - 1, 0, n > 4 ? n - 4 : 0);
    for (k = top; k < n && k < top + 4; k++) {
        int32_t y = 19 * (k - top), lit = k == proj_at, slot = proj_slot(k);
        const char *t = slot != proj_now ? "" : project_changed() ? "CHANGED" : "LOADED";
        if (lit) cv_rect(8, y, 224, 18, KC[0]);
        cv_text(14, y + 1, &FONT_S, proj_name(slot), lit ? C_BG : C_TEXT);
        cv_text(226 - text_w(&FONT_S, t), y + 1, &FONT_S, t, lit ? C_BG : C_SOFT);
    }
    cv_text(8, 82, &FONT_S, "SEL: LOAD", C_SOFT);
    if (proj_at) cv_text(232 - text_w(&FONT_S, "EDIT: DELETE"), 82, &FONT_S, "EDIT: DELETE", C_SOFT);
}
static void draw_name(void)                     /* twelve places; the letters are the 27 keys, left to right */
{
    uint32_t i, n = name_len();
    char c[2] = {0, 0};
    for (i = 0; i < NAME_MAX; i++) {
        int32_t x = 12 + 18 * (int32_t)i;
        cv_rect(x, 6, 17, 24, i == name_at ? KC[1] : RGB(26, 30, 36));
        c[0] = name_buf[i];
        if (i < n) cv_text(x + 8 - (text_w(&FONT_S, c) >> 1), 10, &FONT_S, c, i == name_at ? C_BG : C_TEXT);
    }
    cv_text(12, 40, &FONT_S, "KEYS: A TO Z, SPACE", C_SOFT);
    cv_text(12, 60, &FONT_S, "EDIT: ERASE A LETTER", C_SOFT);
    cv_text(12, 82, &FONT_S, "SAVE: OK", C_TEXT);
    cv_text(228 - text_w(&FONT_S, "HOME: CANCEL"), 82, &FONT_S, "HOME: CANCEL", C_SOFT);
}
static void knob_line(int32_t x, int32_t y, const char *knob, const char *v, uint16_t c)   /* a knob's name, and what it is set to */
{
    cv_text(x, y, &FONT_S, knob, C_SOFT);
    cv_text(x + text_w(&FONT_S, knob) + 8, y, &FONT_S, v, c);
}
static void draw_redux(void)                    /* 220 frames of a 400 Hz sine, as BITS and RATE leave it */
{
    uint32_t ph = 65536u, inc = crush_inc(par[P_RATE]);
    int32_t x, y, h = 0, last = 0;
    cv_rect(8, 46, 224, 1, C_RAIL);
    for (x = 0; x < 224; x++) {
        int32_t in = (sine_i((uint32_t)x * 38956944u) * 5) >> 4;
        ph += inc;
        if (ph >= 65536u) { ph &= 65535u; h = crush(in, 16 - par[P_BITS]); }
        cv_pset(8 + x, 46 - in / 240, C_SOFT);
        y = 46 - h / 240;
        if (!x) last = y;
        cv_line(8 + x, last, 8 + x, y, KC[0]); cv_line(8 + x, last + 1, 8 + x, y + 1, KC[0]);
        last = y;
    }
}
static void draw_drive(void)                    /* two turns of a sine, and what the two curves make of it */
{
    int32_t x, y, last = 0, sg = satur_gain(par[P_SATUR]), sc = shape_back(SOFT, sg), dg = drive_gain(par[P_DRIVE]), dc = shape_back(HARD, dg), b = par[P_SATUR] * 70;
    cv_rect(8, 46, 224, 1, C_RAIL);
    for (x = 0; x < 224; x++) {
        int32_t in = (sine_i((uint32_t)x * 38347922u) * 13) >> 5, u;
        u = par[P_SATUR] ? ((shape(SOFT, ((in * sg) >> 8) + b) - shape(SOFT, b)) * sc) >> 12 : in;
        if (par[P_DRIVE]) u = (shape(HARD, (u * dg) >> 8) * dc) >> 12;
        cv_pset(8 + x, 46 - in / 340, C_SOFT);
        y = 46 - u / 340;
        if (!x) last = y;
        cv_line(8 + x, last, 8 + x, y, KC[2]); cv_line(8 + x, last + 1, 8 + x, y + 1, KC[2]);
        last = y;
    }
}
static void draw_reverb(void)                   /* the tail over 6 s: as high as MIX, as long as SIZE */
{
    static const char *const T[RV_TYPES] = {"ROOM", "HALL", "PLATE", "SHIMMER"};
    int32_t x, h = par[P_RV_MIX] * 70 << 8, i;
    int32_t loss = (int32_t)(65536u * 13u / (rv_ms() / 6u + 1u));   /* 6.9 x 50 ms a bar, slowed for the eye */
    cv_rect(8, 92, 224, 1, C_RAIL);
    if (loss > 60000) loss = 60000;
    knob_line(8, 0, "TYPE", T[par[P_RV_TYPE]], KC[0]);
    for (x = 8 + par[P_RV_PRE] * 2 / 7; x < 232; x += 4) {   /* (PREDELAY: 36 dots at most) */
        i = (h / 127) >> 8;
        if (i) cv_rect(x, 92 - i, 2, i, KC[0]);
        h -= ((h >> 8) * loss) >> 8;
    }
}
static void draw_delay(void)                    /* the note, then its repeats, over 3 s */
{
    int32_t h = par[P_DL_MIX] * 80 / 127, ms = (int32_t)delay_ms(), t = ms, x;
    cv_rect(8, 92, 224, 1, C_RAIL);
    cv_rect(8, 12, 4, 80, C_SOFT);
    h <<= 8;
    while ((x = 8 + t * 224 / 3000) < 229 && h >> 8) {
        cv_rect(x, 92 - (h >> 8), ms < 60 ? 1 : 4 + (ms > 150 ? par[P_DL_WIDE] / 12 : 0), h >> 8, KC[1]);
        h = (h * (par[P_DL_FB] * 232 >> 7)) >> 8;
        t += ms;
    }
}
static void draw_tape(void)                     /* the loop between two reels, its splice going round; dust for HISS and NOISE */
{
    static uint32_t rnd = 77u;
    int32_t k, i, turn = (int32_t)tp_turn, y0 = 18, y1 = 78;
    int32_t p = turn * 384 / (int32_t)TP_LOOP, x, y, sway = ((sine_i(tp_lfo[0]) * par[P_FLUT]) >> 15) * 5 / 127;
    uint16_t c = par[P_EQ] > 84 ? RGB(120, 84, 60) : par[P_EQ] > 42 ? RGB(150, 104, 70) : RGB(180, 124, 80);
    cv_line(66, y0, 174, y0 + sway, c); cv_line(66, y0 + 1, 174, y0 + 1 + sway, c);
    cv_line(66, y1, 174, y1 - sway, c); cv_line(66, y1 + 1, 174, y1 + 1 - sway, c);
    for (k = 0; k < 2; k++) {
        int32_t cx = k ? 174 : 66;
        for (i = 0; i < 96; i++) {              /* the reel's rim, then three spokes that turn with the tape */
            uint32_t ph = (uint32_t)i * 44739243u;
            cv_rect(cx + ((sine_i(ph + 0x40000000u) * 30) >> 15), 48 + ((sine_i(ph) * 30) >> 15), 2, 2, c);
        }
        for (i = 0; i < 3; i++) {
            uint32_t ph = (uint32_t)i * 1431655765u + (tape_on() ? (uint32_t)turn * 47934902u : 0u);
            cv_line(cx, 48, cx + ((sine_i(ph + 0x40000000u) * 22) >> 15), 48 + ((sine_i(ph) * 22) >> 15), C_SOFT);
        }
        dot(cx, 48, 5, C_TEXT);
    }
    if (p < 108) { x = 66 + p; y = y0; }        /* the splice: along the top, round, back along the bottom, round */
    else if (p < 192) { uint32_t ph = 0xC0000000u + (uint32_t)(p - 108) * 25565282u; x = 174 + ((sine_i(ph + 0x40000000u) * 30) >> 15); y = 48 + ((sine_i(ph) * 30) >> 15); }
    else if (p < 300) { x = 174 - (p - 192); y = y1; }
    else { uint32_t ph = 0x40000000u + (uint32_t)(p - 300) * 25565282u; x = 66 + ((sine_i(ph + 0x40000000u) * 30) >> 15); y = 48 + ((sine_i(ph) * 30) >> 15); }
    if (tape_on()) cv_rect(x - 2, y - 2, 6, 6, KC[2]);
    for (i = 0; i < (par[P_HISS] + par[P_NOISE]) / 5; i++) {
        rnd = rnd * 1664525u + 1013904223u;
        cv_pset((int32_t)(rnd >> 24) * 240 / 256, (int32_t)(rnd >> 16 & 255u) * GH / 256, i & 1 ? C_SOFT : C_TEXT);
    }
}
static void draw_global(void)                   /* the tempo, big, and what the delay makes of it */
{
    char s[32], *p = put(put_u(s, (clock_bpm10() + 5u) / 10u), " BPM");
    if (clk_ext()) cv_text(120 - (text_w(&FONT_S, "MIDI CLOCK") >> 1), 0, &FONT_S, "MIDI CLOCK", KC[2]);
    cv_text(120 - (text_w(&FONT_L, s) >> 1), 16, &FONT_L, s, KC[0]);
    p = put(s, "DELAY ");
    if (par[P_SYNC]) p = put(put(p, DIV_NAME[div_now()]), " = ");
    put_time(p, delay_ms());
    cv_text(120 - (text_w(&FONT_S, s) >> 1), 66, &FONT_S, s, par[P_SYNC] ? KC[1] : C_SOFT);
}
static void draw_wheels(void)                   /* the two wheels as they stand, and what they do */
{
    int32_t y = 44 - midi_bend * 28 / 8192, i, by = par[P_MOD_BY] - 64;
    char s[32];
    for (i = 0; i < 2; i++) { cv_rect(14 + 30 * i, 10, 16, 68, RGB(26, 30, 36)); cv_rect(14 + 30 * i, i ? 72 - (int32_t)midi_mod * 56 / 127 : y - 3, 16, 6, KC[i]); }
    put(put(put_u(put(s, "BEND +-"), par[P_BEND]), par[P_BEND] > 1u ? " SEMITONES" : " SEMITONE"), "");
    cv_text(84, 6, &FONT_S, s, KC[0]);
    cv_text(84, 24, &FONT_S, par[P_BACK] ? "BACK ON ITS OWN" : "STAYS PUT", C_SOFT);
    put(put(s, "MOD: "), par[P_MOD_TO] == M_CUT ? "KEYS' CUTOFF" : par[P_MOD_TO] == M_CUTS ? "EVERY CUTOFF" : MOD_NAME[par[P_MOD_TO]]);
    cv_text(84, 48, &FONT_S, s, KC[1]);
    for (i = 0; i <= (int32_t)NSEQ && !(par[P_FTYPE + i] && (!i || par[P_MOD_TO] == M_CUTS)); i++) {}
    cv_text(84, 66, &FONT_S, (par[P_MOD_TO] == M_CUT || par[P_MOD_TO] == M_CUTS) && i > (int32_t)NSEQ ? "FILTER OFF: SEE ENV" : !by ? "AMOUNT AT 0" : by > 0 ? "GOES UP" : par[P_MOD_TO] == M_VIB ? "" : "GOES DOWN", C_SOFT);
}
static const char *trk_name(void) { return trk ? PAGE[PG_SEQ1 + trk - 1u].title : "KEYS"; }
static void draw_env(void)                      /* up, down to SUSTAIN, held, let go; as wide as the knobs say */
{
    const volatile uint8_t *e = &par[P_ENV + 4u * trk];
    int32_t x = 8, i, w, top = 24, h = 66, s = e[2] * e[2] * h / 16129, y, last = top + h;
    uint16_t c = trk ? KC[trk - 1u] : KC[0];
    knob_line(8, 0, "PRESETS", trk_name(), c);
    cv_rect(8, 92, 224, 1, C_RAIL);
    w = 2 + e[0] * 56 / 127;
    cv_line(x, top + h, x + w, top, c); cv_line(x, top + h + 1, x + w, top + 1, c); x += w; last = top;
    for (w = 4 + e[1] * 56 / 127, i = 1; i <= w; i++, x++) { y = top + (h - s) - (h - s) * (w - i) / w * (w - i) / w; cv_line(x, last, x + 1, y, c); cv_line(x, last + 1, x + 1, y + 1, c); last = y; }
    cv_rect(x, last, 40, 2, c); x += 40;
    for (w = 4 + e[3] * 60 / 127, i = 1; i <= w; i++, x++) { y = top + h - s * (w - i) / w * (w - i) / w; cv_line(x, last, x + 1, y, c); cv_line(x, last + 1, x + 1, y + 1, c); last = y; }
}
static uint32_t arp_drawn;                      /* the notes it was drawn with */
static uint32_t arp_look(void) { return arp_set[0] ^ arp_set[1] * 3u ^ arp_set[2] * 5u ^ arp_set[3] * 7u; }
static void draw_arp(void)                      /* the first 16 notes of what is held (of C E G if nothing is), low to high */
{
    static const uint32_t CEG[4] = {0, 1u << 28, 1u << 0 | 1u << 3, 0};
    const volatile uint32_t *set = arp_any(arp_set) ? arp_set : CEG;
    uint32_t i, r = 0x51F15EEDu, on = par[P_AON], k = 0;
    int32_t n[16], last = -1, dir = 1, lo = 999, hi = -1;
    arp_drawn = arp_look();
    knob_line(8, 0, "ARP", on ? "ON" : "OFF", on ? KC[0] : C_SOFT);
    knob_line(232 - text_w(&FONT_S, "SEL: HOLD") - 8 - text_w(&FONT_S, par[P_AHOLD] ? "ON" : "OFF"), 0, "SEL: HOLD", par[P_AHOLD] ? "ON" : "OFF", par[P_AHOLD] ? KC[2] : C_SOFT);
    for (i = 0; i < 16u; i++) {
        r ^= r << 13; r ^= r >> 17; r ^= r << 5;
        n[i] = arp_next(set, par[P_AMODE], par[P_ARANGE], &last, &dir, &k, r >> 8);
        if (n[i] < 0) return;                   /* (let go just now) */
        if (n[i] < lo) lo = n[i];
        if (n[i] > hi) hi = n[i];
    }
    cv_rect(8, 94, 224, 1, C_RAIL);
    for (i = 0; i < 16u; i++) cv_rect(8 + 14 * (int32_t)i, hi > lo ? 86 - (n[i] - lo) * 60 / (hi - lo) : 56, 2 + 12 * par[P_AGATE] / 100, 5, on ? KC[0] : C_SOFT);
}
static void draw_lfo(void)                      /* two turns of it (a random one: eight), as high as DEPTH says, and where it is */
{
    static const int8_t R[9] = {40, -90, 110, -20, 75, -120, 15, 95, -60};
    uint32_t w = par[P_LFO + 4u * trk + 2u], to = par[P_LFO + 4u * trk + 3u], on = par[P_LFO + 4u * trk + 1u], x;
    int32_t y, last = 0;
    uint16_t c = trk ? KC[trk - 1u] : KC[0];
    char s[32], *p = s;
    knob_line(8, 0, "PRESETS", trk_name(), c);
    p = par[P_LSYNC + trk] ? "BPM" : "FREE";
    knob_line(224 - text_w(&FONT_S, "SYNC") - text_w(&FONT_S, p), 0, "SYNC", p, c);
    cv_rect(8, 50, 224, 1, C_RAIL);
    for (x = 0; x < 224u; x++) {
        uint32_t i = x / 28u, ph = w >= LW_RANDOM ? x % 28u * 0x09249249u : x % 112u * 0x02492492u;
        y = 50 - lfo_wave(w, ph, R[i] * 256, R[i + 1u] * 256) * (int32_t)on / 127 * 27 / 32768;
        if (x) { cv_line(7 + (int32_t)x, last, 8 + (int32_t)x, y, on ? c : C_SOFT); cv_line(7 + (int32_t)x, last + 1, 8 + (int32_t)x, y + 1, on ? c : C_SOFT); }
        last = y;
    }
    if (on) dot(8 + (int32_t)((lfo[trk].ph >> 16) * (w >= LW_RANDOM ? 28u : 112u) >> 16), 50 - lfo[trk].out * (int32_t)on / 127 * 27 / 32768, 4, C_TEXT);
    p = s;
    if (!on) put(s, "DEPTH AT 0: OFF");
    else if (to >= LT_CUT && !par[P_FTYPE + trk]) put(s, "FILTER OFF: SEE ENV");
    else if (to == LT_PITCH) {
        x = on * on * 1200u / 16129u;
        p = put_u(put(p, "PITCH +-"), x / 100u); *p++ = '.'; *p++ = (char)('0' + x / 10u % 10u); *p++ = (char)('0' + x % 10u); put(p, " SEMITONES");
    } else put(put(p, "MOVES "), LT_NAME[to]);
    cv_text(8, 83, &FONT_S, s, on && !(to >= LT_CUT && !par[P_FTYPE + trk]) ? c : C_SOFT);
}
static int32_t lg256(uint64_t v)                /* log2, Q8 */
{
    int32_t n = 0;
    if (!v) return -99999;
    while (v >> 32) { v >>= 1; n += 256; }
    while (!(v >> 31)) { v <<= 1; n -= 256; }
    return n + (int32_t)(v >> 23 & 255u) + 31 * 256;
}
static void draw_eq(void)                       /* what the bands do together, 30 Hz to 18 kHz, 18 dB each way; a dot for each */
{
    static const char *const TYPE[EQ_TYPES] = {"BELL", "LO SHELF", "HI SHELF"};
    const char *t = TYPE[par[P_PEQ + 4u * band + 3u]];
    char s[12];
    uint32_t b, x;
    int32_t last = 0;
    put_u(put(s, "BAND "), band + 1u);
    knob_line(8, 0, "PRESETS", s, KC[band]);
    knob_line(224 - text_w(&FONT_S, "TYPE") - text_w(&FONT_S, t), 0, "TYPE", t, KC[band]);
    cv_rect(8, 57, 224, 1, C_RAIL);
    for (x = 0; x <= 224u; x += 2u) {
        int32_t db = 0, y;                      /* 256: 3 dB */
        for (b = 0; b < EQ_BANDS; b++) {
            const volatile uint8_t *e = &par[P_PEQ + 4u * b];
            int32_t h = e[1] - EQ_FLAT;
            uint64_t a = pitch_q16(h * 2041), q = eq_iq(e[2] << 8), up, dn, x2, c;
            int64_t d, f;
            if (!h) continue;
            x2 = pitch_q16(2 * clamp(((int32_t)x * 127 - e[0] * 224) * 16, -72 * 4096, 48 * 4096));       /* (f / FREQ)^2, Q16 */
            if (e[3] == EQ_BELL) {
                uint64_t n = a * q >> 16, m = pitch_q16(-h * 2041) * q >> 16;
                d = (int64_t)x2 - 65536; up = (uint64_t)(d * d) + (n * n >> 16) * x2; dn = (uint64_t)(d * d) + (m * m >> 16) * x2;
            } else {
                d = (int64_t)a - (int64_t)x2; f = 65536 - (int64_t)(a * x2 >> 16); c = ((q * q >> 16) * a >> 16) * x2;
                up = (uint64_t)(e[3] == EQ_LOW ? d * d : f * f) + c; dn = (uint64_t)(e[3] == EQ_LOW ? f * f : d * d) + c;
                db += h * 2041 * 2 / 192;     /* A^2 */
            }
            db += lg256(up) - lg256(dn);
        }
        y = clamp(57 - db * 34 / 1531, 20, 95);
        if (x) { cv_line(6 + (int32_t)x, last, 8 + (int32_t)x, y, C_TEXT); cv_line(6 + (int32_t)x, last + 1, 8 + (int32_t)x, y + 1, C_TEXT); }
        last = y;
    }
    for (b = 0; b < EQ_BANDS; b++) dot(8 + par[P_PEQ + 4u * b] * 224 / 127, 57 - (par[P_PEQ + 4u * b + 1u] - EQ_FLAT) * 34 / EQ_FLAT, b == band ? 4 : 2, KC[b]);
}
static void draw_chain(void)                    /* the effects, the first at the top, and the ticks */
{
    uint32_t i;
    char s[8];
    for (i = 0; i < FX_ALL; i++) {
        uint32_t fx = par[P_CHAIN + i], lit = i == fx_at, use = par[P_USE] >> fx & 1u;
        int32_t y = 16 * (int32_t)i;
        uint16_t c = lit ? C_BG : use ? C_TEXT : C_SOFT;
        if (lit) cv_rect(8, y, 136, 16, KC[0]);
        put_u(s, i + 1u);
        cv_text(14, y, &FONT_S, s, lit ? C_BG : C_SOFT);
        cv_rect(32, y + 3, 11, 11, c); cv_rect(33, y + 4, 9, 9, lit ? KC[0] : C_BG);
        if (use) { cv_line(34, y + 8, 37, y + 11, c); cv_line(34, y + 7, 37, y + 10, c); cv_line(37, y + 11, 44, y + 3, c); cv_line(37, y + 10, 44, y + 2, c); }
        cv_text(52, y, &FONT_S, FX_NAME[fx], c);
    }
    put_u(put(put_u(s, use_n(par[P_USE])), " OF "), USE_MAX);
    cv_text(156, 0, &FONT_S, s, use_n(par[P_USE]) == USE_MAX ? KC[2] : C_TEXT);
    cv_text(156, 32, &FONT_S, "EDIT: TICK", C_SOFT);
    cv_text(156, 64, &FONT_S, "SEL: RESET", C_SOFT);
}
static void draw_filter(void)                   /* what passes, 30 Hz to 18 kHz, 36 dB down to the line */
{
    uint32_t type = par[P_FTYPE + trk], x;
    int32_t cut = par[P_CUT + trk], k = filt_k(par[P_RES + trk]), y, last = 0;
    uint16_t c = trk ? KC[trk - 1u] : KC[0];
    knob_line(8, 0, "PRESETS", trk_name(), c);
    knob_line(224 - text_w(&FONT_S, "TYPE") - text_w(&FONT_S, FT_LONG[type]), 0, "TYPE", FT_LONG[type], c);
    cv_rect(8, 94, 224, 1, C_RAIL);
    for (x = 0; x <= 224u; x += 2u) {
        uint32_t x2 = pitch_q16(2 * clamp(((int32_t)x * 127 - cut * 224) * 16, -47 * 4096, 47 * 4096));     /* (f / cutoff)^2, Q16: 110.7 semitones over the 127 */
        int64_t d = (int64_t)x2 - 65536;
        uint64_t k2 = ((uint64_t)k * (uint64_t)k >> 16) * x2, all = (uint64_t)(d * d) + k2;
        int32_t db = type == FT_OFF ? 0 : lg256(type == FT_LOW ? (uint64_t)1 << 32 : type == FT_HIGH ? (uint64_t)x2 * x2 : k2) - lg256(all);      /* 256: 3 dB */
        if (type == FT_LOW || type == FT_HIGH) db += 2 * (lg256((uint64_t)filt_comp(k)) - 12 * 256);
        y = clamp(52 - db * 44 / 3072, 20, 94);
        if (x) { cv_line(6 + (int32_t)x, last, 8 + (int32_t)x, y, type ? c : C_SOFT); cv_line(6 + (int32_t)x, last + 1, 8 + (int32_t)x, y + 1, type ? c : C_SOFT); }
        last = y;
    }
}
static uint32_t fol_at;                         /* SCALE page: the loop SEL ticks */
static void draw_scale(void)                    /* the scale's twelve semitones from the root; the MIDI switches */
{
    static const char *const T[2] = {"CLOCK", "NOTES"};
    char s[24];
    uint32_t i;
    put(put(put(s, NAME[par[P_ROOT]]), " "), SCALES[par[P_SCALE]].name);
    if (!par[P_SCALE]) put(s, SCALES[0].name);
    cv_text(8, 0, &FONT_S, s, KC[0]);
    {
        char f[8] = "OFF";
        if (par[P_ROOTSEQ]) put_u(put(f, "SEQ "), par[P_ROOTSEQ]);
        knob_line(224 - text_w(&FONT_S, "ROOT") - text_w(&FONT_S, f), 0, "ROOT", f, par[P_ROOTSEQ] ? KC[par[P_ROOTSEQ] - 1u] : C_SOFT);
    }
    for (i = 0; i < 12u; i++) {
        uint32_t in = SCALES[par[P_SCALE]].mask >> i & 1u;
        cv_rect(18 + 17 * (int32_t)i, 22, 15, 16, !in ? RGB(26, 30, 36) : i ? KC[0] : C_TEXT);
    }
    for (i = 0; i < 2u; i++) {
        uint32_t v = par[P_CLOCK + i];
        int32_t y = 44 + 18 * (int32_t)i;
        cv_text(18, y, &FONT_S, T[i], C_SOFT);
        cv_text(84, y, &FONT_S, v & 1u ? "IN ON" : "IN OFF", v & 1u ? KC[2u + i] : C_SOFT);
        cv_text(158, y, &FONT_S, v & 2u ? "OUT ON" : "OUT OFF", v & 2u ? KC[2u + i] : C_SOFT);
    }
    cv_text(18, 80, &FONT_S, "FOLLOW", C_SOFT);              /* the loops ROOT moves; PRESETS picks, SEL ticks */
    for (i = 0; i < NSEQ; i++) {
        char n[2] = {(char)('1' + i), 0};
        cv_text(90 + 34 * (int32_t)i, 80, &FONT_S, n, par[P_FOLLOW] >> i & 1u ? KC[i] : RGB(70, 76, 86));
        if (i == fol_at) cv_rect(88 + 34 * (int32_t)i, 95, 12, 2, C_TEXT);
    }
}
static char *put_ms(char *p, uint32_t tenths)   /* 5 ms, 1.2 ms */
{
    p = put_u(p, tenths / 10u);
    if (tenths < 100u && tenths % 10u) { *p++ = '.'; *p++ = (char)('0' + tenths % 10u); }
    return put(p, " ms");
}
static void draw_mixer(void)                    /* a fader over each knob; in it how loud the loop is now */
{
    int32_t q, k;
    for (q = 0; q < (int32_t)NSEQ; q++) {
        int32_t x = 60 * q + 30, v = par[P_VOL1 + q], y = 88 - v * 80 / 127, e = 0;
        for (k = 0; k < (int32_t)SQV; k++) if (voice[(int32_t)NV + q * (int32_t)SQV + k].env > e) e = voice[(int32_t)NV + q * (int32_t)SQV + k].env;
        e = (e >> 17) * v / 107 * 80 / 127;     /* (a loop's note climbs to 107) */
        if (e > 80) e = 80;
        cv_rect(x - 5, 8, 10, 80, RGB(26, 30, 36));
        cv_rect(x - 5, 88 - e, 10, e, KC[q]);
        cv_rect(x - 14, y - 3, 28, 6, C_SOFT);
        cv_rect(x - 14, y - 1, 28, 2, C_TEXT);
    }
}
static void seq_line(int32_t x, int32_t y, const char *knob, const char *v) { knob_line(x, y, knob, v, KC[sq_sel]); }
static void draw_seq(void)                      /* 16 columns, the last that plays as wide as LAST; under them its settings and what LAST does */
{
    static const char *const SPEED[4] = {"1/4x", "1/2x", "1x", "2x"};
    int32_t s = (int32_t)sq_sel, len = par[P_LEN1 + s], k, j, lo = 127, hi = 0, mid, last = par[P_LAST1 + s], d = last_u(sq_sel) - step_u(sq_sel);
    uint32_t run = clk_run, tenths, i;
    char b[40], *p = b;
    for (k = 0; k < 16; k++)
        for (i = 0; sq_step[s][k].on && i < sq_step[s][k].cnt; i++) { int32_t n = sq_step[s][k].n[i]; if (n < lo) lo = n; if (n > hi) hi = n; }
    if (hi < lo) lo = hi = 60;
    if (hi - lo < 12) { mid = (hi + lo) / 2; lo = mid - 6; hi = mid + 6; }
    for (k = 15; k >= 0; k--) {                 /* (from the right: a long last step lies over the ones that do not play) */
        int32_t x = 6 + 13 * k, w = k == len - 1 ? 13 * last / 100 - 1 : 12;
        int on = run && sq[s].at == (uint32_t)k, cur = sq_cur[s] == (uint32_t)k;
        if (k >= len) { cv_rect(x, 0, 12, 38, RGB(8, 9, 12)); continue; }
        if (k == len - 1 && w > 12) cv_rect(x, 0, w + 1, 38, C_BG);
        cv_rect(x, 0, w, 38, on ? RGB(52, 64, 80) : k & 4 ? RGB(16, 18, 22) : RGB(26, 30, 36));
        if (rec == 2u ? on : cur) cv_rect(x, 40, w, 3, rec ? C_REC : C_TEXT);
    }
    for (k = 0; k < 16; k++)
        for (i = 0; sq_step[s][k].on && i < sq_step[s][k].cnt; i++)   /* (a chord's notes thinner, so close ones stay apart) */
            for (j = 0; j < (k < len ? sq_step[s][k].len[i] : 1); j++) {   /* (a long one goes on over the next steps, and round) */
                int32_t c = k < len ? (k + j) % len : k, w = c == len - 1 ? 13 * last / 100 - 1 : 12, wide = sq_step[s][k].cnt > 1u ? 3 : 5;
                if (k >= len && 13 * (k - len + 1) < 13 * last / 100) continue;   /* (under the long last step) */
                cv_rect(6 + 13 * c - (j && c), 33 - (sq_step[s][k].n[i] - lo) * 32 / (hi - lo), w + (j && c), wide,
                        k >= len ? C_RAIL : run && sq[s].at == (uint32_t)c ? C_TEXT : KC[s]);
            }
    k = par[P_SEQSND1 + s];
    seq_line(8, 45, "PRESETS", k ? sound_name(k - 1) : "SINE");
    put(put_u(b, (uint32_t)len), len > 1 ? " STEPS" : " STEP");
    seq_line(8, 63, "SELECT", b);
    seq_line(224 - text_w(&FONT_S, SPEED[par[P_SPEED1 + s]]) - text_w(&FONT_S, "SPEED"), 63, "SPEED", SPEED[par[P_SPEED1 + s]]);
    if (rec) p = put(p, rec == 2u ? "LIVE REC: PLAY ALONG" : "STEP REC: NOTE OR CHORD");
    else {                                      /* a sixteenth is 15000 / BPM ms */
        tenths = ((uint32_t)iabs(d) / (STEP_U / 100) * 15000u + clock_bpm10() / 2u) / clock_bpm10();
        p = put(p, d < 0 ? "LOOP -" : "LOOP +");
        put_ms(p, tenths);
        cv_text(8, 81, &FONT_S, b, C_SOFT);
        if (!s || len != par[P_LEN1] || par[P_SPEED1 + s] != par[P_SPEED1]) return;   /* (how late on SEQ 1: only where both go round alike) */
        tenths = (uint32_t)sq_shift[s] / (uint32_t)(step_u(0) / 10);
        p = put_u(put(b, "SHIFT "), tenths / 10u);
        *p++ = '.'; *p++ = (char)('0' + tenths % 10u); *p = 0;
        cv_text(232 - text_w(&FONT_S, b), 81, &FONT_S, b, run ? KC[1] : C_SOFT);
        return;
    }
    cv_text(120 - (text_w(&FONT_S, b) >> 1), 81, &FONT_S, b, rec ? C_REC : C_TEXT);
}
static uint32_t ask_to;                         /* the loop SEL would copy to */
static void draw_ask(void)
{
    const char *const T[5] = {asking == Q_COPY ? "PRESETS: TO ANOTHER ONE" : asking == Q_LOAD ? "CHANGES ARE NOT SAVED" : asking == Q_REPLACE ? "THE NAME IS TAKEN" : "",
                              "NO", "YES", "OCT-", "OCT+"};
    uint32_t i;
    char q[32];
    if (asking == Q_COPY) put(put_u(put(put_u(put(q, "COPY SEQ "), sq_sel + 1u), " TO SEQ "), ask_to + 1u), "?");
    else put(put(put(q, asking == Q_LOAD ? "LOAD " : asking == Q_DELETE ? "DELETE " : "REPLACE "), asking == Q_REPLACE ? save_name : proj_name(proj_slot(proj_at))), "?");
    cv_text(120 - (text_w(&FONT_S, q) >> 1), 0, &FONT_S, q, C_TEXT);
    cv_text(120 - (text_w(&FONT_S, T[0]) >> 1), 82, &FONT_S, T[0], C_SOFT);
    for (i = 0; i < 2u; i++) {
        int32_t c = i ? 170 : 70;
        cv_rect(c - 38, 22, 76, 28, i ? KC[0] : C_RAIL);
        cv_text(c - (text_w(&FONT_S, T[1u + i]) >> 1), 28, &FONT_S, T[1u + i], i ? C_BG : C_TEXT);
        cv_text(c - (text_w(&FONT_S, T[3u + i]) >> 1), 54, &FONT_S, T[3u + i], C_SOFT);
    }
}
static void draw_steps(void) { cv_begin(240, 44, C_BG); draw_seq(); cv_blit(0, 36); }          /* the grid alone: a step has come */
static void draw_picture(void)
{
    cv_begin(240, GH, C_BG);
    if (asking) draw_ask();
    else if (page == PG_HOME) draw_wave(); else if (page == PG_PROJ) draw_projects(); else if (page == PG_NAME) draw_name(); else if (page == PG_REDUX) draw_redux(); else if (page == PG_DRIVE) draw_drive(); else if (page == PG_REVERB) draw_reverb();
    else if (page == PG_DELAY) draw_delay(); else if (page == PG_TAPE) draw_tape(); else if (page == PG_GLOBAL) draw_global();
    else if (page == PG_SCALE) draw_scale(); else if (page == PG_WHEELS) draw_wheels(); else if (page == PG_ENV) draw_env(); else if (page == PG_FILT) draw_filter(); else if (page == PG_LFO) draw_lfo(); else if (page == PG_ARP) draw_arp(); else if (page == PG_EQ) draw_eq(); else if (page == PG_CHAIN) draw_chain(); else if (page == PG_MIXER) draw_mixer(); else draw_seq();
    cv_blit(0, 36);
}

static uint32_t page_drawn = ~0u, t_draw, t_cpu, was, knob_ms[4], redraw, edits_drawn, at_drawn, aud_ms, run_drawn, bpm_drawn;
static int32_t wheel_drawn;
static uint32_t mod_drawn, wheel_draw_ms;
static uint32_t turned, pic_due, pic_ms;      /* the knobs turned and not drawn yet; the picture waits for them */
#define PIC_MS 70u                              /* from one picture to the next while a knob turns: it takes 32 to send */
static uint8_t aud_note;                        /* the NOTE knob lets its note be heard, while the loops are still */
static int32_t oct_drawn = 99;
static void say(const char *s) { toast = s; toast_ms = fm1_ms; oct_drawn = 99; }
static void app_init(void)
{
    samples_load(); load_all();
    if (import_old) { saving = 1; save_to = 0; put(save_name, "OLD SAVE"); }
    lcd_fill(0, 0, 240, 240, C_BG);
}

/* ---- SAVE: a name, then the project it goes to; and the way back */
static uint32_t name_from;                      /* the page to go back to */
static int32_t load_at;                         /* a line of the list to load once the loops stand still; -1: none */
static uint32_t loading;
static void name_open(void)                     /* it proposes the name it has; an INIT gets the first SONG number that is free */
{
    uint32_t i, n = 1;
    if (proj_now >= 0) put(name_buf, proj[proj_now].name);
    else for (;; n++) {
        put_u(put(name_buf, "SONG "), n);
        for (i = 0; i < NBLOB && !(proj[i].stamp && same(proj[i].name, name_buf)); i++) {}
        if (i == NBLOB) break;
    }
    name_from = page; page = PG_NAME;
    naming = 1; name_new = 1; type_r = type_w;
    name_at = (uint32_t)name_last();
}
static void name_type(uint32_t key)             /* a key: 0..25 the letters, 26 a space */
{
    if (name_new) { name_buf[0] = 0; name_at = 0; name_new = 0; }
    if (!name_buf[name_at]) name_buf[name_at + 1u] = 0;
    name_buf[name_at] = letter(key < 26u ? (int32_t)key + 1 : 0);
    if (name_at < NAME_MAX - 1u) name_at++;
}
static void name_erase(void)                    /* the letter at the place, past the end the last one */
{
    uint32_t i;
    name_new = 0;
    if (!name_buf[name_at]) { if (!name_at) return; name_at--; }
    for (i = name_at; name_buf[i]; i++) name_buf[i] = name_buf[i + 1u];
}
static void save_start(void) { saving = 1; deleting = 0; toast = 0; oct_drawn = 99; page = name_from; }
static void name_done(void)
{
    uint32_t i, n;
    int32_t free = -1;
    const char *from = name_buf;
    while (*from == ' ') from++;
    put(save_name, from);
    for (n = 0; save_name[n]; n++) {}
    while (n && save_name[n - 1u] == ' ') save_name[--n] = 0;
    if (!n) { say("TYPE A NAME"); return; }
    if (same(save_name, "INIT")) { say("INIT STAYS EMPTY"); return; }
    for (i = 0; i < NBLOB; i++) {
        if (!proj[i].stamp) { if (free < 0) free = (int32_t)i; continue; }
        if (!same(proj[i].name, save_name)) continue;
        save_to = i;
        if ((int32_t)i == proj_now) save_start(); else asking = Q_REPLACE;
        return;
    }
    if (free < 0) { say("FULL: DELETE ONE"); return; }
    save_to = (uint32_t)free;
    save_start();
}

/* ---- the first four seconds: a tape loop going round the room. The keys play already */
#include "splash_room.h"
#define SPLASH_MS 4000u
static uint8_t splash = 1, splash_row;          /* splash: 1 to draw, 2 on the screen */
static uint32_t splash_ms, reel_ms;
static int splash_poll(void)                    /* 1 while it shows */
{
    if (!splash) return 0;
    if (splash == 1) {
        splash = 2;
        for (uint32_t y = 0; y < 240u; y += 60u) splash_band(0, (int32_t)y, 60);
        splash_ms = reel_ms = fm1_ms;
    }
    if (fm1_ms - splash_ms >= SPLASH_MS) {
        splash = 0;
        lcd_fill(0, 0, 240, 240, C_BG);
        page_drawn = ~0u;
        return 0;
    }
    if (fm1_ms - reel_ms >= 20u) {              /* a third of what moves at a time; the floor never moves */
        reel_ms = fm1_ms;
        splash_band(fm1_ms - splash_ms, splash_row * 50, 50);
        splash_row = (uint8_t)((splash_row + 1u) % 3u);
    }
    return 1;
}

/* sample_usb.h: the page writes to the flash; then the HOME page: PRESETS has the new list */
#ifndef DINGHY_WEB
static void samples_stop(void)
{
    uint32_t s, t0;
    mk_panic();
    saving = deleting = asking = rec = naming = 0; rec_n = 0; loading = 0;
    smp_mute = 1;
    for (s = mute_seen, t0 = fm1_ms; mute_seen - s < 3u && fm1_ms - t0 < 100u;) SMP_WAIT();
    lcd_fill(0, 0, 240, 240, C_BG);
    draw_text_box(0, 90, 240, &FONT_L, "SAMPLES", KC[0], 1);
    draw_text_box(0, 130, 240, &FONT_S, "KEEP THE USB CABLE IN", C_SOFT, 1);
}
static void samples_start(void)
{
    if (par[P_SND] > par_max(P_SND)) par[P_SND] = (uint8_t)par_max(P_SND);
    if (!sound_n()) par[P_SRC] = 0;
    for (uint32_t s = 0; s < NSEQ; s++) if (par[P_SEQSND1 + s] > sound_n()) par[P_SEQSND1 + s] = 0;
    smp_mute = 0;
    keys_was = fm1_in.notes;
    lcd_fill(0, 0, 240, 240, C_BG);
    splash = 0; page = PG_HOME; page_drawn = ~0u;
}
#endif
static uint32_t wheel_ms, wheel_mine;           /* BEND was turned here, not by a wheel over MIDI: it goes back like one let go */
static void wheel_set(int32_t v)
{
    midi_bend = v;
    if (par[P_NOTES] & 2u) midi_send(0xE0u | midi_out_ch(), (uint32_t)(v + 8192) & 127u, (uint32_t)(v + 8192) >> 7);
}
/* turned fast a click counts for more: by the time a click took, so clicks that had to wait for the screen do not */
static int32_t knob_speed(uint32_t k, uint32_t id, int32_t n)
{
    uint32_t each = (fm1_ms - knob_ms[k]) / (uint32_t)iabs(n);
    knob_ms[k] = fm1_ms;
    return par_max(id) < 127 || each >= 60u ? 1 : each >= 40u ? 2 : 3;
}
/* the knobs that set a control or a wheel; from app_idle too, so the sound follows them at once while the screen is still
 * drawing the click before. The steps of the others stay where they are */
static void knobs_poll(void)
{
    uint32_t k;
    if (asking && !ON_SEQ) return;
    for (k = 0; k < 4u; k++) {
        uint32_t id = knob_id(k);
        int32_t n;
        if ((id >= NPAR && id != P_WHEEL && id != P_MOD) || (n = fm1_enc_take(ENC_KNOB1 + k)) == 0) continue;
        n *= knob_speed(k, id, n);
        if (id == P_WHEEL) { wheel_set(clamp(midi_bend + n * 256, -8192, 8191)); wheel_ms = fm1_ms; wheel_mine = 1; continue; }
        if (id == P_MOD) { midi_mod = (uint32_t)clamp((int32_t)midi_mod + n * 2, 0, 127); if (par[P_NOTES] & 2u) midi_send(0xB0u | midi_out_ch(), 1, midi_mod); continue; }
        {
            int32_t was = par[id];
            par[id] = (uint8_t)clamp((id == P_DL_DIV ? (int32_t)div_now() : (int32_t)par[id]) + n, IS_LSYNC(id) ? 1 : par_min(id), par_max(id));
            if (id == P_ROOT && par[id] != was) root_moved(was);
        }
        turned |= 1u << k;
    }
}
static void app_idle(void) { if (idle_ok) { play_poll(1); knobs_poll(); } }

static void fx_use(uint32_t at, int on)         /* its tick */
{
    uint32_t m = par[P_USE], bit = 1u << par[P_CHAIN + at];
    if (on && !(m & bit) && use_n(m) >= USE_MAX) { say("5 AT MOST"); return; }
    par[P_USE] = (uint8_t)(on ? m | bit : m & ~bit);
    redraw = 15;
}

static int32_t oct_moved;                       /* what an OCT button just moved the loop by, while it is down */
static void app_loop(void)                      /* one pass; it returns, so a browser can run it too */
{
    uint32_t k, rel, b, sounding;
    int32_t n;
    static char copied[20];
    play_poll(0);
    b = fm1_input_edges(&rel);
    if (asking && b) {                          /* the answer: OCT+ yes; OCT- or SEL no; another button no, and does its own */
        k = asking; asking = 0;
        if (b & (1u << BTN_OCT_UP)) {
            if (k == Q_LOAD) { loading = 1; load_at = proj_at; }
            if (k == Q_REPLACE) save_start();
            if (k == Q_DELETE) { deleting = 1; saving = 0; delete_at = (uint32_t)proj_slot(proj_at); oct_drawn = 99; }
        }
        if (k == Q_COPY && b & (1u << BTN_OCT_UP)) {
            for (k = 0; k < 16u; k++) {
                const step_t *f = &sq_step[sq_sel][k];
                step_t *to = &sq_step[ask_to][k];
                to->on = 0; to->cnt = f->cnt;
                for (rel = 0; rel < CHORD; rel++) { to->n[rel] = f->n[rel]; to->len[rel] = f->len[rel]; }
                to->on = f->on;
            }
            par[P_LEN1 + ask_to] = par[P_LEN1 + sq_sel]; par[P_SPEED1 + ask_to] = par[P_SPEED1 + sq_sel];
            if (sq_cur[ask_to] >= par[P_LEN1 + ask_to]) sq_cur[ask_to] = 0;
            put_u(put(copied, "COPIED TO SEQ "), ask_to + 1u);
            say(copied);
        }
        b &= ~(3u | 1u << BTN_SEL);
        sq_edits++; redraw |= 16u;
    } else if (b & (1u << BTN_SEL) && ON_SEQ) { asking = Q_COPY; ask_to = (sq_sel + 1u) % NSEQ; sq_edits++; }
    if (page == PG_CHAIN && b & (1u << BTN_SEL)) { for (k = 0; k < FX_ALL; k++) par[P_CHAIN + k] = (uint8_t)k; par[P_USE] = USE_INIT; redraw = 15; }
    if (page == PG_SCALE && b & (1u << BTN_SEL)) { par[P_FOLLOW] ^= (uint8_t)(1u << fol_at); redraw |= 16u; }
    if (page == PG_CHAIN && b & (1u << BTN_EDIT)) fx_use(fx_at, !val(P_FXUSE));
    if (page == PG_NAME) {
        for (; type_r != type_w; type_r++) { if (!asking) name_type(type_q[type_r & 7u]); redraw = 15; }
        if (b & (1u << BTN_EDIT)) { name_erase(); redraw = 15; }
        if (b & (1u << BTN_SAVE)) { b &= ~(1u << BTN_SAVE); name_done(); redraw = 15; }
        b &= ~3u;
    } else if (page == PG_PROJ && !asking) {
        if (b & (1u << BTN_SEL)) {
            if (project_changed()) asking = Q_LOAD; else { loading = 1; load_at = proj_at; }
            redraw |= 16u;
        }
        if (b & (1u << BTN_EDIT) && proj_at) { asking = Q_DELETE; redraw |= 16u; }
    }
    if (loading) {                              /* a pass or two later, when the loops stand still */
        saving = 0;
        if (clk_run) clk_req = 2;
        else {
            loading = 0; rec = 0; rec_n = 0;
            say(project_load(proj_slot(load_at)) ? "LOAD FAILED" : load_at ? "LOADED" : "EMPTY PROJECT");
            page = PG_HOME; page_drawn = ~0u;
        }
    }
    if (!(fm1_in.buttons & 3u)) oct_moved = 0;
    if (b & 3u && (fm1_in.buttons & 3u) == 3u) {                             /* OCT- and OCT+ together */
        if (oct_moved) sq_octave(sq_sel, -oct_moved);       /* (the first of the two had moved the loop) */
        oct_moved = 0; mk_panic();
    }
    else if (ON_SEQ && !rec && !asking) {       /* the loop shown, an octave */
        int32_t d = (b & (1u << BTN_OCT_UP) ? 12 : 0) - (b & (1u << BTN_OCT_DOWN) ? 12 : 0);
        if (d) {
            int ok = sq_octave(sq_sel, d);
            oct_moved = ok ? d : 0;
            say(!ok ? "NO MORE OCTAVES" : d > 0 ? "LOOP OCTAVE UP" : "LOOP OCTAVE DOWN");
        }
    } else {
        if (b & (1u << BTN_OCT_DOWN) && octave > -2) octave--;
        if (b & (1u << BTN_OCT_UP) && octave < 2) octave++;
    }
    if (b & (1u << BTN_HOME)) page = page == PG_NAME ? name_from : page == PG_MIXER ? PG_PROJ : page == PG_PROJ ? PG_HOME : PG_MIXER;
    if (page == PG_PROJ && page_drawn != PG_PROJ) proj_at = proj_line(proj_now);
    if (b & (1u << BTN_FX)) {                  /* in the order of the sound */
        uint32_t at;
        for (k = 0; k < FX_ALL && page != PG_REDUX + par[P_CHAIN + k]; k++) {}
        at = k < FX_ALL ? k + 1u : 0u;
        for (k = 0; k < FX_ALL && !(par[P_USE] >> par[P_CHAIN + (at + k) % FX_ALL] & 1u); k++) {}
        page = k < FX_ALL ? PG_REDUX + par[P_CHAIN + (at + k) % FX_ALL] : PG_CHAIN;         /* (none ticked: where to tick one) */
    }
    if (b & (1u << BTN_GLO)) page = page == PG_GLOBAL ? PG_SCALE : page == PG_SCALE ? PG_WHEELS : page == PG_WHEELS ? PG_CHAIN : PG_GLOBAL;
    if (b & (1u << BTN_ENV)) {                  /* of the loop shown, or the keys; elsewhere of the last one */
        if (ON_SEQ) trk = 1u + sq_sel; else if (page == PG_HOME) trk = 0;
        page = page == PG_ENV ? PG_FILT : PG_ENV;
    }
    if (b & (1u << BTN_ARP)) { if (page == PG_ARP) { arp_turn(!par[P_AON]); redraw |= 16u; } page = PG_ARP; }
    if (page == PG_ARP && b & (1u << BTN_SEL)) { par[P_AHOLD] = !par[P_AHOLD]; if (!par[P_AHOLD]) arp_unhold(); redraw |= 16u; }
    if (b & (1u << BTN_LFO)) {                  /* the same track; again, the next */
        if (page == PG_LFO) { trk = (trk + 1u) % (1u + NSEQ); redraw = 15; }
        else { if (ON_SEQ) trk = 1u + sq_sel; else if (page == PG_HOME) trk = 0; page = PG_LFO; }
    }
    if (b & (1u << BTN_SEQ)) { page = (page == PG_ENV || page == PG_FILT || page == PG_LFO) && trk ? PG_SEQ1 + trk - 1u : page >= PG_SEQ1 && page < PG_SEQ4 ? page + 1u : PG_SEQ1; sq_sel = page - PG_SEQ1; rec_n = 0; }
    if (b & (1u << BTN_PLAY)) clock_toggle();
    if (clk_run != run_drawn) { run_drawn = clk_run; sq_edits++; if (!run_drawn && rec == 2u) rec = 0; }          /* (PLAY, or a MIDI clock's START and STOP) */
    if (!ON_SEQ) { rec = 0; rec_n = 0; }
    else {
        if (b & (1u << BTN_REC)) {
            rec = (uint8_t)((rec + 1u) % 3u); rec_n = 0; sq_edits++;
            if (rec == 2u && !clk_run) clock_toggle();
        }
        if (rec == 2u) {
            step_t *st = &sq_step[sq_sel][sq[sq_sel].at];
            if (clk_run && fm1_in.buttons >> BTN_EDIT & 1u && st->on) { st->on = 0; sq_edits++; }
        } else if (b & (1u << BTN_EDIT)) { cur_step()->on = 0; cur_move(1); }
    }
    if (b & (1u << BTN_SAVE)) {                 /* a name first; while it waits for silence: never mind */
        if (saving || deleting) { saving = deleting = 0; oct_drawn = 99; } else name_open();
    }
    naming = page == PG_NAME;
    if (saving || deleting) arp_unhold();       /* (else it would never be silent) */
    if ((saving || deleting) && !clk_run && fm1_ms - loud_ms >= loud_wait) {
        for (k = 0; k < NVALL && !voice[k].env && !(k < NV && voice[k].gate); k++) {}
        if (k == NVALL && deleting) {
            deleting = 0; say(project_delete(delete_at) ? "DELETE FAILED" : "DELETED");
            if (proj_at > proj_last()) proj_at = proj_last();
        }
        if (k == NVALL && saving) { saving = 0; say(project_save(save_to, save_name) ? "SAVE FAILED" : SAVED_TEXT); proj_at = proj_line(proj_now); }
        if (k == NVALL && page == PG_PROJ) redraw = 15;
    }
    if (toast && fm1_ms - toast_ms >= 1500u) { toast = 0; oct_drawn = 99; }
    if (aud_note && fm1_ms - aud_ms >= 200u) { note_stop(aud_note); aud_note = 0; }
    n = fm1_enc_take(ENC_PRESETS);
    if (n && page == PG_HOME) {                 /* the keys' sound: the sine, then the samples */
        int32_t to = clamp((par[P_SRC] ? par[P_SND] + 1 : 0) + (n > 0 ? 1 : -1), 0, sound_n());
        track_snd_set(0, (uint32_t)to);
        redraw = 15;
    }
    if (n && (page == PG_ENV || page == PG_FILT || page == PG_LFO)) { trk = (uint32_t)clamp((int32_t)trk + (n > 0 ? 1 : -1), 0, NSEQ); redraw = 15; }
    if (n && page == PG_EQ) { band = (uint32_t)clamp((int32_t)band + (n > 0 ? 1 : -1), 0, EQ_BANDS - 1); redraw = 15; }
    if (n && page == PG_SCALE) { fol_at = (uint32_t)clamp((int32_t)fol_at + (n > 0 ? 1 : -1), 0, NSEQ - 1); redraw |= 16u; }
    if (n && page == PG_CHAIN) { fx_at = (uint32_t)clamp((int32_t)fx_at + (n > 0 ? 1 : -1), 0, FX_ALL - 1); redraw = 15; }
    if (n && page == PG_PROJ && !asking) { proj_at = clamp(proj_at + (n > 0 ? 1 : -1), 0, proj_last()); redraw = 15; }
    if (n && ON_SEQ) {
        if (asking) { do ask_to = (ask_to + (n > 0 ? 1u : NSEQ - 1u)) % NSEQ; while (ask_to == sq_sel); }
        else track_snd_set(1u + sq_sel, (uint32_t)clamp(par[P_SEQSND1 + sq_sel] + (n > 0 ? 1 : -1), 0, sound_n()));
        sq_edits++;
    }
    if ((n = fm1_enc_take(ENC_SELECT)) != 0 && ON_SEQ && !asking) {
        par[P_LEN1 + sq_sel] = (uint8_t)clamp(par[P_LEN1 + sq_sel] + n, 1, 16);
        if ((int32_t)sq_cur[sq_sel] > step_last()) { sq_cur[sq_sel] = (uint32_t)step_last(); rec_n = 0; }
        sq_edits++;
    }
    if ((n = fm1_enc_take(ENC_ALGORITHM)) != 0 && !asking) {
        if (ON_SEQ) { par[P_SPEED1 + sq_sel] = (uint8_t)clamp(par[P_SPEED1 + sq_sel] + (n > 0 ? 1 : -1), 0, 3); sq_edits++; }
        if (page == PG_FILT) { par[P_FTYPE + trk] = (uint8_t)clamp(par[P_FTYPE + trk] + (n > 0 ? 1 : -1), 0, FT_TYPES - 1); redraw |= 1u; }
        if (page == PG_LFO) { if (n < 0) par[P_LSYNC + trk] = 0; else if (!par[P_LSYNC + trk]) par[P_LSYNC + trk] = 6; redraw |= 1u; }        /* (a half) */
        if (page == PG_SCALE) { par[P_ROOTSEQ] = (uint8_t)clamp(par[P_ROOTSEQ] + (n > 0 ? 1 : -1), 0, NSEQ); seq_delta = 0; redraw |= 16u; }
        if (page == PG_ARP) { par[P_AMODE] = (uint8_t)clamp(par[P_AMODE] + (n > 0 ? 1 : -1), 0, AM_ALL - 1); redraw |= 1u; }
        if (page == PG_EQ) { volatile uint8_t *t = &par[P_PEQ + 4u * band + 3u]; *t = (uint8_t)clamp(*t + (n > 0 ? 1 : -1), 0, EQ_TYPES - 1); redraw |= 16u; }
        if (page == PG_REVERB) { par[P_RV_TYPE] = (uint8_t)clamp(par[P_RV_TYPE] + (n > 0 ? 1 : -1), 0, RV_TYPES - 1); redraw |= 3u; }
    }
    knobs_poll();
    for (k = 0; k < 4u; k++)                    /* what is left: the ones that do more than set a control */
        if ((n = fm1_enc_take(ENC_KNOB1 + k)) != 0) {
            uint32_t id = knob_id(k);
            if (id == P_NONE || (asking && !ON_SEQ)) continue;
            if (id == P_PROJ) { proj_at = clamp(proj_at + n, 0, proj_last()); redraw = 15; continue; }
            if (id == P_BAND) { band = (uint32_t)clamp((int32_t)band + n, 0, EQ_BANDS - 1); redraw = 15; continue; }
            if (id == P_FXAT) { fx_at = (uint32_t)clamp((int32_t)fx_at + n, 0, FX_ALL - 1); redraw = 15; continue; }
            if (id == P_FXUSE) { fx_use(fx_at, n > 0); continue; }
            if (id == P_FXTO) {                 /* it changes places with its neighbour, a click each */
                for (; n; n -= n > 0 ? 1 : -1) {
                    uint32_t to = fx_at + (n > 0 ? 1u : ~0u);
                    uint8_t was = par[P_CHAIN + fx_at];
                    if (to >= FX_ALL) break;
                    par[P_CHAIN + fx_at] = par[P_CHAIN + to]; par[P_CHAIN + to] = was; fx_at = to;
                }
                redraw = 15; continue;
            }
            if (id == P_CURSOR) { name_new = 0; name_at = (uint32_t)clamp((int32_t)name_at + n, 0, name_last()); redraw = 15; continue; }
            if (id == P_LETTER) {
                name_new = 0; redraw = 15;
                if (!name_buf[name_at]) { name_buf[name_at + 1u] = 0; n = n > 0 ? 1 : NLETTER - 1; }
                name_buf[name_at] = letter(clamp(letter_of(name_buf[name_at]) + n, 0, NLETTER - 1));
                continue;
            }
            n *= knob_speed(k, id, n);
            if (id == P_STEP) { cur_move(n); continue; }
            if (id == P_NOTE) {                 /* an empty step: the first click brings its note back */
                step_t *st = cur_step();        /* a chord moves as one, each note by as many notes of the scale */
                uint32_t i, r = rec;
                if (!st->cnt) continue;
                if (st->on && scale_step(st->n[0], n) >= NOTE_LO && scale_step(st->n[st->cnt - 1u], n) <= NOTE_HI)
                    for (i = 0; i < st->cnt; i++) st->n[i] = (uint8_t)scale_step(st->n[i], n);
                st->on = 1; sq_edits++;
                if (clk_run) continue;
                n = st->n[0];
                if (aud_note) note_stop(aud_note);
                rec = 0; hearing = 1; note_play((uint32_t)n, 100); hearing = 0; rec = (uint8_t)r;
                aud_note = (uint8_t)n; aud_ms = fm1_ms;
                continue;
            }
        }

    for (k = 0, rel = 0, sounding = 0; k < NV; k++) {                       /* the lights: what sounds (transposed: its pitch), in this octave */
        int32_t key = (int32_t)voice[k].note - (int32_t)KEY0 - 12 * octave;
        if (key >= 27 && key - key_off() < 27) key -= 12;       /* (moved past the last key: an octave down, so it shows) */
        if (voice[k].env || voice[k].gate) sounding = 1;
        if (voice[k].gate && key >= 0 && key < 27) rel |= 1u << key;
    }
    for (k = NV; k < NVALL; k++) if (voice[k].env) sounding = 1;
    if (naming) rel = 0x7FFFFFFu;               /* (all of them are letters) */
    for (k = 0; k < 27u; k++) fm1_led_key(KEY_LED(k), rel >> k & 1u);
    {                                           /* the buttons: lit where they do something on this page, dark where not; what runs or waits blinks */
        uint32_t on = 1u << BTN_FX | 1u << BTN_ENV | 1u << BTN_LFO | 1u << BTN_ARP | 1u << BTN_GLO | 1u << BTN_HOME | 1u << BTN_SAVE | 1u << BTN_SEQ | 1u << BTN_PLAY;
        uint32_t beat = clk_tick % 24u < 8u, slow = fm1_ms % 600u < 300u;
        if (page != PG_NAME) on |= 3u;
        if (ON_SEQ) on |= 1u << BTN_REC | 1u << BTN_SEL | 1u << BTN_EDIT;
        if (page == PG_PROJ) on |= 1u << BTN_SEL | (proj_at ? 1u << BTN_EDIT : 0u);
        if (page == PG_NAME) on |= 1u << BTN_EDIT;
        if (page == PG_ARP || page == PG_SCALE) on |= 1u << BTN_SEL;
        if (par[P_AON] && !slow) on &= ~(1u << BTN_ARP);
        if (page == PG_CHAIN) on |= 1u << BTN_SEL | 1u << BTN_EDIT;
        if (asking) on = 3u;                    /* no and yes */
        else {
            if (clk_run && !beat) on &= ~(1u << BTN_PLAY);
            if (rec && !(rec == 2u ? beat : slow)) on &= ~(1u << BTN_REC);
            if ((saving || deleting) && !slow) on &= ~(1u << BTN_SAVE);
        }
        for (k = 0; k < 14u; k++) fm1_led_key(k, on >> k & 1u);
    }

    clk_tempo = par[P_BPM];
    if (clk_sync_int != !(par[P_CLOCK] & 1u)) clock_set_sync(!(par[P_CLOCK] & 1u));
    clock_poll();
    if (wheel_mine && par[P_BACK] && fm1_ms - wheel_ms >= 300u) {
        int32_t v = midi_bend;
        wheel_ms = fm1_ms - 290u;               /* (every 10 ms a quarter of the way) */
        wheel_set(iabs(v) < 128 ? 0 : v - v / 4);
        if (!midi_bend) wheel_mine = 0;
    }
    if ((page == PG_HOME || page == PG_WHEELS) && (midi_bend != wheel_drawn || midi_mod != mod_drawn) && fm1_ms - wheel_draw_ms >= 40u) {
        redraw |= page == PG_WHEELS ? 16u : (midi_bend != wheel_drawn ? 1u : 0u) | (midi_mod != mod_drawn ? 2u : 0u);
        wheel_drawn = midi_bend; mod_drawn = midi_mod; wheel_draw_ms = fm1_ms;
    }
    if (page == PG_GLOBAL && clock_bpm10() != bpm_drawn) redraw |= 8u;
    bpm_drawn = clock_bpm10();
    idle_ok = 1;
    if (splash_poll()) { redraw = 0; idle_ok = 0; return; }
    if (page != page_drawn) { page_drawn = page; oct_drawn = 99; redraw = 15; }
    if (ON_SEQ && sq_edits != edits_drawn) { edits_drawn = sq_edits; redraw |= 3u; }
    if (fm1_ms - t_cpu >= 500u) {
        int32_t c = audio_load_take();
        t_cpu = fm1_ms;
        if ((cpu_guess = c < 0) != 0) c = load_guess();
        if (c != cpu || cuts) { cpu = c; oct_drawn = 99; if (cuts && fm1_ms - cut_ms > 2500u) cuts = 0; }
    }
    if (octave != oct_drawn) { oct_drawn = octave; draw_head(); }
    if (redraw) pic_ms = fm1_ms - PIC_MS;       /* (more than a knob: at once) */
    redraw |= turned; turned = 0;
    for (k = 0; k < 4u; k++) if (redraw >> k & 1u) draw_knob(k);
    if (ON_SEQ && clk_run && sq[sq_sel].at != at_drawn && fm1_ms - t_draw >= 20u) {         /* at once, with the click */
        at_drawn = sq[sq_sel].at;
        if (redraw || asking || (sq_sel && !at_drawn)) { redraw |= 16u; pic_ms = fm1_ms - PIC_MS; } else { t_draw = fm1_ms; draw_steps(); }      /* (a new round: SHIFT too) */
    }
    if (page == PG_LFO && par[P_LFO + 4u * trk + 1u] && fm1_ms - t_draw >= 60u) { redraw |= 16u; pic_ms = fm1_ms - PIC_MS; }
    if (page == PG_ARP && arp_look() != arp_drawn && fm1_ms - t_draw >= 60u) { redraw |= 16u; pic_ms = fm1_ms - PIC_MS; }
    if (page == PG_MIXER && clk_run != 0 && fm1_ms - t_draw >= 60u) redraw |= 16u;
    if (page == PG_TAPE && tape_on() && fm1_ms - t_draw >= 80u) redraw |= 16u;
    if (redraw) pic_due = 1;
    if ((pic_due && page != PG_HOME && fm1_ms - pic_ms >= PIC_MS) || redraw == 15u || (page == PG_HOME && (sounding || was) && fm1_ms - t_draw >= 80u)) {
        t_draw = pic_ms = fm1_ms; pic_due = 0; was = sounding;    /* (once more after the last note: the line comes to rest) */
        draw_picture();
    }
    redraw = 0;
    idle_ok = 0;
}

static void app_main(void)
{
    app_init();
    for (;;) {
        int wait = samples_poll();
        platform_poll();
        if (!wait) app_loop();
    }
}
