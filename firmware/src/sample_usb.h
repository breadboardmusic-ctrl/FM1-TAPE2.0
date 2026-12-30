/* SPDX-License-Identifier: GPL-3.0-only */
/* Your own samples, sent over USB by tapes-fm1.html and kept in the FM-1's data flash: no new firmware for a new sound, and
 * a new firmware leaves them there. After kit_backup.h (OberVave, zvenson) and its protocol.
 *
 * The flash, FL_DATA of the family's map (0x97000..0xDFFFF): two sectors for the list, then the samples, each from the start
 * of a sector. The list is written to its two sectors in turn, the higher `seq` counts: a cable pulled out half way leaves
 * the old one. The page writes a sample first, has it checked, and only then the list that names it.
 *   list     "SNSM", seq, count, CRC-32 of the entries, then the entries (smp_entry_t)
 *
 * SysEx, F0 7D 53 4E cmd ... F7, one reply to each, with the same cmd (addresses 3 x 7 bit, low first; pack7 as kit_backup.h):
 *   0 HELLO                       -> 0, protocol (1), rc (0; 2 this flash chip is not known), address, sectors, version, 0
 *   1 READ  addr n(2, 1..256)     -> 1, addr, rc, pack7 data (rc: 0 ok, 1 not in the area, 2 flash)
 *   2 ERASE addr                  -> 2, addr, rc (one sector; the first one silences the instrument)
 *   3 WRITE addr pack7 data       -> 3, addr, rc (<= 256 bytes, into an erased sector)
 *   4 DONE                        -> 4, rc, samples (the list is read again, the instrument plays on)
 *   5 CHECK addr length           -> 5, addr, rc, CRC-32 (5 x 7 bit) of the bytes as the voices will read them
 * With no request for 5 s it goes on as after DONE. */
#define SMP_AT FL_DATA_LO
#define SMP_SECTORS ((FL_DATA_HI - FL_DATA_LO) / 0x1000u)
#define SMP_DATA (SMP_AT + 0x2000u)
#define SMP_MAX 48u
#define SMP_MAGIC 0x4D534E53u                   /* "SNSM" */
typedef struct {
    char name[16];
    uint32_t off, len, loop, step, decay;       /* off: in the flash; the rest as zone_t */
    uint8_t root, hi, fmt, ch;
    uint32_t crc;                               /* of its bytes (the page's own check) */
} smp_entry_t;
_Static_assert(sizeof(smp_entry_t) == 44u, "the page writes 44 bytes an entry");

static zone_t usb_zone[SMP_MAX];
static char usb_name[SMP_MAX][16];
static int32_t usb_n;
static volatile uint8_t smp_mute;               /* the ISR: silence, and no voice reads the flash */

static int32_t sound_n(void) { return NSOUND + usb_n; }
static const char *sound_name(int32_t s) { return s < NSOUND ? SOUNDS[s].name : usb_name[s - NSOUND]; }
static const zone_t *sound_first(int32_t s) { return s < NSOUND ? SOUNDS[s].z : &usb_zone[s - NSOUND]; }
static const zone_t *sound_zone(int32_t s, uint32_t note)
{
    uint32_t i;
    if (s < 0 || s >= sound_n()) return 0;
    if (s >= NSOUND) return &usb_zone[s - NSOUND];
    for (i = 0; i + 1u < SOUNDS[s].nz && note > SOUNDS[s].z[i].hi; i++) {}
    return &SOUNDS[s].z[i];
}

#ifdef DINGHY_WEB
static void samples_load(void) {}               /* FM-1 Studio's simulator has no USB */
static int samples_poll(void) { return 0; }
#else
#ifndef SMP_PTR
#define SMP_PTR(off) ((const uint8_t *)FL_XIP(off))
#define SMP_WAIT() fm1_wdt_feed()              /* (the ISR goes on by itself) */
#endif

static uint32_t smp_crc(uint32_t c, const uint8_t *p, uint32_t n)   /* c: 0 to begin */
{
    static const uint32_t T[16] = {0x00000000u, 0x1DB71064u, 0x3B6E20C8u, 0x26D930ACu, 0x76DC4190u, 0x6B6B51F4u, 0x4DB26158u, 0x5005713Cu,
                                   0xEDB88320u, 0xF00F9344u, 0xD6D6A3E8u, 0xCB61B38Cu, 0x9B64C2B0u, 0x86D3D2D4u, 0xA00AE278u, 0xBDBDF21Cu};
    c = ~c;
    while (n--) {
        c ^= *p++;
        c = c >> 4 ^ T[c & 15u];
        c = c >> 4 ^ T[c & 15u];
    }
    return ~c;
}

/* the data flash read in place, as plain bytes: off until a sample needs it, so an FM-1 without any starts as it always did */
static void smp_window(void)
{
    static uint8_t on;
    if (!on) { on = 1; fl_plain_window_init(); }
}

static void samples_load(void)
{
    static union { uint32_t w[(16u + SMP_MAX * sizeof(smp_entry_t)) / 4u]; uint8_t b[1]; } best, l;
    uint32_t s, i, k;
    usb_n = 0;
    if (!flash_ok) return;
    best.w[0] = 0;
    for (s = 0; s < 2u; s++) {
        if (st_read(SMP_AT + s * 0x1000u, l.b, sizeof l)) continue;
        if (l.w[0] != SMP_MAGIC || l.w[2] > SMP_MAX || smp_crc(0, l.b + 16, l.w[2] * sizeof(smp_entry_t)) != l.w[3]) continue;
        if (best.w[0] != SMP_MAGIC || (int32_t)(l.w[1] - best.w[1]) > 0) best = l;
    }
    if (best.w[0] != SMP_MAGIC || !best.w[2]) return;
    smp_window();
    for (i = 0; i < best.w[2]; i++) {
        const smp_entry_t *e = (const smp_entry_t *)(const void *)(best.b + 16) + i;
        uint32_t fr = e->ch * (e->fmt == SMP_PCM16 ? 2u : 1u);
        zone_t *z = &usb_zone[usb_n];
        if (e->ch < 1u || e->ch > 2u || e->fmt > SMP_PCM16 || e->root > 127u || !e->len || e->loop >= e->len || (e->off & 3u) ||
            !e->step || e->step > 8u << 16 || e->decay > 1u << 16 ||
            e->off < SMP_DATA || e->off >= FL_DATA_HI || e->len > (FL_DATA_HI - e->off) / fr) continue;
        z->data = SMP_PTR(e->off); z->len = e->len; z->loop = e->loop; z->step = e->step; z->decay = e->decay;
        z->root = e->root; z->hi = 127; z->fmt = e->fmt; z->ch = e->ch;
        for (k = 0; k < 15u && e->name[k] >= ' ' && e->name[k] < 127; k++) usb_name[usb_n][k] = e->name[k];
        usb_name[usb_n][k] = 0;
        usb_n++;
    }
}

static uint8_t smp_lock;                        /* a page is writing: the instrument waits */
static uint32_t smp_ms;
static uint8_t smp_out[8 + 256 + 37 + 8], smp_buf[256];

static int smp_in(uint32_t at, uint32_t n) { return at >= SMP_AT && n <= FL_DATA_HI - SMP_AT && at - SMP_AT <= FL_DATA_HI - SMP_AT - n; }
static uint32_t smp_addr(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 7 | (uint32_t)p[2] << 14; }
static void samples_stop(void);                 /* tapes.c: every note and loop off, smp_mute, and the ISR has seen it */
static void samples_start(void);                /* ... and back */

static void smp_unlock(void)
{
    samples_load();
    smp_lock = 0;
    samples_start();
}

/* one request (between F0 and F7) -> the reply in smp_out, its length; 0: not ours */
static uint32_t smp_handle(const uint8_t *p, uint32_t n)
{
    uint8_t *o = smp_out;
    uint32_t w = 5, at = 0, i, j, k, c;
    if (n < 4u || p[0] != 0x7Du || p[1] != 'S' || p[2] != 'N') return 0;
    o[0] = 0xF0; o[1] = 0x7D; o[2] = 'S'; o[3] = 'N'; o[4] = p[3];
    smp_ms = fm1_ms;
    if (p[3] == 1u || p[3] == 2u || p[3] == 3u || p[3] == 5u) {
        if (n < 7u) return 0;
        at = smp_addr(p + 4);
        o[w++] = p[4]; o[w++] = p[5]; o[w++] = p[6];
        if (!flash_ok) { o[w++] = 2; o[w++] = 0xF7; return w; }
    }
    switch (p[3]) {
    case 0: {
        const char *v = APP_NAME " " APP_VER;
        o[w++] = 1; o[w++] = flash_ok ? 0 : 2;
        o[w++] = SMP_AT & 127u; o[w++] = SMP_AT >> 7 & 127u; o[w++] = SMP_AT >> 14 & 127u; o[w++] = (uint8_t)SMP_SECTORS;
        while (*v) o[w++] = (uint8_t)*v++;
        o[w++] = 0;
        break;
    }
    case 1:
        if (n != 9u) return 0;
        k = (uint32_t)p[7] | (uint32_t)p[8] << 7;
        if (k < 1u || k > 256u || !smp_in(at, k)) { o[w++] = 1; break; }
        if (st_read(at, smp_buf, k)) { o[w++] = 2; break; }
        o[w++] = 0;
        for (i = 0; i < k; i += 7u) {
            uint32_t m = k - i < 7u ? k - i : 7u, hi = 0;
            for (j = 0; j < m; j++) hi |= (uint32_t)(smp_buf[i + j] >> 7) << j;
            o[w++] = (uint8_t)hi;
            for (j = 0; j < m; j++) o[w++] = smp_buf[i + j] & 127u;
        }
        break;
    case 2:
        if (n != 7u) return 0;
        if ((at & 0xFFFu) || !smp_in(at, 0x1000u)) { o[w++] = 1; break; }
        if (!smp_lock) { samples_stop(); usb_n = 0; smp_lock = 1; }
        fm1_wdt_feed();
        o[w++] = fl_erase4k(at, &c) ? 2 : 0;
        break;
    case 3:
        for (i = 7, k = 0; i < n;) {
            uint32_t hi = p[i++];
            for (j = 0; j < 7u && i < n; j++) {
                if (k >= sizeof smp_buf) { o[w++] = 1; o[w++] = 0xF7; return w; }
                smp_buf[k++] = (uint8_t)(p[i++] | (hi >> j & 1u) << 7);
            }
        }
        if (!k || !smp_lock || !smp_in(at, k)) { o[w++] = 1; break; }
        fm1_wdt_feed();
        o[w++] = fl_write(at, smp_buf, k) ? 2 : 0;
        break;
    case 4:
        o[w++] = 0;
        if (smp_lock) smp_unlock();
        o[w++] = (uint8_t)usb_n;
        break;
    case 5:
        if (n != 10u) return 0;
        k = smp_addr(p + 7);
        if (!k || !smp_in(at, k) || !smp_lock) { o[w++] = 1; break; }
        smp_window();
        for (c = 0, i = 0; i < k; i += j) {     /* (300 KB at once would starve the watchdog) */
            j = k - i < 4096u ? k - i : 4096u;
            c = smp_crc(c, SMP_PTR(at + i), j);
            fm1_wdt_feed();
        }
        o[w++] = 0;
        for (i = 0; i < 5u; i++) o[w++] = (uint8_t)(c >> (7u * i) & 127u);
        smp_ms = fm1_ms;
        break;
    default:
        return 0;
    }
    o[w++] = 0xF7;
    return w;
}

/* every main-loop pass, before platform_poll (which drops the messages nobody took): 1 while the instrument waits */
static int samples_poll(void)
{
    const uint8_t *p;
    uint32_t n, w;
    if (ota_frame_get(&p, &n) && (w = smp_handle(p, n)) != 0) {
        ota_frame_done();
        ota_wire_send(smp_out, w);
    }
    if (smp_lock && fm1_ms - smp_ms > 5000u) smp_unlock();
    return smp_lock;
}
#endif
