#include "probe.h"

/* Each replay samples just one victim: observing another victim first
 * would change replacement state. Page 0 is the target within a replay. */
#ifndef MODE
#define MODE 1
#endif
#ifndef STRIDE
#define STRIDE 1
#endif
#ifndef ACTION
#define ACTION 0
#endif
#ifndef REHIT
#define REHIT 0
#endif
#ifndef BASE
#define BASE 1200
#endif
#ifndef SLOT
#define SLOT 8191
#endif
_Static_assert(STRIDE > 0 && BASE >= 0 && BASE + 128 + 105*STRIDE < 8192, "table bounds");
_Static_assert(SLOT >= 0 && SLOT < 8192 && ACTION >= 0 && ACTION <= 13, "flush test");
#define SYNC() __asm__ volatile("csync" ::: "memory")
static inline uint32_t measure_residency(uint32_t *out, unsigned stride,
                                         unsigned rehit, unsigned worker)
{
    volatile uint32_t *h = (volatile uint32_t *)0x01ee0300;
    volatile uint32_t *dbg = (volatile uint32_t *)0x01eee244;
    volatile uint16_t *table = (volatile uint16_t *)0x01c00000;
    volatile uint32_t *a = (volatile uint32_t *)0x01c48000;
    volatile uint32_t *b = (volatile uint32_t *)0x01c58000;
    volatile uint32_t *c = (volatile uint32_t *)0x01c52000;
    if (h[0] || h[1] || *dbg) return 0;
    unsigned sa = a[0], wa = a[1], sb = b[0], wb = b[1], sc = c[0];
    unsigned errors = 0, count = 0;
    uint16_t saved[10];
    for (unsigned kind = 0; kind < 2; kind++) {
        unsigned reads = 0, writes = 0;
        for (unsigned n = 0; n <= 8; n++) {
            unsigned page = BASE + n*12*stride + kind*128;
            volatile uint32_t *v = (volatile uint32_t *)(0x01d00000 + 128*page);
            for (unsigned j = 0; j < 10; j++) {
                saved[j] = table[page+j*stride];
                table[page+j*stride] = j ? 0x1a40 : 0x1900;
            }
            a[0] = 100; b[0] = 200; a[1] = b[1] = 0; c[0] = 300;
            SYNC();
            __asm__ volatile("cli" ::: "memory");
            h[1] = ACTION == 11 || ACTION == 13 ? 8191 : page + 9*stride;
            SYNC();
            if (worker) {
                /* CPU1 starts each replay cold, including reused page indices. */
                h[0] = 0x21;
                SYNC();
                table[page] = 0x1900;
                SYNC();
            }
            h[0] = MODE;
            SYNC();
            errors += v[0] != 100;
            v[1] = 11;
            SYNC();
            errors += a[1] != 11;
            for (unsigned j = 1; j <= n; j++) {
                if (rehit && j == n) {
                    if (kind) v[1] = 11;
                    else errors += v[0] != 100;
                }
                if (kind) v[32*j*stride] = 300;
                else errors += v[32*j*stride] != 300;
            }
            SYNC();
            h[0] = 0;
            SYNC();
            table[page] = 0x1b00;
            a[0] = 101;
            SYNC();
            h[0] = MODE;
            SYNC();
            /* Same-value active table writes, target or another slot. */
            if (ACTION == 13) (void)table[SLOT];
            else if (ACTION >= 11) table[SLOT] = table[SLOT];
            else if (ACTION) table[page+ACTION-1] = table[page+ACTION-1];
            SYNC();
            unsigned val = v[0];
            v[1] = 22;
            SYNC();
            h[0] = 0;
            SYNC();
            h[1] = 0;
            SYNC();
            if (!worker) __asm__ volatile("sti" ::: "memory");
            if (val == 200) reads |= 1u << n;
            if (b[1] == 22) writes |= 1u << n;
            errors += (val != 101 && val != 200) || c[0] != 300 ||
                      !((a[1] == 11 && b[1] == 22) || (a[1] == 22 && !b[1]));
            for (unsigned j = 0; j < 10; j++) table[page+j*stride] = saved[j];
            SYNC();
            for (unsigned j = 0; j < 10; j++) errors += table[page+j*stride] != saved[j];
            count++;
            if (errors || h[0] || h[1] || *dbg) break;
        }
        out[2*kind] = reads; out[2*kind+1] = writes;
        if (errors || h[0] || h[1] || *dbg) break;
    }
    a[0] = sa; a[1] = wa; b[0] = sb; b[1] = wb; c[0] = sc;
    SYNC();
    out[4] = count; out[5] = errors; out[6] = h[0] | h[1] | *dbg;
    out[7] = a[0] != sa || a[1] != wa || b[0] != sb || b[1] != wb || c[0] != sc;
    return 8;
}

#ifndef CPU1_RESIDENCY
PROBE {
    return measure_residency(out, STRIDE, REHIT, 0);
}
#endif
