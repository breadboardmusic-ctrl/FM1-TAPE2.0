/* SPDX-License-Identifier: GPL-3.0-only */
/* An FM-1 in the browser, for FM-1 Studio (fm1studio.com): the app runs unchanged, its clock driven by the sound the
 * page asks for. platform.c includes this instead of the hardware when DINGHY_WEB is set; tapes_web.c is the unit to
 * compile. From AURORA's tests/fake_fm1.h and web/emu/web_fm1.h (twochannels; after Felucca's emulator by Leo
 * Kuroshita, Dinghy's host by zvenson and X0X's by Charles Vestal), GPL-3.0. */
#include <stdint.h>
#include <string.h>
#define FS 44100u
#define HALF_FRAMES 256u
#define EXPORT __attribute__((used, visibility("default")))

static volatile uint32_t fm1_ms;

/* ---- the panel */
static struct { uint32_t notes, buttons; } fm1_in;
static uint32_t in_pressed, in_released;
static int32_t in_enc[7];
static uint32_t fm1_input_edges(uint32_t *released)
{
    uint32_t b = in_pressed;
    *released = in_released;
    in_pressed = in_released = 0;
    return b;
}
static int32_t fm1_enc_take(uint32_t e) { int32_t s = in_enc[e % 7u]; in_enc[e % 7u] = 0; return s; }
static uint64_t leds, glow;                     /* bit id: 0..13 the buttons, 14..40 the keys */
static void led_bit(uint64_t *w, uint32_t id, int on) { if (on) *w |= (uint64_t)1 << id; else *w &= ~((uint64_t)1 << id); }
static void fm1_led_key(uint32_t id, int on) { led_bit(&leds, id, on); }
static void fm1_led_key_glow(uint32_t id, int on) { led_bit(&glow, id, on); }

/* ---- the screen: 240 x 240 RGB565 (gfx.c sends the bytes swapped) */
static uint16_t fb[240 * 240];
static uint32_t draws;
static void lcd_sync(void) {}
static void lcd_fill(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint16_t c)
{
    uint32_t i, j;
    for (j = y; j < y + h && j < 240u; j++) for (i = x; i < x + w && i < 240u; i++) fb[j * 240u + i] = c;
    draws++;
}
static void lcd_blit(uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint16_t *px)
{
    uint32_t i, j;
    for (j = 0; j < h && y + j < 240u; j++)
        for (i = 0; i < w && x + i < 240u; i++) { uint16_t c = px[j * w + i]; fb[(y + j) * 240u + x + i] = (uint16_t)(c >> 8 | c << 8); }
    draws++;
}
#include "gfx.c"

/* ---- MIDI: in from the page, out to it */
static uint8_t mq[256][3];
static uint32_t mq_w, mq_r, mo[64], mo_w, mo_r;
static void midi_in_drop(void) { mq_r = mq_w; }
static int midi_get(uint8_t *st, uint8_t *d1, uint8_t *d2)
{
    if (mq_r == mq_w) return 0;
    *st = mq[mq_r % 256u][0]; *d1 = mq[mq_r % 256u][1]; *d2 = mq[mq_r % 256u][2];
    mq_r++;
    return 1;
}
static void midi_send(uint32_t st, uint32_t d1, uint32_t d2)
{
    if (mo_w - mo_r < 64u) mo[mo_w++ % 64u] = (st & 0xFFu) | (d1 & 0x7Fu) << 8 | (d2 & 0x7Fu) << 16 | 0x1000000u;
}

/* ---- the clock: a millisecond is a pass of the main loop and the audio blocks that fall in it */
/* no flash here: the page forgets a project's data whenever it starts again, and the screen says so */
#define SAVED_TEXT "SAVED FOR NOW"             /* (in RAM: until the page starts it again) */
static int settings_load(void *p, uint32_t n) { (void)p; (void)n; return -1; }
static int settings_save(const void *p, uint32_t n) { (void)p; (void)n; return 0; }
#define NBLOB 8u                                /* (firmware/src/store.h: a sector each there) */
#define SECTOR_MAX (4096u - 12u)
static struct { uint32_t n; uint8_t b[1024]; } web_blob[NBLOB];
static int blob_load(uint32_t i, void *p, uint32_t n) { if (i >= NBLOB || !n || web_blob[i].n != n) return -1; memcpy(p, web_blob[i].b, n); return 0; }
static int blob_save(uint32_t i, const void *p, uint32_t n) { if (i >= NBLOB || n > sizeof web_blob[i].b) return -1; memcpy(web_blob[i].b, p, n); web_blob[i].n = n; return 0; }
static int32_t audio_load_take(void) { return -1; }   /* unknown here: the browser is not the FM-1's chip */
static int32_t audio_busy(void) { return -1; }
static void app_audio(int32_t *out, uint32_t n);
static void app_init(void);
static void app_loop(void);
static void platform_poll(void) {}
#define RING 4096u
static float ring[RING * 2u], out_l[1024], out_r[1024];
static uint32_t ring_w, ring_r, due, booted, master = 1023;
static void web_ms(void)
{
    static int32_t blk[2u * HALF_FRAMES];
    uint32_t k;
    fm1_ms++;
    for (due += FS; due >= 1000u * HALF_FRAMES; due -= 1000u * HALF_FRAMES) {
        float vol = (float)(master * master) / (1023.0f * 1023.0f * 32768.0f);
        memset(blk, 0, sizeof blk);
        app_audio(blk, HALF_FRAMES);
        for (k = 0; k < 2u * HALF_FRAMES; k++) {
            int32_t v = blk[k] > 32767 ? 32767 : blk[k] < -32767 ? -32767 : blk[k];
            ring[(ring_w * 2u + k) % (RING * 2u)] = (float)v * vol;
        }
        ring_w += HALF_FRAMES;
    }
    if (booted) app_loop();
}

EXPORT void web_boot(void) { if (!booted) { app_init(); booted = 1; } }
EXPORT uint32_t web_now_ms(void) { return fm1_ms; }
EXPORT uint32_t web_sample_rate(void) { return FS; }
EXPORT float *web_out_l(void) { return out_l; }
EXPORT float *web_out_r(void) { return out_r; }
EXPORT void web_render(uint32_t n)
{
    uint32_t k;
    if (n > 1024u) n = 1024u;
    while (ring_w - ring_r < n) web_ms();
    for (k = 0; k < n; k++, ring_r++) { out_l[k] = ring[ring_r % RING * 2u]; out_r[k] = ring[ring_r % RING * 2u + 1u]; }
}
EXPORT void web_buttons(uint32_t mask)
{
    in_pressed |= mask & ~fm1_in.buttons;
    in_released |= fm1_in.buttons & ~mask;
    fm1_in.buttons = mask;
}
EXPORT void web_keys(uint32_t mask) { fm1_in.notes = mask; }
EXPORT void web_enc(uint32_t id, int32_t n) { if (id < 7u) in_enc[id] += n; }
EXPORT void web_master(uint32_t v) { master = v > 1023u ? 1023u : v; }
EXPORT uint32_t web_midi(uint32_t st, uint32_t d1, uint32_t d2)
{
#ifdef MIDI_RT_HOOK
    if (st >= 0xF8u) MIDI_RT_HOOK(st);          /* (as usb.c: clock and transport as they arrive) */
#endif
    if (mq_w - mq_r >= 256u) return 0;
    mq[mq_w % 256u][0] = (uint8_t)st; mq[mq_w % 256u][1] = (uint8_t)d1; mq[mq_w % 256u][2] = (uint8_t)d2;
    mq_w++;
    return 1;
}
EXPORT uint32_t web_midi_out_take(void) { return mo_r == mo_w ? 0u : mo[mo_r++ % 64u]; }
EXPORT uint16_t *web_screen(void) { return fb; }
EXPORT uint32_t web_screen_draws(void) { return draws; }
EXPORT uint32_t web_leds_buttons(void) { return (uint32_t)leds & 0x3FFFu; }
EXPORT uint32_t web_leds_keys(void) { return (uint32_t)(leds >> 14) & 0x7FFFFFFu; }
EXPORT uint32_t web_dim_buttons(void) { return (uint32_t)glow & 0x3FFFu; }
EXPORT uint32_t web_dim_keys(void) { return (uint32_t)(glow >> 14) & 0x7FFFFFFu; }
