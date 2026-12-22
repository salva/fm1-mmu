#include "probe.h"

/* Copy one aligned word between scratch and PTEs 704/705 using DCP.
 * No accesses through the window. */
#ifndef MODE
#define MODE 1
#endif
#ifndef LIMIT
#define LIMIT 705
#endif
#ifndef READ_TABLE
#define READ_TABLE 0
#endif
_Static_assert((MODE & ~0x30u) == 1, "enabled HMEM modes");
static volatile uint32_t task[8] __attribute__((aligned(32)));
static volatile uint32_t scratch;
#define SYNC() __asm__ volatile("csync" ::: "memory")
PROBE {
    volatile uint32_t *d = (volatile uint32_t *)0x41300;
    volatile uint32_t *h = (volatile uint32_t *)0x01ee0300;
    volatile uint32_t *dbg = (volatile uint32_t *)0x01eee244;
    volatile uint32_t *p = (volatile uint32_t *)(0x01c00000 + 704*2);
    if (d[0] != 8 || d[1] || h[0] || h[1] || *dbg) return 0;
    uint32_t old = *p;
    *p = 0x19001900;
    scratch = 0x1b001b00;
    task[0] = 4;
    task[1] = (uintptr_t)(READ_TABLE ? p : &scratch);
    task[2] = 0;
    task[3] = (uintptr_t)(READ_TABLE ? &scratch : p);
    SYNC();
    __asm__ volatile("cli" ::: "memory");
    h[1] = LIMIT;
    SYNC();
    h[0] = MODE;
    SYNC();
    d[1] = (uintptr_t)task;
    d[0] = 0x10b;
    SYNC();
    unsigned n = 0;
    while (!(d[0] & 0xa0) && n < 100000) n++;
    uint32_t status = d[0];
    if (!(status & 0x80)) for (;;) {}
    d[0] = status | 0x40;
    SYNC();
    d[0] = 8;
    d[1] = 0;
    SYNC();
    out[0] = h[0]; out[1] = h[1]; out[2] = status; out[3] = READ_TABLE ? scratch : *p;
    h[0] = 0;
    SYNC();
    h[1] = 0;
    SYNC();
    *p = old;
    __asm__ volatile("csync\n\tsti" ::: "memory");
    out[4] = *dbg; out[5] = h[0] | h[1] | (*p != old) | (d[0] != 8) | d[1];
    return 6;
}
