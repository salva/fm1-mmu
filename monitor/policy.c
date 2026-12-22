#include "probe.h"

/* Replay each trace for each victim. A hit returns the old translation,
 * a miss sees the new one. Use a far, in-range store to start cold. */
#ifndef FLUSH
#define FLUSH 0
#endif
#ifndef MODE
#define MODE 1
#endif
#ifndef STEP
#define STEP 1
#endif
#ifndef ATTR
#define ATTR 0
#endif
_Static_assert(ATTR >= 0 && ATTR < 8, "upper PTE bits");
_Static_assert(STEP > 0 && 32 + 4*STEP < 8191, "five pages");
#define SYNC() __asm__ volatile("csync" ::: "memory")
PROBE {
    volatile uint32_t *h = (volatile uint32_t *)0x01ee0300;
    volatile uint32_t *dbg = (volatile uint32_t *)0x01eee244;
    volatile uint16_t *table = (volatile uint16_t *)0x01c00000;
    volatile uint32_t *v = (volatile uint32_t *)(0x01d00000 + 128*32);
    volatile uint32_t *a = (volatile uint32_t *)0x01c48000;
    volatile uint32_t *b = (volatile uint32_t *)0x01c58000;
    if (h[0] || h[1] || *dbg) return 0;
    uint32_t sa = *a, sb = *b;
    uint16_t old[5];
    for (unsigned j = 0; j < 5; j++) old[j] = table[32+j*STEP];
    unsigned errors = 0, count = 0;
    for (unsigned store = 0; store < 2; store++) {
        unsigned size = store ? 2 : 4;
        /* Fill, then optionally revisit slot r and introduce one miss. */
        for (int r = -2; r < (int)size; r++) {
            unsigned mask = 0;
            for (unsigned victim = 0; victim <= size; victim++) {
                for (unsigned j = 0; j <= size; j++)
                    table[32+j*STEP] = 0x1900 | (ATTR << 13);
                *a = 100; *b = 200;
                SYNC();
                __asm__ volatile("cli" ::: "memory");
                h[1] = 8191;
                SYNC();
                h[0] = 0x11;
                SYNC();
                table[8191] = table[8191];
                SYNC();
                h[0] = MODE;
                SYNC();
                for (unsigned k = 0; k < size + (r >= 0) + (r >= -1); k++) {
                    unsigned j = k == size && r >= 0 ? (unsigned)r : k < size ? k : size;
                    if (store) v[j*STEP*32] = 100;
                    else errors += v[j*STEP*32] != 100;
                    SYNC();
                }
                h[0] = 0;
                SYNC();
                table[32+victim*STEP] = 0x1b00 | (ATTR << 13);
                SYNC();
                h[0] = MODE;
                SYNC();
                if (FLUSH) {
                    h[0] = 0x11;
                    SYNC();
                    table[8191] = table[8191];
                    SYNC();
                    h[0] = MODE;
                    SYNC();
                }
                unsigned value = 0;
                if (store) v[victim*STEP*32] = 300;
                else value = v[victim*STEP*32];
                SYNC();
                h[0] = 0;
                SYNC();
                h[1] = 0;
                __asm__ volatile("csync\n\tsti" ::: "memory");
                if (store ? *a == 300 : value == 100) mask |= 1u << victim;
                errors += store ? !((*a == 300 && *b == 200) || (*a == 100 && *b == 300))
                                : (value != 100 && value != 200);
                count++;
                if (errors || h[0] || h[1] || *dbg) goto restore;
            }
            out[6*store+r+2] = mask;
        }
    }
restore:
    *a = sa; *b = sb;
    for (unsigned j = 0; j < 5; j++) table[32+j*STEP] = old[j];
    SYNC();
    for (unsigned j = 0; j < 5; j++) errors += table[32+j*STEP] != old[j];
    out[10] = count; out[11] = errors; out[12] = *a != sa || *b != sb;
    out[13] = h[0] | h[1] | *dbg;
    return 14;
}
