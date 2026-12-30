/* SPDX-License-Identifier: GPL-3.0-only */
/* The sampler: sounds in the flash with the firmware, one or more notes each, played at any pitch.
 *   gen/samples.h        grandpiano, marimba, bowed breath (tools/make_samples.py)
 *   gen/user_samples.h   your own (carica-campioni.html writes it): USER_SOUNDS, a list of {name, zones, how many}
 *   sample_usb.h         the ones sent over USB, in the data flash
 * mu-law keeps a sample in one byte, PCM in two; one channel or two (L R L R). */
enum { SMP_MULAW, SMP_PCM16 };
typedef struct {
    const void *data;
    uint32_t len, loop;                         /* frames; where the loop starts, back from len (0: it plays once) */
    uint32_t step;                              /* frames of it for each of ours at its own pitch, Q16 */
    uint32_t decay;                             /* what it loses each 32 frames, Q20: taken out of the data, put back here */
    uint8_t root, hi, fmt, ch;                  /* its note; the highest it plays */
} zone_t;

#include "user_samples.h"
#include "samples.h"
#ifndef USER_SOUNDS
#define USER_SOUNDS
#endif
static const struct { const char *name; const zone_t *z; uint32_t nz; } SOUNDS[] = {
#ifndef NO_GRANDPIANO
    {"GRANDPIANO", ZONE_GRANDPIANO, sizeof ZONE_GRANDPIANO / sizeof(zone_t)},
#endif
#ifndef NO_MARIMBA
    {"MARIMBA", ZONE_MARIMBA, sizeof ZONE_MARIMBA / sizeof(zone_t)},
#endif
#ifndef NO_BOWED_BREATH
    {"BOWED BREATH", ZONE_BOWED_BREATH, sizeof ZONE_BOWED_BREATH / sizeof(zone_t)},
#endif
    USER_SOUNDS
    {0, 0, 0}
};
#define NSOUND ((int32_t)(sizeof SOUNDS / sizeof SOUNDS[0]) - 1)

static inline int32_t zone_get(const zone_t *z, uint32_t i)
{
    return z->fmt == SMP_PCM16 ? ((const int16_t *)z->data)[i] : MULAW[((const uint8_t *)z->data)[i]];
}
