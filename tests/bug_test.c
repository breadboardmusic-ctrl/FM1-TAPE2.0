/* SPDX-License-Identifier: GPL-3.0-only */
/* TAPES itself, called from inside: bugs that a script of keys (host.c) cannot show. No hardware:
 *   mkdir -p build/host
 *   cc -O1 -w -DDINGHY_HOST -Ifirmware/hal -Ifirmware/src -Ifirmware/gen -o build/host/bug_test tests/bug_test.c && build/host/bug_test
 * (macOS: add -D'section(x)=used'). The last line says how many passed; the exit code is 1 if one did not. */
#define main host_main
#include "../firmware/src/tapes.c"
#undef main

static uint32_t passed, failed;
#define CHECK(ok, ...) do { int good = (ok); if (good) passed++; else failed++; \
        fprintf(stderr, good ? "ok    " : "FAIL  "); fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n"); } while (0)

static void blocks(uint32_t n)                  /* n blocks of sound, 5.8 ms each */
{
    static int32_t b[2u * HALF_FRAMES];
    while (n--) { memset(b, 0, sizeof b); app_audio(b, HALF_FRAMES); }
}
static uint32_t live_n(void) { uint32_t i, n = 0; for (i = 0; i < NV; i++) n += live[i].st != 0; return n; }
static void fresh(void) { all_off(); rec = 0; project_load(-1); page = PG_HOME; blocks(600); }

static void live_rec(void)
{
    step_t *st;
    uint32_t i, was;
    fresh();
    page = PG_SEQ1; rec = 2u; clock_start(); blocks(20);
    note_play(60, 100); blocks(4);
    page = PG_ARP; rec = 0; arp_turn(1); note_stop(60);
    CHECK(!live_n(), "LIVE REC: a key let go after ARP was turned on leaves no note behind (%u)", live_n());

    fresh();
    page = PG_SEQ1; rec = 2u; clock_start(); blocks(20);
    arp_turn(1); note_play(60, 100);
    for (i = 0; i < 200 && !live_n(); i++) { blocks(1); play_poll(0); }
    was = live_n();
    rec = 0; play_poll(0);
    CHECK(was && !live_n(), "LIVE REC: nor does the arpeggio when REC goes off (%u, then %u)", was, live_n());

    fresh();
    page = PG_SEQ1; rec = 2u; clock_start(); blocks(20);
    note_play(62, 100);
    st = live[0].st;
    fm1_ms += 2000;
    clock_stop(); blocks(2);
    project_load(-1); rec = 0;
    if (st) { st->cnt = 1; st->n[0] = 62; st->len[0] = 1; st->on = 1; }
    note_stop(62);
    CHECK(st && st->len[0] == 1, "a key held while a project loads does not write into its steps (length %u)", st ? st->len[0] : 0u);
}

static void sound_list(void)                    /* three samples; then the page takes the first off */
{
    static const int16_t d[8];
    uint32_t i;
    fresh();
    for (i = 0; i < 3u; i++) {
        usb_zone[i] = (zone_t){.data = d, .len = 8, .step = 65536, .root = 60, .hi = 127, .fmt = SMP_PCM16, .ch = 1};
        usb_name[i][0] = (char)('A' + i); usb_name[i][1] = 0;
    }
    usb_n = 3;
    par[P_SRC] = 1; par[P_SND] = (uint8_t)(NSOUND + 1);
    par[P_SEQSND1] = (uint8_t)(NSOUND + 3); par[P_SEQSND1 + 1] = (uint8_t)(NSOUND + 2); par[P_SEQSND1 + 2] = (uint8_t)(NSOUND + 1);
    clean = project_sum();
    samples_stop();
    for (i = 0; i < 2u; i++) usb_name[i][0] = (char)('B' + i);
    usb_n = 2;
    samples_start();
    CHECK(par[P_SRC] && sound_name(par[P_SND])[0] == 'B', "new samples: the keys keep their sound");
    CHECK(par[P_SEQSND1] && sound_name(par[P_SEQSND1] - 1)[0] == 'C' && par[P_SEQSND1 + 1] && sound_name(par[P_SEQSND1 + 1] - 1)[0] == 'B', "new samples: the loops keep theirs");
    CHECK(!par[P_SEQSND1 + 2], "new samples: the one that is gone is the sine");
    clean = project_sum();
    samples_stop(); samples_start();
    CHECK(!project_changed(), "new samples: a project that lost none is not CHANGED");
    usb_n = 0;
}

static void bad_flash(void)
{
    fresh();
    project_save(0, "KEEP");
    host_bad_flash = 1;
    CHECK(project_delete(0) && proj[0].stamp && proj_now == 0, "a delete that fails: the project stays in the list");
    CHECK(project_save(0, "NEW") && proj[0].stamp && !strcmp(proj[0].name, "KEEP") && !project_changed(), "a save that fails before the erase: so does the old one");
    host_blob[0][0] = 0;
    CHECK(project_save(0, "NEW") && !proj[0].stamp && proj_now == -1 && project_changed(), "... after the erase: it is gone from the list");
    host_bad_flash = 0;
    project_save(0, "A"); project_save(1, "B");
    CHECK(!project_delete(1) && !proj[1].stamp && proj_now == -1 && proj[0].stamp, "a delete that works");
    CHECK(!project_load(0) && !strcmp(proj_name(proj_now), "A") && !project_changed(), "and the other one loads");
}

static void attack(void)                        /* what the knob says is what it takes */
{
    static const uint8_t AT[] = {40, 64, 90, 110, 120, 127};
    uint32_t k;
    for (k = 0; k < sizeof AT; k++) {
        static int32_t b[2u * HALF_FRAMES];
        uint32_t ms, n;
        fresh();
        par[P_ENV] = AT[k];
        note_play(60, 127);
        for (n = 0; n < 1000u && voice[0].env < voice[0].peak; n++) app_audio(b, HALF_FRAMES);
        ms = n * 2560u / 441u;
        CHECK(iabs((int32_t)(ms - ATT_MS[AT[k]])) <= 6 + (int32_t)ATT_MS[AT[k]] / 100, "ATTACK at %u: %u ms shown, %u ms taken", AT[k], ATT_MS[AT[k]], ms);
    }
}

int main(void)
{
    if (!freopen("/dev/null", "w", stdout)) return 2;
    host_nor_file(0);
    samples_load(); load_all();
    live_rec();
    sound_list();
    bad_flash();
    attack();
    fprintf(stderr, "bug_test: %u passed, %u failed\n", passed, failed);
    return failed != 0;
}
