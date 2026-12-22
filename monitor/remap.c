#include "probe.h"

/* Self-contained read/write proof, CPU0 only. Pages 6..9 evict stale
 * translations. Never store through a view that failed its read checks. */
#define SYNC() __asm__ volatile("csync" ::: "memory")
#define FRAME(p) (0x1000u | (((uintptr_t)(p) - 0x01c00000u) >> 7))
#ifndef FIRST
#define FIRST 0
#endif
#ifndef WARM_WRITES
#define WARM_WRITES 4
#endif
#ifndef TABLE_FLUSH
#define TABLE_FLUSH 0
#endif
_Static_assert(FIRST == 0 || (FIRST >= 10 && FIRST <= 8190), "page pair must fit");
_Static_assert(WARM_WRITES >= 0 && WARM_WRITES <= 4, "four scratch aliases");
static uint32_t saved[2][34];

PROBE {
    volatile uint32_t *const h = (volatile uint32_t *)0x01ee0300;
    volatile uint32_t *const dbg = (volatile uint32_t *)0x01eee244;
    volatile uint16_t *const table = (volatile uint16_t *)0x01c00000;
    volatile uint32_t *const a = (volatile uint32_t *)0x01c4a180;
    volatile uint32_t *const b = (volatile uint32_t *)0x01c61e80;
    volatile uint32_t *const c = (volatile uint32_t *)0x01c52000;
    volatile uint32_t *const base = (volatile uint32_t *)0x01d00000;
    volatile uint32_t *const view = base + FIRST * 32;
    uint16_t saved_pte[6];
    if (h[0] || h[1] || *dbg) return 0;
    uint32_t old_c = *c;
    for (unsigned i = 0; i < 6; i++)
        saved_pte[i] = table[i < 2 ? FIRST+i : i+4];
    for (int j = -1; j <= 32; j++) {
        saved[0][j+1] = a[j];
        saved[1][j+1] = b[j];
    }
    unsigned errors = 0, stores = 0;
    for (unsigned round = 0; round < 3; round++) {
        uint32_t x = 0xac000100u + round*256, y = 0xbd000100u + round*256;
        uint32_t first = round == 1 ? y : x, second = round == 1 ? x : y;
        uint32_t mark = 0xcc000050u + round;
        for (int j = -1; j <= 32; j++) {
            a[j] = x + j;
            b[j] = y + j;
        }
        table[FIRST] = round == 1 ? FRAME(b) : FRAME(a);
        table[FIRST+1] = round == 1 ? FRAME(a) : FRAME(b);
        *c = 0xeabcdef0u;
        for (unsigned i = 6; i < 10; i++) table[i] = FRAME(c);
        SYNC();
        __asm__ volatile("cli" ::: "memory");
        h[1] = FIRST ? FIRST+1 : 9;
        SYNC();
#if TABLE_FLUSH
        h[0] = 0x11;
        SYNC();
        table[FIRST] = table[FIRST];
        SYNC();
        h[0] = 1;
#else
        h[0] = 1;
        SYNC();
        for (unsigned i = 6; i < 10; i++) {
            if (base[32*i] != 0xeabcdef0u) errors++;
            else if (i-6 < WARM_WRITES) base[32*i] = 0xeabcdef0u;
        }
#endif
        SYNC();
        uint32_t low = view[0], edge = view[31], next = view[32];
        if (!errors && low == first && edge == first+31 && next == second &&
            view[13] == first+13 && !*dbg) {
            view[13] = mark;
            SYNC();
            stores++;
        }
        h[0] = 0;
        SYNC();
        h[1] = 0;
        __asm__ volatile("csync\n\tsti" ::: "memory");
        out[round*3] = low;
        out[round*3+1] = edge;
        out[round*3+2] = next;
        out[14] = a[13]; out[15] = b[13];
        for (int j = -1; j <= 32; j++) {
            errors += a[j] != (j == 13 && round != 1 ? mark : x + j);
            errors += b[j] != (j == 13 && round == 1 ? mark : y + j);
        }
        if (errors || *dbg || h[0] || h[1]) break;
    }
    for (int j = -1; j <= 32; j++) {
        a[j] = saved[0][j+1];
        b[j] = saved[1][j+1];
    }
    errors += *c != 0xeabcdef0u;
    *c = old_c;
    for (unsigned i = 0; i < 6; i++) table[i < 2 ? FIRST+i : i+4] = saved_pte[i];
    SYNC();
    for (unsigned i = 0; i < 6; i++) errors += table[i < 2 ? FIRST+i : i+4] != saved_pte[i];
    for (int j = -1; j <= 32; j++)
        errors += a[j] != saved[0][j+1] || b[j] != saved[1][j+1];
    out[9] = stores;
    out[10] = errors;
    out[11] = h[0]; out[12] = h[1]; out[13] = *dbg;
    return 16;
}
