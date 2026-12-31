/* SPDX-License-Identifier: GPL-3.0-only */
/* The arpeggio's modes, on this computer:  cc -w -DDINGHY_HOST -Ifirmware/hal -Ifirmware/src -Ifirmware/gen tests/arp_test.c
 * (macOS: add -D'section(x)=used') */
#define main host_main
#include "../firmware/src/tapes.c"
#undef main
#include <assert.h>

int main(void)
{
    static const int32_t UP2[] = {60, 62, 64, 62, 64, 65, 64, 65, 60, 65}, SKIP[] = {60, 64, 62, 65, 64, 60, 65, 62};
    volatile uint32_t set[4] = {0, 1u << 28 | 1u << 30, 1u << 0 | 1u << 1, 0};   /* C D E F (60 62 64 65) */
    volatile uint32_t one[4] = {0, 1u << 28, 0, 0};
    int32_t last, dir = 1, n, prev;
    uint32_t i, k, m, r = 1;
    for (last = -1, k = 0, i = 0; i < 10u; i++) assert(arp_next(set, AM_2UP1DN, 1, &last, &dir, &k, 0) == UP2[i]);
    for (last = -1, k = 0, i = 0; i < 8u; i++) assert(arp_next(set, AM_SKIP, 1, &last, &dir, &k, 0) == SKIP[i]);
    for (last = -1, prev = -1, i = 0; i < 1000u; i++, prev = n) {   /* WALK: a neighbour each time, over two octaves */
        r ^= r << 13; r ^= r >> 17; r ^= r << 5;
        n = arp_next(set, AM_WALK, 2, &last, &dir, &k, r >> 8);
        assert(n >= 60 && n <= 77 && (prev < 0 || (n != prev && abs(n - prev) <= 7)));   /* (F4 to C5: 7) */
    }
    for (m = 0; m < AM_ALL; m++)                                    /* a single note, in every mode */
        for (last = -1, k = 0, i = 0; i < 4u; i++) assert(arp_next(one, m, 1, &last, &dir, &k, i) == 60);
    puts("arp test passed");
    return 0;
}
