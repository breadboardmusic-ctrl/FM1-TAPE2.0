/* SPDX-License-Identifier: GPL-3.0-only
 * The start screen of TAPES: a tape loop too long for its machine, going round the room. Integer only, no bitmap.
 * Needs gfx.c (cv_*, fonts, RGB) and sine_i(). splash_band() draws rows y .. y + h - 1 as they are at t ms. */
#define Q(v) ((int32_t)((v) * 16))               /* 1/16 px, so edges and slow turns are smooth */
static void px(int32_t x, int32_t y, uint16_t c, int32_t a)   /* a: 0 .. 16 */
{
    uint32_t i, o, r, g, b;
    y += cv_oy;
    if (a <= 0 || (uint32_t)x >= cv_w || (uint32_t)y >= cv_h) return;
    i = (uint32_t)y * cv_w + (uint32_t)x;
    if (a >= 16) { cv_px[i] = swap16(c); return; }
    o = swap16(cv_px[i]);
    r = ((o >> 11) * (uint32_t)(16 - a) + (uint32_t)(c >> 11) * (uint32_t)a + 8u) >> 4;
    g = ((o >> 5 & 63u) * (uint32_t)(16 - a) + (uint32_t)(c >> 5 & 63u) * (uint32_t)a + 8u) >> 4;
    b = ((o & 31u) * (uint32_t)(16 - a) + (uint32_t)(c & 31u) * (uint32_t)a + 8u) >> 4;
    cv_px[i] = swap16(r << 11 | g << 5 | b);
}
static int32_t isq(uint32_t v)
{
    uint32_t r = 0, b = 1u << 30;
    while (b > v) b >>= 2;
    for (; b; b >>= 2) { if (v >= r + b) { v -= r + b; r = (r >> 1) + b; } else r >>= 1; }
    return (int32_t)r;
}
static int32_t lo(int32_t a, int32_t b) { return a < b ? a : b; }
static int32_t hi(int32_t a, int32_t b) { return a > b ? a : b; }
/* ring between radii r0 and r1 (r0 < 0: a disc); all of these in 1/16 px */
static void aring(int32_t cx, int32_t cy, int32_t r0, int32_t r1, uint16_t c)
{
    int32_t x, y, x0 = hi((cx - r1) / 16 - 1, 0), x1 = lo((cx + r1) / 16 + 1, 239);
    int32_t y0 = hi((cy - r1) / 16 - 1, -cv_oy), y1 = lo((cy + r1) / 16 + 1, (int32_t)cv_h - 1 - cv_oy);
    int32_t out = (r1 + 8) * (r1 + 8), in = r0 > 8 ? (r0 - 8) * (r0 - 8) : -1;
    for (y = y0; y <= y1; y++) for (x = x0; x <= x1; x++) {
        int32_t dx = x * 16 + 8 - cx, dy = y * 16 + 8 - cy, d2 = dx * dx + dy * dy, d;
        if (d2 >= out || d2 <= in) continue;
        d = isq((uint32_t)d2);
        px(x, y, c, r0 < 0 ? r1 - d + 8 : lo(r1 - d, d - r0) + 8);
    }
}
static void adisc(int32_t cx, int32_t cy, int32_t r, uint16_t c) { aring(cx, cy, -1, r, c); }
static void aseg(int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t hw, uint16_t c)   /* round ends, hw: half width */
{
    int32_t dx = x1 - x0, dy = y1 - y0, l2 = hi((dx * dx + dy * dy) >> 10, 1), x, y;
    int32_t xa = hi((lo(x0, x1) - hw) / 16 - 1, 0), xb = lo((hi(x0, x1) + hw) / 16 + 1, 239);
    int32_t ya = hi((lo(y0, y1) - hw) / 16 - 1, -cv_oy), yb = lo((hi(y0, y1) + hw) / 16 + 1, (int32_t)cv_h - 1 - cv_oy);
    for (y = ya; y <= yb; y++) for (x = xa; x <= xb; x++) {
        int32_t px_ = x * 16 + 8 - x0, py = y * 16 + 8 - y0, t = hi(0, lo(1024, (px_ * dx + py * dy) / l2));
        int32_t ex = px_ - ((dx * t) >> 10), ey = py - ((dy * t) >> 10), d2 = ex * ex + ey * ey;
        if (d2 < (hw + 8) * (hw + 8)) px(x, y, c, hw + 8 - isq((uint32_t)d2));
    }
}
static void arrect(int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint16_t c)      /* whole px */
{
    int32_t i, j;
    cv_rect(x + r, y, w - 2 * r, h, c); cv_rect(x, y + r, r, h - 2 * r, c); cv_rect(x + w - r, y + r, r, h - 2 * r, c);
    for (j = 0; j < r; j++) for (i = 0; i < r; i++) {
        int32_t dx = (r - i) * 16 - 8, dy = (r - j) * 16 - 8, a = r * 16 - isq((uint32_t)(dx * dx + dy * dy)) + 8;
        px(x + i, y + j, c, a); px(x + w - 1 - i, y + j, c, a); px(x + i, y + h - 1 - j, c, a); px(x + w - 1 - i, y + h - 1 - j, c, a);
    }
}
/* text on any background (cv_text wants black), k times as large, centred on cx */
static void atext(int32_t cx, int32_t y, const felucca_font_t *f, const char *s, int32_t k, uint16_t c)
{
    int32_t x = cx - text_w(f, s) * k / 2, i, j;
    for (; *s; s++) {
        uint32_t gi = glyph(f, (uint8_t)*s), gx, gy, w = f->bw[gi], bpr = (w + 1u) / 2u;
        for (gy = 0; gy < f->h; gy++) for (gx = 0; gx < w; gx++) {
            uint32_t v = f->data[f->off[gi] + gy * bpr + gx / 2u];
            v = gx & 1u ? v & 15u : v >> 4;
            if (v) for (j = 0; j < k; j++) for (i = 0; i < k; i++)
                px(x + ((int32_t)gx - f->pad) * k + i, y + (int32_t)gy * k + j, c, (int32_t)v + 1);
        }
        x += f->adv[gi] * k;
    }
}
static int32_t cosq(uint32_t ph, int32_t r) { return (sine_i(ph + 0x40000000u) * r) >> 15; }
static int32_t sinq(uint32_t ph, int32_t r) { return (sine_i(ph) * r) >> 15; }
#define TURN3 1431655765u
/* a loop too long for the machine, held up by what is in the room */
static void scene_room(uint32_t t)
{
    const uint16_t paper = RGB(238, 226, 198), ink = RGB(38, 34, 44), teal = RGB(30, 128, 126), red = RGB(226, 84, 58), tape = RGB(128, 66, 36);
    /* the way round, clockwise from the heads */
    static const int16_t P[7][2] = {{34, 143}, {104, 143}, {160, 130}, {219, 143}, {219, 24}, {21, 24}, {21, 137}};
    int32_t i, k, total = 0, len[7];
    cv_rect(0, 0, 240, 240, paper);
    adisc(Q(172), Q(84), Q(38), RGB(250, 190, 90));                        /* the lamp */
    cv_rect(0, 184, 240, 56, red);
    cv_rect(0, 181, 240, 3, ink);
    aseg(Q(223), Q(20), Q(223), Q(181), 18, ink);                          /* two microphone stands */
    aseg(Q(223), Q(168), Q(210), Q(181), 18, ink); aseg(Q(223), Q(168), Q(236), Q(181), 18, ink);
    aseg(Q(17), Q(20), Q(17), Q(181), 18, ink);
    aseg(Q(17), Q(168), Q(4), Q(181), 18, ink); aseg(Q(17), Q(168), Q(30), Q(181), 18, ink);
    arrect(151, 136, 18, 45, 4, teal); cv_rect(156, 124, 8, 16, teal); cv_rect(155, 121, 10, 4, ink);   /* a bottle */
    cv_rect(154, 150, 12, 14, paper);
    arrect(32, 114, 80, 67, 5, ink);                                       /* the machine, nothing on its spindles */
    arrect(35, 117, 74, 48, 3, RGB(204, 196, 176));
    for (i = 0; i < 2; i++) {
        int32_t cx = Q(i ? 90 : 54), cy = Q(128); uint32_t ph = t * 1300000u;
        adisc(cx, cy, Q(7), ink);
        for (k = 0; k < 3; k++) aseg(cx, cy, cx + cosq(ph + (uint32_t)k * TURN3, 76), cy + sinq(ph + (uint32_t)k * TURN3, 76), 12, paper);
    }
    for (i = 0; i < 5; i++) cv_rect(40 + 10 * i, 170, 7, 6, i == 1 ? red : RGB(130, 124, 118));
    adisc(Q(102), Q(173), Q(3), RGB(250, 190, 90));
    for (i = 0; i < 7; i++) {
        const int16_t *a = P[i], *b = P[(i + 1) % 7];
        aseg(Q(a[0]), Q(a[1]), Q(b[0]), Q(b[1]), 18, tape);
        len[i] = isq((uint32_t)((b[0] - a[0]) * (b[0] - a[0]) + (b[1] - a[1]) * (b[1] - a[1])) * 256u); total += len[i];
    }
    for (k = 0; k < 2; k++) {                    /* the splice goes round */
        int32_t s = (int32_t)((t * 3u / 2u + (uint32_t)k * 90u) % (uint32_t)total);
        for (i = 0; s >= len[i]; i++) s -= len[i];
        adisc(Q(P[i][0]) + Q(P[(i + 1) % 7][0] - P[i][0]) * s / len[i], Q(P[i][1]) + Q(P[(i + 1) % 7][1] - P[i][1]) * s / len[i], 34, RGB(255, 255, 255));
    }
    adisc(Q(219), Q(24), Q(5), ink); adisc(Q(219), Q(24), Q(2), paper);
    adisc(Q(21), Q(24), Q(5), ink); adisc(Q(21), Q(24), Q(2), paper);
    adisc(Q(219), Q(143), Q(4), ink); adisc(Q(21), Q(143), Q(4), ink);
    arrect(56, 138, 32, 11, 2, ink); cv_rect(62, 140, 4, 5, paper); cv_rect(70, 140, 4, 5, red); cv_rect(78, 140, 4, 5, paper);
    atext(120, 40, &FONT_L, "TAPES", 2, ink);
    atext(120, 204, &FONT_S, "by Bread Board Music", 1, paper);
}

static void splash_band(uint32_t t, int32_t y, uint32_t h)
{
    cv_begin(240, h, RGB(0, 0, 0));
    cv_oy = -y; scene_room(t); cv_oy = 0;
    cv_blit(0, (uint32_t)y);
}
