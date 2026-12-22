#include "probe.h"

/* Characterize only the SDK's RW page limit. Do not enable translation. */
#ifndef LIMIT
#define LIMIT 1u
#endif
PROBE {
    volatile uint32_t *const hmem = (volatile uint32_t *)0x01ee0300;
    volatile uint32_t *const dbg = (volatile uint32_t *)0x01eee244;
    uint32_t control = hmem[0], saved = hmem[1], before = *dbg;
    out[0] = control;
    out[1] = saved;
    out[2] = before;
    if (control || saved || before) return 3;
    hmem[1] = LIMIT;
    __asm__ volatile("csync" ::: "memory");
    uint32_t readback = hmem[1], during = hmem[0];
    hmem[1] = saved;
    __asm__ volatile("csync" ::: "memory");
    out[3] = LIMIT;
    out[4] = readback;
    out[5] = during;
    out[6] = hmem[1];
    out[7] = hmem[0];
    out[8] = *dbg;
    return 9;
}
