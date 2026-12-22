#include "probe.h"

/* First test: no data accesses except these two HMEM registers during pulse. */
PROBE {
    volatile uint32_t *const h = (volatile uint32_t *)0x01ee0300;
    volatile uint32_t *const dbg = (volatile uint32_t *)0x01eee244;
    uint32_t initial = h[0], limit = h[1], status = *dbg;
    out[0] = initial;
    out[1] = limit;
    out[2] = status;
    if (initial || limit || status) return 3;
    __asm__ volatile("cli" ::: "memory");
    h[0] = 1;
    __asm__ volatile("csync" ::: "memory");
    uint32_t active = h[0], end = h[1];
    h[0] = 0;
    __asm__ volatile("csync\n\tsti" ::: "memory");
    out[3] = active;
    out[4] = end;
    out[5] = h[0];
    out[6] = h[1];
    out[7] = *dbg;
    return 8;
}
