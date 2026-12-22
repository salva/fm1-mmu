#include "probe.h"

/* Prime both paths on A, repoint to B, pulse CON, then test each path.
 * HOLD leaves each candidate set for both the cold and stale accesses. */
#ifndef HOLD
#define HOLD 0
#endif
#ifndef ENABLED
#define ENABLED 0
#endif
#ifndef MODE
#define MODE 1
#endif
#ifndef LIVE
#define LIVE 0
#endif
_Static_assert(!HOLD || (!LIVE && (MODE & ~0x30u) == 1), "enabled modes only");
#define SYNC() __asm__ volatile("csync" ::: "memory")
PROBE {
    volatile uint32_t *const h = (volatile uint32_t *)0x01ee0300;
    volatile uint32_t *const dbg = (volatile uint32_t *)0x01eee244;
    volatile uint16_t *const table = (volatile uint16_t *)0x01c00000;
    volatile uint32_t *const a = (volatile uint32_t *)0x01c48000;
    volatile uint32_t *const b = (volatile uint32_t *)0x01c58000;
    if (h[0] || h[1] || *dbg) return 0;
    uint32_t sa = a[0], sb = b[0], wa = a[1], wb = b[1];
    unsigned retained = 0, reads = 0, writes = 0, errors = 0, count = 0;
    for (unsigned i = 0; i < 32; i++) {
        unsigned page = 1024 + ENABLED*32 + i;
        volatile uint32_t *v = (volatile uint32_t *)(0x01d00000 + page*128);
        uint16_t old = table[page];
        uint32_t bit = 1u << i;
        uint32_t candidate = MODE | (i ? bit : 0);
        a[0] = 100; b[0] = 200; a[1] = b[1] = 0;
        table[page] = 0x1900;
        SYNC();
        __asm__ volatile("cli" ::: "memory");
        h[1] = page;
        SYNC();
        if (HOLD) {
            h[0] = 0x11;
            SYNC();
            table[page] = 0x1900;
            SYNC();
        }
        h[0] = HOLD ? candidate : MODE;
        SYNC();
        if (HOLD && h[0] != (candidate & 0x31)) errors |= bit;
        unsigned x = v[0];
        v[1] = 11;
        SYNC();
        unsigned initial = a[1];
        if (!LIVE) h[0] = 0;
        SYNC();
        table[page] = 0x1b00;
        a[0] = 101;
        SYNC();
        /* Index zero is the no-extra-bit control. */
        if (!LIVE) h[0] = HOLD ? candidate : ENABLED | (i ? bit : 0);
        SYNC();
        unsigned observed = h[0];
        if (HOLD && observed != (candidate & 0x31)) errors |= bit;
        if (!LIVE && !HOLD) h[0] = MODE;
        SYNC();
        unsigned y = v[0];
        v[1] = 22;
        SYNC();
        h[0] = 0;
        SYNC();
        unsigned limit = h[1];
        h[1] = 0;
        __asm__ volatile("csync\n\tsti" ::: "memory");
        if (observed & bit) retained |= bit;
        if (y == 200) reads |= bit;
        if (b[1] == 22) writes |= bit;
        if (x != 100 || initial != 11 || (y != 101 && y != 200) ||
            !((a[1] == 11 && b[1] == 22) || (a[1] == 22 && !b[1])) ||
            (LIVE ? observed != MODE : (observed & ~(bit | ENABLED | (HOLD ? MODE : 0)))) ||
            limit != page ||
            table[page] != 0x1b00 || h[0] || h[1] || *dbg) errors |= bit;
        table[page] = old;
        SYNC();
        if (table[page] != old) errors |= bit;
        count++;
        if (errors) break;
    }
    a[0] = sa; b[0] = sb; a[1] = wa; b[1] = wb;
    SYNC();
    out[0] = count; out[1] = retained; out[2] = reads; out[3] = writes;
    out[4] = errors; out[5] = h[0]; out[6] = h[1]; out[7] = *dbg;
    out[8] = a[0] != sa || b[0] != sb || a[1] != wa || b[1] != wb;
    return 9;
}
