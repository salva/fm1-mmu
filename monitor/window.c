#include "probe.h"

/* CPU0 data reads only at the candidate window. Only known SRAM is seeded.
 * The low 16 KiB are reserved by our monitor, not by normal G1. */
#ifndef WINDOW
#define WINDOW 0x01d00000u
#endif
#ifndef FLAGS
#define FLAGS 0x1000u
#endif
#ifndef ENABLE
#define ENABLE 1u
#endif
#ifndef OFFSET
#define OFFSET 0u
#endif
#ifndef LAST
#define LAST 1u
#endif
#ifndef SEED
#define SEED 0x51c4ab90u
#endif
#ifndef REVERSE
#define REVERSE 0
#endif
#define SYNC() __asm__ volatile("csync" ::: "memory")
#define RAM 0x01c00000u
#define A 0x01c48000u
#define B 0x01c58000u
#define PTE(addr) (FLAGS | (((addr)-RAM) >> 7))
_Static_assert(OFFSET < 256 && !(OFFSET & 3), "aligned word within pair");
_Static_assert(LAST <= 1, "two table entries");

PROBE {
    volatile uint32_t *const h = (volatile uint32_t *)0x01ee0300;
    volatile uint32_t *const dbg = (volatile uint32_t *)0x01eee244;
    volatile uint16_t *const table = (volatile uint16_t *)RAM;
    volatile uint32_t *const a = (volatile uint32_t *)A;
    volatile uint32_t *const b = (volatile uint32_t *)B;
    volatile const uint32_t *const view = (volatile const uint32_t *)(WINDOW + OFFSET);
    out[0] = h[0]; out[1] = h[1]; out[2] = *dbg;
    if (out[0] || out[1] || out[2]) return 3;
    const uint16_t old0 = table[0], old1 = table[1];
    for (unsigned i = 0; i < 64; ++i) {
        a[i] = SEED + i;
        b[i] = ~SEED - i;
    }
    unsigned done = 0;
    for (unsigned i = 0; i < 3; ++i) {
        unsigned swap = (i == 1) ^ REVERSE;
        table[0] = swap ? PTE(B) : PTE(A);
        table[1] = swap ? PTE(A) : PTE(B);
        SYNC();
        __asm__ volatile("cli" ::: "memory");
        h[1] = LAST;
        SYNC();
        h[0] = ENABLE;
        SYNC();
        uint32_t readback = h[0], value = *view;
        SYNC();
        h[0] = 0;
        SYNC();
        h[1] = 0;
        __asm__ volatile("csync\n\tsti" ::: "memory");
        out[3+i] = value;
        out[6+i] = *dbg;
        done++;
        if (readback != ENABLE || out[6+i] || h[0] || h[1]) break;
    }
    table[0] = old0;
    table[1] = old1;
    SYNC();
    uint32_t errors = (table[0] != old0 || table[1] != old1);
    for (unsigned i = 0; i < 64; ++i)
        errors += (a[i] != SEED + i || b[i] != ~SEED - i);
    out[0] = WINDOW + OFFSET; out[1] = PTE(A); out[2] = PTE(B);
    out[9] = done; out[10] = errors;
    out[11] = h[0]; out[12] = h[1]; out[13] = *dbg;
    return 14;
}
