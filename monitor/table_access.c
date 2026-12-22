#include "probe.h"

/* Access a reserved table halfword directly, without using the window. */
#ifndef INDEX
#define INDEX 64
#endif
#ifndef LIMIT
#define LIMIT 64
#endif
#ifndef MODE
#define MODE 1
#endif
#ifndef STORE
#define STORE 0
#endif
_Static_assert(INDEX >= 0 && INDEX < 8192, "table reservation");
#define SYNC() __asm__ volatile("csync" ::: "memory")
PROBE {
    volatile uint32_t *h = (volatile uint32_t *)0x01ee0300;
    volatile uint32_t *dbg = (volatile uint32_t *)0x01eee244;
    volatile uint16_t *p = (volatile uint16_t *)(0x01c00000 + 2*INDEX);
    if (h[0] || h[1] || *dbg) return 0;
    uint16_t old = *p;
    __asm__ volatile("cli" ::: "memory");
    h[1] = LIMIT;
    SYNC();
    h[0] = MODE;
    SYNC();
    if (STORE) *p = old;
    else out[0] = *p == old;
    SYNC();
    out[1] = h[0];
    out[2] = h[1];
    h[0] = 0;
    SYNC();
    h[1] = 0;
    __asm__ volatile("csync\n\tsti" ::: "memory");
    out[3] = *p == old;
    out[4] = *dbg;
    return 5;
}
