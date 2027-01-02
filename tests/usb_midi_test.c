/* SPDX-License-Identifier: GPL-3.0-only */
/* The USB driver's MIDI ring (firmware/src/usb.c) without a USB controller: a packet is given to ep1_take as the poll would.
 *   cc -O1 -w -Ifirmware/hal -Ifirmware/src -Ifirmware/gen -o build/host/usb_midi_test tests/usb_midi_test.c && build/host/usb_midi_test
 * An instrument that reads loses nothing; one that waits for an update or a sample (platform.c: ota_idle, recovery.c, and
 * tapes.c: app_main) lets go of the notes, or the ring fills and the SysEx behind them never comes in. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
/* the chip's asm, `__asm__ volatile("csync" ::: "memory")`, is nothing here; the registers are never touched */
#define __asm__
#define volatile(...) ((void)0)
#define RING_PUBLISH() ((void)0)
#define HALF_FRAMES 256u
#define FELUCCA_OTA 1
#define FELUCCA_UAC 1
#define APP_NAME "TEST"
static uint32_t now;
static void fm1_delay_ms(uint32_t ms) { now += ms; }
#include "../firmware/src/usb.c"
static uint32_t ota_now_ms(void) { return now; }
static void ota_idle(void) { now++; }

static uint32_t passed, failed;
#define CHECK(ok, ...) do { int good = (ok); if (good) passed++; else failed++; \
        printf(good ? "ok    " : "FAIL  "); printf(__VA_ARGS__); printf("\n"); } while (0)

/* the computer: packets wait in line, each goes when the FM-1 takes it */
static uint8_t line[512][64];
static uint32_t line_n[512], line_w, line_r;
static void host_send(const uint8_t *ev, uint32_t n)
{
    memcpy(line[line_w], ev, n);
    line_n[line_w++] = n;
}
static void host_clock(void) { static const uint8_t f8[4] = {0x0F, 0xF8, 0, 0}; host_send(f8, 4); }
static void host_note(uint32_t on, uint32_t note) { const uint8_t e[4] = {on ? 9 : 8, on ? 0x90 : 0x80, (uint8_t)note, 100}; host_send(e, 4); }
static void host_sysex(const uint8_t *p, uint32_t n)
{
    uint8_t e[64];
    uint32_t i, w = 0;
    for (i = 0; i < n; i += 3u) {
        uint32_t k = n - i < 3u ? n - i : 3u, j;
        e[w++] = (uint8_t)(i + 3u < n ? 4u : 4u + k);
        for (j = 0; j < 3u; j++) e[w++] = j < k ? p[i + j] : 0;
        if (w == sizeof e) { host_send(e, w); w = 0; }
    }
    if (w) host_send(e, w);
}
static void poll_usb(void) { if (line_r != line_w && ep1_take(line[line_r], line_n[line_r])) line_r++; }

int main(void)
{
    static const uint8_t SX[] = {0xF0, 0x7D, 'S', 'N', 0, 0xF7};
    const uint8_t *p;
    uint32_t i, got = 0, n;
    usb.config = 1;

    {                                           /* the installers pick the MIDI port by its name: no FM-1 in it, no update */
        char name[32] = "";
        for (i = 2; i < sizeof STR2; i += 2u) name[i / 2u - 1u] = (char)STR2[i];
        CHECK(STR2[0] == sizeof STR2 && strstr(name, "FM-1"), "the USB name has FM-1 in it (%s)", name);
    }

    for (i = 0; i < 100u; i++) { host_note(1, i); host_note(0, i); }
    for (i = 0; i < 1000u; i++) {
        poll_usb();
        if (i % 3u == 2u && mi_r != mi_w) { got += (midi_in_q[mi_r % MQ] >> 16 & 127u) == got / 2u; mi_r++; }      /* (a slow reader) */
    }
    while (mi_r != mi_w) { got += (midi_in_q[mi_r % MQ] >> 16 & 127u) == got / 2u; mi_r++; }
    CHECK(got == 200u && line_r == line_w, "a slow instrument loses no note (%u of 200)", got);

    for (i = 0; i < 100u; i++) host_clock();
    host_sysex(SX, sizeof SX);
    for (i = 0; i < 2000u; i++) poll_usb();
    CHECK(!ota_frame_get(&p, &n), "nobody reads: a SysEx behind 100 clocks does not come in");
    for (i = 0; i < 2000u && !ota_frame_get(&p, &n); i++) { poll_usb(); if (midi_in_full()) midi_in_drop(); }
    CHECK(ota_frame_get(&p, &n) && n == sizeof SX - 2u && !memcmp(p, SX + 1, n), "the waiting instrument drops them: it does");
    ota_frame_done();
    for (i = 0; i < 2000u; i++) { host_clock(); if (i == 1000u) host_sysex(SX, sizeof SX); poll_usb(); if (midi_in_full()) midi_in_drop(); if (line_w > 500u) { line_w = line_r = 0; } }
    CHECK(ota_frame_get(&p, &n), "and the clock may go on meanwhile");

    printf("usb_midi_test: %u passed, %u failed\n", passed, failed);
    return failed != 0;
}
