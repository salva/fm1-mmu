#include "probe.h"

/* A different virtual page per case. Check the physical destination
 * independently; a translated reread alone cannot establish writability. */
#ifndef ATTR
#define ATTR 0
#endif
#ifndef STORE
#define STORE 0
#endif
#ifndef GROUP
#define GROUP 0
#endif
_Static_assert(ATTR >= 0 && ATTR < 8 && GROUP >= 0 && GROUP < 8, "trial range");
#define SYNC() __asm__ volatile("csync" ::: "memory")
enum { PAGE = 512 + 32*GROUP + 8*STORE + ATTR, FRAME = 0xa20 };

PROBE {
    volatile uint32_t *const h = (volatile uint32_t *)0x01ee0300;
    volatile uint32_t *const dbg = (volatile uint32_t *)0x01eee244;
    volatile uint16_t *const entry = (volatile uint16_t *)(0x01c00000 + 2*PAGE);
    volatile uint32_t *const a = (volatile uint32_t *)(0x01c00000 + 128*FRAME);
    volatile uint32_t *const v = (volatile uint32_t *)(0x01d00000 + 128*PAGE);
    uint32_t saved[32];
    if (h[0] || h[1] || *dbg) return 0;
    uint16_t old = *entry, pte = FRAME | 0x1000 | (ATTR << 13);
    uint32_t tag = 0x76100000u + PAGE*64, marker = ~tag;
    for (unsigned j = 0; j < 32; j++) {
        saved[j] = a[j];
        a[j] = tag+j;
    }
    *entry = pte;
    SYNC();
    __asm__ volatile("cli" ::: "memory");
    h[1] = PAGE;
    SYNC();
    h[0] = 1;
    SYNC();
    unsigned wrong = 0;
    for (unsigned j = 0; j < 32; j++) wrong += v[j] != tag+j;
    SYNC();
    unsigned issued = 0;
    if (STORE && !wrong && !*dbg) {
        v[11] = marker;
        SYNC();
        issued = 1;
    }
    uint32_t via = v[11];
    SYNC();
    h[0] = 0;
    SYNC();
    h[1] = 0;
    __asm__ volatile("csync\n\tsti" ::: "memory");
    uint32_t direct = a[11], errors = 0;
    uint16_t after = *entry;
    for (unsigned j = 0; j < 32; j++) {
        errors += a[j] != ((j == 11 && issued) ? marker : tag+j);
        a[j] = saved[j];
    }
    *entry = old;
    SYNC();
    out[0] = PAGE; out[1] = pte; out[2] = after; out[3] = wrong;
    out[4] = issued; out[5] = via; out[6] = direct; out[7] = errors;
    out[8] = h[0]; out[9] = h[1]; out[10] = *dbg;
    out[11] = *entry != old;
    for (unsigned j = 0; j < 32; j++) out[11] += a[j] != saved[j];
    return 12;
}
