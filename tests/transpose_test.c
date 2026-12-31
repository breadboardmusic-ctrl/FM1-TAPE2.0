/* SPDX-License-Identifier: GPL-3.0-only */
/* Loop transposing, ROOT follow and old projects' arpeggio mode; build as tests/arp_test.c. */
#define main host_main
#include "../firmware/src/tapes.c"
#undef main
#include <assert.h>

int main(void)
{
    static const uint8_t NOW[] = {AM_RANDOM, AM_2UP1DN, AM_SKIP, AM_WALK};
    uint8_t old[NPAR];
    uint32_t i;
    step_t *a = &sq_step[0][0], *b = &sq_step[1][0];
    a->on = b->on = 1; a->cnt = b->cnt = 1; a->n[0] = b->n[0] = 60;
    par[P_FOLLOW] = 1; par[P_ROOT] = 2; root_moved(0);
    assert(a->n[0] == 62 && b->n[0] == 60);             /* only the loop that follows */
    par[P_ROOT] = 0; root_moved(2);
    assert(a->n[0] == 60);                              /* and back */
    assert(sq_octave(0, 12) && a->n[0] == 72 && b->n[0] == 60);
    a->n[0] = NOTE_HI;
    assert(!sq_octave(0, 12) && a->n[0] == NOTE_HI);    /* all or nothing */
    for (i = 0; i < NPAR; i++) old[i] = par[i];
    for (i = 3; i <= 6; i++) {                          /* 2.0, 2.1: RANDOM 3, 2UP1DN 4, SKIP 5, WALK 6 */
        old[P_AMODE] = (uint8_t)i;
        project_unpack(old, P_FOLLOW, 0);
        assert(par[P_AMODE] == NOW[i - 3] && par[P_FOLLOW] == par_init[P_FOLLOW]);
    }
    old[P_AMODE] = AM_2UP1DN; old[P_FOLLOW] = 5;        /* a new project stays as it is */
    project_unpack(old, NPAR, 0);
    assert(par[P_AMODE] == AM_2UP1DN && par[P_FOLLOW] == 5);
    /* ROOT FROM SEQ 2: its D moves loop 1 and the keys up 2 */
    par[P_ROOT] = 0; par[P_FOLLOW] = 1; par[P_ROOTSEQ] = 2;
    b->on = 1; b->cnt = 1; b->n[0] = 62; sq[1].left = 0; sq[1].at = 15; par[P_LEN1 + 1] = 16;
    root_lead();
    assert(seq_delta == 2 && key_off() == 2);
    assert(written(0, 62) == 60 && written(1, 62) == 62 && written(2, 62) == 62);    /* follower, leader, neither */
    b->on = 0; sq[1].at = 15; root_lead(); assert(seq_delta == 2);                  /* an empty step keeps it */
    par[P_ROOTSEQ] = 0; root_lead(); assert(seq_delta == 0);
    /* the lights show what sounds; past the last key, an octave down */
    par[P_ROOT] = 2; octave = 0;
    voice[0].gate = 1; voice[0].note = KEY0 + 2; app_loop();
    assert(host_leds >> KEY_LED(2) & 1u && !(host_leds >> KEY_LED(0) & 1u));
    voice[0].note = KEY0 + 28; app_loop();
    assert(host_leds >> KEY_LED(16) & 1u);
    puts("transpose test passed");
    return 0;
}
