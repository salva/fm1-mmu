#include "probe.h"

/* Fill consecutive slots with known scratch pages. Distinguish stale
 * translations from stale data by changing both backing words each round. */
#ifndef DISTANCE
#define DISTANCE 1
#endif
#ifndef STRIDE
#define STRIDE 1
#endif
#define N (1 + DISTANCE * STRIDE)
_Static_assert(N <= 1024, "low SRAM table budget");
static uint16_t backup[N];
#define SYNC() __asm__ volatile("csync" ::: "memory")

PROBE {
    volatile uint32_t *const h = (volatile uint32_t *)0x01ee0300;
    volatile uint32_t *const dbg = (volatile uint32_t *)0x01eee244;
    volatile uint16_t *const table = (volatile uint16_t *)0x01c00000;
    volatile uint32_t *const a = (volatile uint32_t *)0x01c48000;
    volatile uint32_t *const b = (volatile uint32_t *)0x01c58000;
    volatile const uint32_t *const v = (volatile const uint32_t *)0x01d00000;
    if (h[0] || h[1] || *dbg) return 0;
    for (unsigned i = 0; i < N; i++) {
        backup[i] = table[i];
        table[i] = 0x1900;
    }
    unsigned errors = 0;
    for (unsigned i = 0; i < 3; i++) {
        uint32_t x = 0xa0001234u + i, y = 0xb0005678u + i;
        *a = x;
        *b = y;
        table[0] = i == 1 ? 0x1b00 : 0x1900;
        SYNC();
        __asm__ volatile("cli" ::: "memory");
        h[1] = N - 1;
        SYNC();
        h[0] = 1;
        SYNC();
        uint32_t before = *v;
        for (unsigned j = STRIDE; j < N; j += STRIDE) {
            uint32_t val = v[j * 32];
            errors += (val != x);
        }
        SYNC();
        uint32_t after = *v;
        SYNC();
        h[0] = 0;
        SYNC();
        h[1] = 0;
        __asm__ volatile("csync\n\tsti" ::: "memory");
        out[2*i] = before;
        out[2*i+1] = after;
        errors += (*a != x || *b != y);
        if (h[0] || h[1] || *dbg) break;
    }
    for (unsigned i = 0; i < N; i++) table[i] = backup[i];
    SYNC();
    for (unsigned i = 0; i < N; i++) errors += table[i] != backup[i];
    out[6] = errors;
    out[7] = h[0];
    out[8] = h[1];
    out[9] = *dbg;
    return 10;
}
