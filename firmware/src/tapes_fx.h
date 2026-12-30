/* SPDX-License-Identifier: GPL-3.0-only */
/* The effects of the FX button, in fixed point, in the order the sound goes through them: bit and sample rate reduction, drive and
 * saturation, a reverb, a delay and a tape. They work in place on stereo frames
 * (L R L R, Q15). The plate is AURORA's (twochannels, GPL-3.0), after Dattorro 1997; the room, the hall and the shimmer are made from it here; the delay's
 * tap crossfade and loop damping are AURORA's too. */
#define POOL __attribute__((section(".pool")))

static inline int32_t clamp(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }
static inline int32_t iabs(int32_t v) { return v < 0 ? -v : v; }
static inline int32_t mulq15(int32_t a, int32_t b) { return (a * b) >> 15; }          /* |a| < 65536 */
/* a x b / 32768 for |a| up to 2^23, toward zero: two products, neither can wrap */
static inline int32_t mulq15w(int32_t a, int32_t b)
{
    int32_t neg = (a < 0) != (b < 0), ua = iabs(a), ub = iabs(b);
    int32_t r = ((ua >> 8) * ub >> 7) + (((ua & 255) * ub) >> 15);
    return neg ? -r : r;
}
static inline int32_t sine_i(uint32_t ph)       /* a sine of the phase, linear between the 1024 points */
{
    uint32_t i = ph >> 22;
    int32_t a = SINE[i], b = SINE[(i + 1u) & 1023u];
    return a + (((b - a) * (int32_t)((ph >> 7) & 0x7FFFu)) >> 15);
}

/* a level that follows its knob without steps: a quarter of the way each block, in a straight line across it */
typedef struct { int32_t now, step; } glide_t;  /* Q15 x 256 */
static void glide_to(glide_t *g, int32_t q15)
{
    int32_t d = (q15 << 8) - g->now;
    if (iabs(d) < 1024) { g->now = q15 << 8; g->step = 0; }
    else g->step = d / 1024;
}
static inline int32_t glide(glide_t *g) { g->now += g->step; return g->now >> 8; }

/* ---- a track's filter, before its pan and volume: two poles, a state-variable one (Zavalishin's, after Simper), which stays stable
 * at any CUTOFF however fast it moves. RESO: Q from 0.7 to 12; what it adds is taken back in part. Levels are the voices': Q4 */
enum { FT_OFF, FT_LOW, FT_HIGH, FT_BAND, FT_TYPES };
typedef struct { int32_t c1[2], c2[2], cut, k, w[3]; } filt_t;       /* the state, Q7; CUTOFF Q8, 1 / Q in Q16, both on their way; how much of the input, the low, the band: Q12 */
static uint32_t pitch_q16(int32_t s);           /* kit_midi.h */
static int32_t filt_k(uint32_t reso) { return (int32_t)((pitch_q16(-(int32_t)reso * 1583) >> 2) * (92682u >> 2) >> 12); }
static inline int32_t mul28(int32_t a, int32_t b) { return (int32_t)(((int64_t)a * b) >> 28); }
static inline int32_t mul30(int32_t a, int32_t b) { return (int32_t)(((int64_t)a * b) >> 30); }
static int32_t filt_near(int32_t now, int32_t to, int32_t part) { int32_t d = (to - now) / part; return d ? now + d : to; }
static int32_t filt_comp(int32_t k) { return 2048 + (k >> 2) * 2048 / (92682 >> 2); }
static void fx_filter(filt_t *f, int32_t *mid, int32_t *side, uint32_t n, uint32_t type, uint32_t cutoff, uint32_t reso, int busy)     /* side 0: mono; cutoff Q8 */
{
    uint32_t t, i, c;
    int32_t kt = filt_k(reso);
    if (type == FT_OFF && f->w[0] == 4096 && !f->w[1] && !f->w[2]) return;
    if (!busy && iabs(f->c1[0]) < 2048 && iabs(f->c2[0]) < 2048 && iabs(f->c1[1]) < 2048 && iabs(f->c2[1]) < 2048) {     /* rung out */
        f->c1[0] = f->c2[0] = f->c1[1] = f->c2[1] = 0; f->cut = (int32_t)cutoff; f->k = kt;
        if (type == FT_OFF) { f->w[0] = 4096; f->w[1] = f->w[2] = 0; }
        return;
    }
    for (t = 0; t < n; t += 32u) {
        int32_t g, g16, a1, k, to[3] = {4096, 0, 0}, w[3], dw[3], move = 0;
        f->cut = filt_near(f->cut, (int32_t)cutoff, 16);
        f->k = k = filt_near(f->k, kt, 16);
        g = CUT_G[f->cut >> 8] + (CUT_G[(f->cut >> 8) + 1] - CUT_G[f->cut >> 8]) / 256 * (f->cut & 255);
        g16 = g >> 12;
        a1 = (int32_t)((0xFFFFFFFFu / (65536u + ((uint32_t)(g16 >> 4) * (uint32_t)((g16 + k) >> 4) >> 8))) << 14);
        if (type == FT_LOW) { to[0] = 0; to[1] = filt_comp(k); }
        if (type == FT_HIGH) { to[0] = filt_comp(k); to[1] = -to[0]; to[2] = -(int32_t)((uint32_t)to[0] * (uint32_t)(k >> 4) >> 12); }
        if (type == FT_BAND) { to[0] = 0; to[2] = k >> 4; }
        for (i = 0; i < 3u; i++) {
            w[i] = f->w[i] << 8; f->w[i] = filt_near(f->w[i], to[i], 8);
            dw[i] = f->w[i] * 8 - (w[i] >> 5); move |= dw[i];
        }
        for (c = 0; c < (side ? 2u : 1u); c++) {
            int32_t *p = (c ? side : mid) + t, c1 = f->c1[c], c2 = f->c2[c], w0 = w[0], w1 = w[1], w2 = w[2];
            for (i = 0; i < 32u; i++) {
                int32_t x = p[i] * 8, v1 = mul30(c1 + mul28(x - c2, g), a1), v2 = c2 + mul28(v1, g);
                c1 = 2 * v1 - c1; c2 = 2 * v2 - c2;
                if (move) { w0 += dw[0]; w1 += dw[1]; w2 += dw[2]; }
                x = type == FT_LOW && !move ? (int32_t)(((int64_t)v2 * w1) >> 23) : (int32_t)(((int64_t)x * w0 + (int64_t)v2 * w1 + (int64_t)v1 * w2) >> 23);
                p[i] = clamp(x, -2500000, 2500000);
            }
            f->c1[c] = c1; f->c2[c] = c2;
        }
        if (!side) f->c1[1] = f->c2[1] = 0;
    }
}

/* ---- the equalizer, for the whole sound: EQ_BANDS bands, each a bell, a low shelf or a high one (the same state-variable filter; what
 * goes back in of its band and its low, after Simper). GAIN 0: the band takes no time and the sound passes untouched.
 * A band's four: FREQ as CUTOFF, GAIN in 1/2 dB from EQ_FLAT, Q 0.3 to 10, the type */
enum { EQ_BELL, EQ_LOW, EQ_HIGH, EQ_TYPES };
#define EQ_BANDS 4u
#define EQ_FLAT 36
typedef struct { int32_t c1[2], c2[2], f, g, q, k, a1, m[3]; uint32_t type; int32_t gc; } eqb_t;        /* state Q6; FREQ, GAIN, Q (x 256) on their way; the filter, Q16 Q30 Q28; the mix, Q20 */
static eqb_t eqb[EQ_BANDS];
static uint32_t eq_iq(int32_t q256) { return (uint32_t)((218453ull * pitch_q16(-(q256 * 1958 >> 8))) >> 16); }        /* 1 / Q, Q16 */
static void eq_coef(eqb_t *e)
{
    int32_t s = e->g * 2041 / 256, k = (int32_t)eq_iq(e->q), g = CUT_G[e->f >> 8] + (CUT_G[(e->f >> 8) + 1] - CUT_G[e->f >> 8]) / 256 * (e->f & 255);
    int32_t a = (int32_t)pitch_q16(s), a2 = (int32_t)pitch_q16(2 * s), y;       /* 40 dB a decade, and 20: Q16 */
    uint32_t den;
    e->m[0] = 1 << 20; e->m[2] = 0;
    if (e->type == EQ_BELL) {
        k = (int32_t)(((int64_t)k * pitch_q16(-s)) >> 16);
        e->m[1] = (int32_t)(((int64_t)k * (a2 - 65536)) >> 12);
    } else if (e->type == EQ_LOW) {
        g = (int32_t)(((int64_t)g * pitch_q16(-s / 2)) >> 16);
        e->m[1] = (int32_t)(((int64_t)k * (a - 65536)) >> 12); e->m[2] = (a2 - 65536) * 16;
    } else {
        g = (int32_t)(((int64_t)g * pitch_q16(s / 2)) >> 16);
        e->m[0] = a2 * 16; e->m[1] = (int32_t)(((((int64_t)k * (65536 - a)) >> 16) * a) >> 12); e->m[2] = (65536 - a2) * 16;
    }
    e->k = k; e->gc = g;
    den = (1u << 24) + (uint32_t)(((int64_t)g * ((int64_t)g + ((int64_t)k << 12))) >> 32);              /* 1 + g (g + k), Q24 */
    y = (int32_t)((0xFFFFFFFFu / (den >> 8)) << 14);                                                    /* its inverse, Q30: 16 bits, then the rest */
    e->a1 = y + (int32_t)(((int64_t)y * ((1 << 30) - (int64_t)(((uint64_t)y * den) >> 24))) >> 30);
}
static void fx_eq(int32_t *st, uint32_t n, const volatile uint8_t *par4, int on)        /* 4 a band; on 0: every GAIN goes to 0 */
{
    uint32_t b, t, i, c;
    for (b = 0; b < EQ_BANDS; b++, par4 += 4) {
        eqb_t *e = &eqb[b];
        int32_t f = par4[0] << 8, g = (par4[1] - EQ_FLAT) * 256, q = par4[2] << 8, loud = 0;
        if (!on || e->type != par4[3]) g = 0;          /* another type: down to 0 first */
        if (!g && !e->g) {
            for (c = 0; c < 2u; c++) e->c1[c] = e->c2[c] = 0;
            e->type = par4[3]; e->f = f; e->q = q; e->m[0] = 1 << 20; e->m[1] = e->m[2] = 0;
            continue;
        }
        for (t = 0; t < n; t += 32u) {
            int32_t m0 = e->m[0], m1 = e->m[1], m2 = e->m[2], d0 = 0, d1 = 0, d2 = 0;
            if (e->f != f || e->g != g || e->q != q || !e->a1) {
                e->f = filt_near(e->f, f, 16); e->g = filt_near(e->g, g, 16); e->q = filt_near(e->q, q, 16);
                eq_coef(e);
                d0 = (e->m[0] - m0) / 32; d1 = (e->m[1] - m1) / 32; d2 = (e->m[2] - m2) / 32;
            }
            for (c = 0; c < 2u; c++) {
                int32_t *p = st + 2u * t + c, c1 = e->c1[c], c2 = e->c2[c], w0 = m0, w1 = m1, w2 = m2, gc = e->gc, a1 = e->a1;
                int bell = w0 == 1 << 20 && !w2 && !(d0 | d2);
                for (i = 0; i < 32u; i++, p += 2) {
                    int32_t x = clamp(*p, -131071, 131071) * 64, v1, v2;
                    loud |= iabs(*p) > 1;
                    v1 = (int32_t)(((int64_t)(c1 + (int32_t)(((int64_t)(x - c2) * gc + (1 << 27)) >> 28)) * a1 + (1 << 29)) >> 30);
                    v2 = c2 + (int32_t)(((int64_t)v1 * gc + (1 << 27)) >> 28);
                    c1 = 2 * v1 - c1; c2 = 2 * v2 - c2;
                    w0 += d0; w1 += d1; w2 += d2;
                    x = bell ? x + (int32_t)(((int64_t)v1 * w1) >> 20) : (int32_t)(((int64_t)x * w0 + (int64_t)v1 * w1 + (int64_t)v2 * w2) >> 20);
                    *p = (x + 32) >> 6;
                }
                e->c1[c] = c1; e->c2[c] = c2;
            }
        }
        for (c = 0; c < 2u; c++) if (!loud && iabs(e->c1[c]) < 2048 && iabs(e->c2[c]) < 2048) e->c1[c] = e->c2[c] = 0;      /* rung out */
    }
}

/* ---- fewer bits, fewer samples. Where it stands in the chain a full note peaks at 10000, whatever VOLUME: the bits count from
 * half of full scale, so 2 of them still give a note. A sample is held until the next is due; nothing smooths it, that is the sound */
static uint32_t cr_ph;
static int32_t cr_hold[2];
static uint32_t crush_inc(uint32_t rate) { return pitch_q16(-(int32_t)rate * 2500); }       /* Q16 of a frame: 44.1 kHz down to 500 Hz */
static inline int32_t crush(int32_t x, int32_t bits) { int32_t q = 32768 >> bits; return q > 1 ? (x + q / 2) & ~(q - 1) : x; }
static void fx_redux(int32_t *st, uint32_t n, uint32_t less, uint32_t rate)     /* less: bits taken off 16 */
{
    uint32_t i, inc = crush_inc(rate);
    if (!(less | rate)) { cr_ph = 65536u; return; }
    for (i = 0; i < n; i++) {
        cr_ph += inc;
        if (cr_ph >= 65536u) { cr_ph &= 65535u; cr_hold[0] = crush(st[2u * i], 16 - (int32_t)less); cr_hold[1] = crush(st[2u * i + 1u], 16 - (int32_t)less); }
        st[2u * i] = cr_hold[0]; st[2u * i + 1u] = cr_hold[1];
    }
}

/* ---- drive and saturation, at twice the rate (the frame between two is their middle), so high notes fold back less.
 *   SATUR    up to 12 dB into a soft curve a little off its centre: even harmonics, as a valve or a hot tape gives them
 *   DRIVE    up to 30 dB into a curve that is straight almost to its end: it clips
 *   TONE     how much treble what they made keeps
 * What the gain adds is taken back after each, measured on a note of 8000: more of it is more dirt, not more level */
static glide_t dr_wet, dr_sw, dr_sg, dr_sc, dr_dg, dr_dc;     /* how much of it all, of the soft curve; each curve's gain, and what takes it back */
static int32_t dr_bias, dr_was[2], dr_lp[2], dr_x[2], dr_y[2];
static inline int32_t shape(const int16_t *t, int32_t u)
{
    int32_t a = iabs(u), i;
    if (a > 131071) a = 131071;
    i = a >> 9;
    a = t[i] + (((t[i + 1] - t[i]) * (a & 511)) >> 9);
    return u < 0 ? -a : a;
}
static int32_t shape_back(const int16_t *t, int32_t g) { int32_t y = shape(t, (8000 * g) >> 8); return 8000 * 4096 / y; }    /* Q12 */
static int32_t drive_gain(uint32_t drv) { return (int32_t)(pitch_q16((int32_t)drv * 1935) >> 8); }      /* Q8, 1 .. 32 */
static int32_t satur_gain(uint32_t sat) { return 256 + (int32_t)sat * 6; }
static uint32_t drive_on(uint32_t sat, uint32_t drv) { return sat | drv | (uint32_t)dr_wet.now; }
static void fx_drive(int32_t *st, uint32_t n, uint32_t drv, uint32_t sat, uint32_t tone)
{
    uint32_t i, c, soft, hard;
    int32_t b0, k = tone >= 127u ? 4095 : 187 + (int32_t)(tone * tone * 3875u / 16129u);         /* Q12 */
    if (!drive_on(sat, drv)) { for (c = 0; c < 2u; c++) dr_was[c] = dr_lp[c] = dr_x[c] = dr_y[c] = 0; return; }
    glide_to(&dr_wet, clamp((int32_t)(sat > drv ? sat : drv) * 2048, 0, 32767));
    if (sat | drv) {                            /* (going off: as it was, until it is out) */
        glide_to(&dr_sw, clamp((int32_t)sat * 2048, 0, 32767));
        if (sat) { glide_to(&dr_sg, satur_gain(sat)); glide_to(&dr_sc, shape_back(SOFT, satur_gain(sat))); dr_bias += ((int32_t)sat * 70 - dr_bias) / 4; }
        else dr_sg.step = dr_sc.step = 0;
        glide_to(&dr_dg, drive_gain(drv)); glide_to(&dr_dc, shape_back(HARD, drive_gain(drv)));
    } else dr_sw.step = dr_sg.step = dr_sc.step = dr_dg.step = dr_dc.step = 0;
    soft = sat || dr_sw.now; hard = drv || dr_dg.now != 256 << 8;       /* a curve that is not asked for takes no time */
    b0 = shape(SOFT, dr_bias);
    for (c = 0; c < 2u; c++) {                  /* (a channel at a time, everything in registers) */
        int32_t sg = dr_sg.now, sc = dr_sc.now, dg = dr_dg.now, dc = dr_dc.now, wet = dr_wet.now, sw = dr_sw.now;
        int32_t was = dr_was[c], lp = dr_lp[c], lx = dr_x[c], ly = dr_y[c], *p = st + c;
        for (i = 0; i < n; i++, p += 2) {
            int32_t x = *p, v = clamp(x, -65535, 65535), u = (v + was) >> 1, y;
            was = v;
            if (soft) {
                int32_t g = (sg += dr_sg.step) >> 8, b = (sc += dr_sc.step) >> 8, w = (sw += dr_sw.step) >> 12;
                y = ((shape(SOFT, ((u * g) >> 8) + dr_bias) - b0) * b) >> 12; u += ((y - u) * w) >> 11;
                y = ((shape(SOFT, ((v * g) >> 8) + dr_bias) - b0) * b) >> 12; v += ((y - v) * w) >> 11;
            }
            if (hard) {
                int32_t g = (dg += dr_dg.step) >> 8, b = (dc += dr_dc.step) >> 8;
                u = (shape(HARD, (u * g) >> 8) * b) >> 12; v = (shape(HARD, (v * g) >> 8) * b) >> 12;
            }
            lp += ((((u + v) * 8 - lp) >> 2) * k) >> 10;
            u = (lp + 8) >> 4;
            ly += (u - lx) * 64 - (ly > 0 ? (ly + 1023) >> 10 : ly >> 10);      /* the off-centre curve leaves a DC: out */
            lx = u;
            y = ly >> 6;
            wet += dr_wet.step;
            *p = wet >= 32767 << 8 ? y : x + mulq15w(y - x, wet >> 8);
        }
        dr_was[c] = was; dr_lp[c] = lp; dr_x[c] = lx; dr_y[c] = ly;
    }
    dr_sg.now += dr_sg.step * (int32_t)n; dr_sc.now += dr_sc.step * (int32_t)n; dr_sw.now += dr_sw.step * (int32_t)n;
    dr_dg.now += dr_dg.step * (int32_t)n; dr_dc.now += dr_dc.step * (int32_t)n; dr_wet.now += dr_wet.step * (int32_t)n;
}

/* ---- the delay: one line. A held note would pile up in the loop, so the repeats' gain gives way when the line is loud:
 * a sine stays a sine, where a clipped loop would grow harmonics.
 *   WIDTH    the line is mono; two short allpasses make a side of each repeat, the same notes with other phases: left gets it added, right
 *            taken off, so every pitch lands in a place of its own, and in mono the side is gone and nothing is lost */
#define DLY_LEN 76544u                          /* 1.73 s: a quarter note at 40 BPM is 1.5 */
#define DLY_XF 2048                             /* a time change: 46 ms from the old tap to the new, never a jump */
#define DLY_LOUD 8000
static int16_t dly_line[DLY_LEN] POOL;
static uint32_t dly_w, dly_t = 15435u, dly_old = 15435u, dly_xf;
static int32_t dly_lp, dly_err, dly_pk;
static glide_t dly_mix, dly_fb, dly_wide;
#define FX_REST 172u                            /* blocks (1 s) with MIX at 0 before the reverb or the delay stops: a knob or a wheel that only passes by keeps the tail */
#define DLY_WIPE 8192u                          /* samples a block: 60 ms for the line */
static uint32_t dly_rest = FX_REST, dly_wipe;   /* FX_REST: stopped; what is left to wipe, before it may start again */
static int dly_off(void) { return dly_rest == FX_REST; }
static int16_t dly_s1[499], dly_s2[337];
static uint32_t dly_p1, dly_p2;
static inline int32_t dly_allpass(int16_t *z, uint32_t len, uint32_t *p, int32_t x)
{
    int32_t d = z[*p], v = clamp(x + mulq15(d, 19660), -32767, 32767);
    z[*p] = (int16_t)v;
    if (++*p == len) *p = 0;
    return clamp(d - mulq15(v, 19660), -32767, 32767);
}
static inline int32_t dly_read(uint32_t back) { uint32_t p = dly_w + DLY_LEN - back; return dly_line[p >= DLY_LEN ? p - DLY_LEN : p]; }

static void fx_delay(int32_t *st, uint32_t n, int32_t mix, int32_t fb, uint32_t frames, int32_t wide)
{
    uint32_t i;
    int32_t pk = 0;
    if (dly_off()) {                            /* stopped: the sound passes untouched, and nothing old is left when MIX comes up */
        for (i = 0; i < DLY_WIPE && dly_wipe; i++) dly_line[--dly_wipe] = 0;
        dly_t = frames; dly_xf = 0;
        if (!mix || dly_wipe) return;
        dly_rest = 0;
    }
    if (mix || dly_mix.now) dly_rest = 0;
    else if (++dly_rest == FX_REST) {
        dly_wipe = DLY_LEN; dly_lp = dly_err = dly_pk = 0;
        for (i = 0; i < 499u; i++) dly_s1[i] = 0;
        for (i = 0; i < 337u; i++) dly_s2[i] = 0;
        return;
    }
    if (!dly_xf && frames != dly_t) { dly_old = dly_t; dly_t = frames; dly_xf = DLY_XF; }
    if (dly_pk > DLY_LOUD) fb = fb * DLY_LOUD / dly_pk;
    if (!mix && !dly_mix.now) fb = 0;           /* off: no old repeats waiting when MIX comes up */
    glide_to(&dly_mix, mix);
    glide_to(&dly_fb, fb);
    glide_to(&dly_wide, wide);
    for (i = 0; i < n; i++) {
        int32_t in = (st[2u * i] + st[2u * i + 1u]) >> 1, tap = dly_read(dly_t), f, e;
        if (dly_xf) { tap += ((dly_read(dly_old) - tap) * (int32_t)(dly_xf * (32768u / DLY_XF))) >> 15; dly_xf--; }
        if (iabs(tap) > pk) pk = iabs(tap);
        e = (tap - dly_lp) * 24000 + dly_err;   /* each repeat a little darker; the remainder carried: it dies out to 0 */
        dly_lp += e / 32768; dly_err = e % 32768;
        f = (dly_lp * glide(&dly_fb)) / 32768;
        dly_line[dly_w] = (int16_t)clamp(in + f, -32767, 32767);
        if (++dly_w == DLY_LEN) dly_w = 0;
        f = glide(&dly_mix); e = glide(&dly_wide);
        if (e) {                                /* (as loud as without) */
            int32_t sd = mulq15(dly_allpass(dly_s2, 337u, &dly_p2, dly_allpass(dly_s1, 499u, &dly_p1, tap)), e);
            e = 32767 - mulq15(e, 8740);
            st[2u * i] += mulq15(mulq15(tap + sd, e), f); st[2u * i + 1u] += mulq15(mulq15(tap - sd, e), f);
        } else { f = mulq15(tap, f); st[2u * i] += f; st[2u * i + 1u] += f; }
    }
    dly_pk = pk > dly_pk ? pk : dly_pk - ((dly_pk - pk) >> 4);
}

/* ---- the reverb: four allpasses spread the input, two cross-coupled tanks (a slowly modulated allpass, a delay, the
 * damping, an allpass, a delay) hold it, seven taps a side come out. The input is scaled by what the tanks lose, so a
 * held chord sits at one level whatever the SIZE. Lengths are Dattorro's, scaled to 44.1 kHz; 32 bits at Q3.
 *   PLATE    as it is
 *   ROOM     the tanks at 0.36 of their length, so it is as much shorter; darker, and dense from the start
 *   HALL     half as long again; the taps late in the tanks, so it swells, with less treble going in
 *   SHIMMER  the plate, with its own tail an octave up fed back into it. What goes back is a share of what the tanks lose:
 *            each octave stays below the one under it, whatever the SIZE */
#define RV_MOD 24
enum { RV_ROOM, RV_HALL, RV_PLATE, RV_SHIMMER, RV_TYPES };
#define AP0_L 995u
#define AP0_R 1345u
#define D1_L 6590u
#define D1_R 5505u
#define AP1_L 2664u
#define AP1_R 3931u
#define D2_L 4681u
#define D2_R 6241u
typedef struct {
    uint16_t ap0l, ap0r, d1l, d1r, ap1l, ap1r, d2l, d2r, l[7], r[7];   /* the lengths; the taps of each side */
    int32_t bw, spread;                         /* the treble that goes in; the last two input allpasses */
} rv_type_t;
static const rv_type_t RV_TYPE[RV_TYPES] = {
    {361, 487, 2371, 1979, 953, 1409, 1693, 2243, {142, 1583, 1019, 1063, 1060, 100, 568}, {188, 1932, 654, 1424, 1125, 179, 64}, 17000, 20480},
    {995, 1345, 6590, 5505, 2664, 3931, 4681, 6241, {2411, 5203, 3571, 5737, 4099, 2003, 4201}, {2719, 6361, 2357, 4451, 3907, 2671, 5101}, 13000, 23000},
    {995, 1345, 6590, 5505, 2664, 3931, 4681, 6241, {394, 4401, 2831, 2954, 2945, 277, 1578}, {522, 5368, 1817, 3956, 3124, 496, 179}, 26000, 20480},
    {995, 1345, 6590, 5505, 2664, 3931, 4681, 6241, {394, 4401, 2831, 2954, 2945, 277, 1578}, {522, 5368, 1817, 3956, 3124, 496, 179}, 26000, 20480},
};
#define RV_PRE 11264u                           /* before it answers: up to 255 ms */
static int16_t rv_pre[RV_PRE];
#define SH_LEN 4096u                            /* the shimmer: two taps that run at twice the speed, one fading in where the other ends */
static int16_t sh_line[SH_LEN];
static uint32_t sh_w, sh_ph;
static int32_t sh_lp, sh_hp;
static uint32_t rv_now = RV_PLATE, rv_old = RV_PLATE, rv_wipe, rv_back = 882u;      /* the type that sounds; what is left to wipe before the next */
static int32_t rv_in1[210] POOL, rv_in2[158] POOL, rv_in3[561] POOL, rv_in4[410] POOL;
static int32_t rv_ap0l[AP0_L + 64u] POOL, rv_ap0r[AP0_R + 64u] POOL, rv_d1l[D1_L] POOL, rv_d1r[D1_R] POOL;
static int32_t rv_ap1l[AP1_L] POOL, rv_ap1r[AP1_R] POOL, rv_d2l[D2_L] POOL, rv_d2r[D2_R] POOL;
static uint32_t rv_pw, rv_lfo[2], wi[4], wap0[2], wd1[2], wap1[2], wd2[2];
static int32_t rv_mq[2], rv_bw, rv_lpl, rv_lpr, rv_fbl, rv_fbr, rv_dcx[2], rv_dcy[2];
static glide_t rv_mix, rv_ing;
static uint32_t rv_rest = FX_REST;              /* as dly_rest */
static int rv_off(void) { return rv_rest == FX_REST; }

static inline uint32_t wrap_back(uint32_t w, uint32_t len, uint32_t back) { uint32_t p = w + len - back; return p >= len ? p - len : p; }
static inline int32_t allpass(int32_t *z, uint32_t len, uint32_t *w, int32_t x, int32_t g)
{
    int32_t d = z[*w], v = x + mulq15w(d, g);
    z[*w] = v;
    if (++*w == len) *w = 0;
    return d - mulq15w(v, g);
}
static inline int32_t allpass_mod(int32_t *z, uint32_t len, uint32_t *w, int32_t x, int32_t g, uint32_t m64)
{
    uint32_t size = len + 64u, pa = wrap_back(*w, size, len - RV_MOD + (m64 >> 6)), pb = pa ? pa - 1u : size - 1u;
    int32_t a = z[pa], d = a + (((z[pb] - a) * (int32_t)(m64 & 63u)) >> 6), v = x + mulq15w(d, g);
    z[*w] = v;
    if (++*w == size) *w = 0;
    return d - mulq15w(v, g);
}
static inline int32_t delay(int32_t *z, uint32_t len, uint32_t *w, int32_t x)
{
    int32_t d = z[*w];
    z[*w] = x;
    if (++*w == len) *w = 0;
    return d;
}
static inline int32_t dc_block(uint32_t s, int32_t x)   /* ~7 Hz */
{
    int32_t y = rv_dcy[s], leak = y > 0 ? (y + 1023) >> 10 : y >> 10;
    y += (x - rv_dcx[s]) * 64 - leak;
    rv_dcx[s] = x; rv_dcy[s] = y;
    return y >> 6;
}
#define TAP(z, len, w, back) ((z)[wrap_back((w), (len), (back))])

static void rv_zero(int32_t *z, uint32_t n) { while (n--) *z++ = 0; }
/* another type: the tail fades, then a line or two is wiped each block, then the new one comes up. 1 while the lines are not ready */
static int rv_change(uint32_t type)
{
    if (type != rv_now) { rv_now = type; rv_wipe = 9; }
    if (!rv_wipe) return 0;
    if (rv_mix.now) return 0;
    switch (--rv_wipe) {
    case 8: rv_zero(rv_in1, 210u); rv_zero(rv_in2, 158u); rv_zero(rv_in3, 561u); rv_zero(rv_in4, 410u); rv_zero(rv_ap0l, AP0_L + 64u); break;
    case 7: rv_zero(rv_ap0r, AP0_R + 64u); rv_zero(rv_ap1l, AP1_L); break;
    case 6: rv_zero(rv_d1l, D1_L); break;
    case 5: rv_zero(rv_d1r, D1_R); break;
    case 4: rv_zero(rv_ap1r, AP1_R); break;
    case 3: rv_zero(rv_d2l, D2_L); break;
    case 2: rv_zero(rv_d2r, D2_R); break;
    case 1: for (uint32_t i = 0; i < RV_PRE; i++) rv_pre[i] = 0; break;
    default:
        for (uint32_t i = 0; i < SH_LEN; i++) sh_line[i] = 0;
        for (uint32_t i = 0; i < 2u; i++) wap0[i] = wd1[i] = wap1[i] = wd2[i] = 0;
        rv_bw = rv_lpl = rv_lpr = rv_fbl = rv_fbr = sh_lp = sh_hp = 0;
        rv_dcx[0] = rv_dcx[1] = rv_dcy[0] = rv_dcy[1] = 0;
    }
    return 1;
}
static inline int32_t shimmer(int32_t x)        /* an octave up; Q3 in and out */
{
    uint32_t a = sh_ph & (SH_LEN - 1u), b = (sh_ph + SH_LEN / 2u) & (SH_LEN - 1u);
    int32_t g = (int32_t)(a < SH_LEN / 2u ? a : SH_LEN - a) * 16, y;   /* the tap's fade, 0..32768: 0 where it jumps */
    sh_lp += (x - sh_lp) * 3 >> 3;              /* (over 11 kHz an octave up would fold back) */
    sh_line[sh_w & (SH_LEN - 1u)] = (int16_t)clamp(sh_lp >> 3, -32767, 32767);
    y = mulq15(sh_line[(sh_w - (SH_LEN - 1u - a)) & (SH_LEN - 1u)], g) + mulq15(sh_line[(sh_w - (SH_LEN - 1u - b)) & (SH_LEN - 1u)], 32768 - g);
    sh_w++; sh_ph++;
    sh_hp += (y * 8 - sh_hp) >> 6;            /* (no rumble: under 110 Hz it goes) */
    return y * 8 - sh_hp;
}

static void fx_reverb(int32_t *st, uint32_t n, int32_t mix, int32_t decay, int32_t damp, uint32_t type, uint32_t back)   /* back: the pre-delay, frames */
{
    const rv_type_t *c;
    uint32_t i, was = rv_back;
    int32_t dq[2], up;
    if (rv_off()) {                             /* stopped: as the delay */
        rv_now = rv_old = type; rv_back = back;
        if (rv_wipe) { rv_change(type); return; }
        if (!mix) return;
        rv_rest = 0; was = back;
    }
    if (mix || rv_mix.now || rv_wipe) rv_rest = 0;
    else if (++rv_rest == FX_REST) { rv_wipe = 9; rv_ing.now = 0; return; }
    if (type != rv_now || rv_wipe) { if (rv_change(type)) return; mix = rv_wipe ? 0 : mix; }
    if (rv_wipe) { c = &RV_TYPE[rv_old]; type = rv_old; } else { c = &RV_TYPE[type]; rv_old = type; }
    rv_back = back;
    up = type == RV_SHIMMER ? (32768 - mulq15(decay, decay)) * 7 / 8 : 0;
    glide_to(&rv_mix, mix);
    glide_to(&rv_ing, mix || rv_mix.now ? clamp((32768 - decay) * 7, 0, 32767) : 0);   /* off: nothing new goes in */
    rv_lfo[0] += 97391u * n; rv_lfo[1] += 68173u * n;                 /* 1.0 and 0.7 Hz */
    for (i = 0; i < 2u; i++) {
        int32_t t = (int32_t)((uint32_t)(sine_i(rv_lfo[i]) + 32768) * (RV_MOD * 2u * 64u) >> 16);
        dq[i] = ((t << 8) - rv_mq[i]) / (int32_t)n;
    }
    for (i = 0; i < n; i++) {
        int32_t x, tl, tr, l, r, m;
        rv_mq[0] += dq[0]; rv_mq[1] += dq[1];
        x = mulq15(clamp((st[2u * i] + st[2u * i + 1u]) >> 2, -32767, 32767), glide(&rv_ing));   /* (half: room for delay on top of a chord) */
        rv_pre[rv_pw] = (int16_t)x;
        x = rv_pre[wrap_back(rv_pw, RV_PRE, back)];
        if (was != back) x += (rv_pre[wrap_back(rv_pw, RV_PRE, was)] - x) * (int32_t)(n - i) / (int32_t)n;   /* (another PREDELAY: over a block) */
        if (++rv_pw == RV_PRE) rv_pw = 0;
        rv_bw += (x - rv_bw) * c->bw / 32768;   /* 26000: ~9 kHz */
        x = allpass(rv_in1, 210u, &wi[0], rv_bw * 16, 24576);
        x = allpass(rv_in2, 158u, &wi[1], x, 24576);
        x = allpass(rv_in3, 561u, &wi[2], x, c->spread);
        x = allpass(rv_in4, 410u, &wi[3], x, c->spread);
        if (up) x += mulq15w(shimmer(clamp((rv_fbl >> 1) + (rv_fbr >> 1), -262136, 262136)), up);
        l = TAP(rv_d1r, c->d1r, wd1[1], c->l[0]) + TAP(rv_d1r, c->d1r, wd1[1], c->l[1]) - TAP(rv_ap1r, c->ap1r, wap1[1], c->l[2])
          + TAP(rv_d2r, c->d2r, wd2[1], c->l[3]) - TAP(rv_d1l, c->d1l, wd1[0], c->l[4])
          - TAP(rv_ap1l, c->ap1l, wap1[0], c->l[5]) - TAP(rv_d2l, c->d2l, wd2[0], c->l[6]);
        r = TAP(rv_d1l, c->d1l, wd1[0], c->r[0]) + TAP(rv_d1l, c->d1l, wd1[0], c->r[1]) - TAP(rv_ap1l, c->ap1l, wap1[0], c->r[2])
          + TAP(rv_d2l, c->d2l, wd2[0], c->r[3]) - TAP(rv_d1r, c->d1r, wd1[1], c->r[4])
          - TAP(rv_ap1r, c->ap1r, wap1[1], c->r[5]) - TAP(rv_d2r, c->d2r, wd2[1], c->r[6]);
        tl = allpass_mod(rv_ap0l, c->ap0l, &wap0[0], x + rv_fbr, -22938, (uint32_t)(rv_mq[0] >> 8));
        tr = allpass_mod(rv_ap0r, c->ap0r, &wap0[1], x + rv_fbl, -22938, (uint32_t)(rv_mq[1] >> 8));
        tl = delay(rv_d1l, c->d1l, &wd1[0], tl);
        tr = delay(rv_d1r, c->d1r, &wd1[1], tr);
        rv_lpl += mulq15w(tl - rv_lpl, damp);
        rv_lpr += mulq15w(tr - rv_lpr, damp);
        tl = delay(rv_d2l, c->d2l, &wd2[0], allpass(rv_ap1l, c->ap1l, &wap1[0], mulq15w(rv_lpl, decay), 16384));
        tr = delay(rv_d2r, c->d2r, &wd2[1], allpass(rv_ap1r, c->ap1r, &wap1[1], mulq15w(rv_lpr, decay), 16384));
        rv_fbl = mulq15w(tl, decay);
        rv_fbr = mulq15w(tr, decay);
        x = dc_block(0, (l * 3 + r) >> 6);      /* a quarter of each in the other; out of Q3 */
        r = dc_block(1, (r * 3 + l) >> 6);
        m = glide(&rv_mix);
        l = 32767 - (m >> 1);                   /* the dry gives way to half */
        st[2u * i] = mulq15w(st[2u * i], l) + mulq15w(x, m);
        st[2u * i + 1u] = mulq15w(st[2u * i + 1u], l) + mulq15w(r, m);
    }
}

/* ---- the tape: the whole sound as a worn loop gives it back. The loop is TP_LOOP blocks round: its worn places (a dip in the
 * level) and its splice (a soft tick) come by again at the same place every turn, as on a real one.
 *   HISS     white, a little bright, not the same in the two channels
 *   EQ       the head and the oxide: the top goes, then the very bottom, a bump at 100 Hz, and the peaks round off
 *   FLUTTER  wow at 0.55 Hz and once a turn, flutter at 7 and 11 Hz: a moving tap on a short line
 *   NOISE    mains hum, crackle, the worn places, the splice
 * All at 0: the sound passes untouched. */
#define TP_LEN 512u
#define TP_LOOP 896u                            /* 5.2 s */
static int32_t tp_line[2u * TP_LEN];
static uint32_t tp_w, tp_rnd = 0x1234567u, tp_lfo[4], tp_hum, tp_turn;
static int32_t tp_d, tp_k, tp_e, tp_gain = 32767 << 8, tp_lp1[2], tp_lp2[2], tp_low[2], tp_sub[2], tp_nz[2], tp_pop, tp_depth;
static glide_t tp_hiss, tp_noise;

static int32_t tape_wear(uint32_t turn)         /* how far down the level is at this place of the loop, 0..127 */
{
    static const struct { uint16_t at; uint8_t half, deep; } W[6] = {{70, 9, 90}, {205, 5, 60}, {333, 14, 45}, {480, 6, 110}, {610, 20, 38}, {790, 8, 75}};
    uint32_t i;
    for (i = 0; i < 6u; i++) {
        int32_t d = iabs((int32_t)turn - (int32_t)W[i].at);
        if (d < W[i].half) return W[i].deep * (W[i].half - d) / W[i].half;
    }
    return 0;
}

static void fx_tape(int32_t *st, uint32_t n, int32_t hiss, int32_t eq, int32_t flut, int32_t noise)   /* each 0..127 */
{
    uint32_t i, c;
    int32_t depth, d1, dd, dk, de, dg, q;
    if (!(hiss | eq | flut | noise) && !tp_hiss.now && !tp_noise.now && !tp_e && !tp_depth && tp_gain == 32767 << 8) {
        tp_low[0] = tp_low[1] = tp_sub[0] = tp_sub[1] = tp_pop = 0; tp_d = 0; tp_k = 32767 << 8;
        return;
    }
    if (++tp_turn >= TP_LOOP) tp_turn = 0;
    glide_to(&tp_hiss, hiss * hiss * 2);
    glide_to(&tp_noise, noise * 258);
    /* the tap: 1/64 of a frame, in a straight line over the block */
    tp_depth += (flut * flut * 2 - tp_depth) / 16; if (iabs(flut * flut * 2 - tp_depth) < 16) tp_depth = flut * flut * 2;
    depth = tp_depth;
    tp_lfo[0] += 53565u * n; tp_lfo[1] += 0xFFFFFFFFu / (TP_LOOP * 256u) * n; tp_lfo[2] += 681700u * n; tp_lfo[3] += 1100000u * n + (tp_rnd >> 12);
    q = sine_i(tp_lfo[0]) * 105 + sine_i(tp_lfo[1]) * 60 + sine_i(tp_lfo[2]) * 4 + sine_i(tp_lfo[3]) * 2;   /* +-171 frames, Q15 */
    d1 = mulq15w((q >> 9) + 176 * 64, depth) << 8;
    dd = (d1 - tp_d) / (int32_t)n;
    dk = (((32767 - eq * 172) << 8) - tp_k) / 1024;
    if (!dk) tp_k = (32767 - eq * 172) << 8;
    de = (eq * 256 << 8) - tp_e; de = iabs(de) < 1024 ? 0 : de / 1024;
    if (!de) tp_e = eq * 256 << 8;
    q = (32767 - tape_wear(tp_turn) * noise * 2) << 8;
    dg = (q - tp_gain) / (int32_t)n;
    if (!dg) tp_gain = q;
    if (tp_turn == 0u) tp_pop += 9000;          /* the splice */
    for (i = 0; i < n; i++) {
        int32_t nz = mulq15w(((sine_i(tp_hum) * 80) >> 15) + ((sine_i(tp_hum * 3u) * 30) >> 15), glide(&tp_noise));
        int32_t k, e, g, h = glide(&tp_hiss);
        uint32_t back, f;
        tp_hum += 4869615u;                     /* 50 Hz */
        tp_rnd ^= tp_rnd << 13; tp_rnd ^= tp_rnd >> 17; tp_rnd ^= tp_rnd << 5;
        if (tp_rnd < 580000u) tp_pop += (int32_t)(tp_rnd >> 6);   /* six a second */
        if (tp_pop) {
            nz += mulq15w((tp_pop * (int32_t)(tp_rnd >> 24) >> 8) - (tp_pop >> 1), tp_noise.now >> 8);
            tp_pop -= (tp_pop >> 5) + 1;
        }
        tp_d += dd; tp_k += dk; tp_e += de; tp_gain += dg;
        k = tp_k >> 8; e = tp_e >> 8; g = tp_gain >> 8;
        back = (uint32_t)(tp_d >> 14); f = (uint32_t)(tp_d >> 8) & 63u;
        for (c = 0; c < 2u; c++) {
            int32_t x = st[2u * i + c], a, b, w = c ? (int32_t)(int16_t)(tp_rnd >> 16) : (int32_t)(int16_t)tp_rnd;
            tp_line[2u * tp_w + c] = x;
            a = tp_line[2u * ((tp_w - back) & (TP_LEN - 1u)) + c];
            b = tp_line[2u * ((tp_w - back - 1u) & (TP_LEN - 1u)) + c];
            x = a + (((b - a) * (int32_t)f) >> 6);
            if (e) {
                a = clamp(x, -60000, 60000);    /* x - x^3 / 3: the peaks round off */
                b = ((a >> 4) * (a >> 4)) >> 10;
                b = (a >> 2) * b / 41196 * 4;
                x = a - mulq15w(b, e);
                tp_low[c] += (x * 256 - tp_low[c]) >> 6;                  /* 110 Hz */
                tp_sub[c] += (x * 256 - tp_sub[c]) >> 8;                  /* 27 Hz */
                x += mulq15w((tp_low[c] >> 10) - (tp_low[c] >> 12) - (tp_sub[c] >> 8), e);
            }
            tp_lp1[c] += mulq15w(x * 16 - tp_lp1[c], k);
            tp_lp2[c] += mulq15w(tp_lp1[c] - tp_lp2[c], k);
            x = mulq15w((tp_lp2[c] + 8) >> 4, g);
            a = w - (tp_nz[c] >> 1); tp_nz[c] = w;
            st[2u * i + c] = x + nz + mulq15(a >> 6, h);                  /* full: -44 dB */
        }
        tp_w = (tp_w + 1u) & (TP_LEN - 1u);
    }
}
