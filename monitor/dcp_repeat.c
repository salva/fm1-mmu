#include "probe.h"

/* Two identical DCP requests, with a different page table between them. */
#ifndef MODE
#define MODE 1
#endif
#ifndef REFRESH
#define REFRESH 0
#endif
#ifndef RESTART
#define RESTART 0
#endif
#ifndef DISTANCE
#define DISTANCE 0
#endif
#ifndef TRAFFIC
#define TRAFFIC 3
#endif
_Static_assert(DISTANCE <= 32 && TRAFFIC <= 3, "scratch table range");
_Static_assert((MODE & ~0x30u) == 1, "enabled HMEM mode");
static volatile uint32_t task[8] __attribute__((aligned(32)));
#define SYNC() __asm__ volatile("csync" ::: "memory")
PROBE {
    volatile uint32_t *d = (volatile uint32_t *)0x41300;
    volatile uint32_t *h = (volatile uint32_t *)0x01ee0300;
    volatile uint32_t *dbg = (volatile uint32_t *)0x01eee244;
    volatile uint16_t *p = (volatile uint16_t *)(0x01c00000 + 704*2);
    volatile uint32_t *a = (volatile uint32_t *)0x01c48000;
    volatile uint32_t *b = (volatile uint32_t *)0x01c4a000;
    volatile uint32_t *x = (volatile uint32_t *)0x01c58000;
    volatile uint32_t *y = (volatile uint32_t *)0x01c5a000;
    if (d[0] != 8 || d[1] || h[0] || h[1] || *dbg) return 0;
    uint32_t sa = *a, sb = *b, sx = *x, sy = *y;
    uint16_t ps = p[0], pd = p[2];
    uint16_t saved[64];
    for (unsigned j = 0; j < DISTANCE; j++) {
        saved[j] = p[4+j]; saved[32+j] = p[36+j];
        p[4+j] = 0x1900; p[36+j] = 0x1b00;
    }
    task[0] = 4; task[1] = 0x01d00000 + 704*128;
    task[2] = 0; task[3] = 0x01d00000 + 706*128;
    __asm__ volatile("cli" ::: "memory");
    h[1] = DISTANCE ? 739+DISTANCE : 706;
    SYNC();
    for (unsigned i = 0; i < 2; i++) {
        *a = 0xaa00 + i; *b = 0xbb00 + i; *x = *y = 0;
        if (!i || REFRESH) h[0] = 0x11;
        SYNC();
        p[0] = i ? 0x1940 : 0x1900;
        p[2] = i ? 0x1b40 : 0x1b00;
        SYNC();
        h[0] = MODE;
        SYNC();
        d[1] = (uintptr_t)task;
        d[0] = 0x10b;
        SYNC();
        while (!(d[0] & 0x80)) {} /* watchdog if hardware stalls */
        out[3*i] = d[0];
        d[0] |= 0x40;
        SYNC();
        if (i || RESTART) { d[0] = 8; d[1] = 0; }
        SYNC();
        out[3*i+1] = *x; out[3*i+2] = *y;
        if (DISTANCE && !i) {
            uint32_t src = task[1], dst = task[3];
            for (unsigned j = 0; j < DISTANCE; j++) {
                task[1] = TRAFFIC & 1 ? 0x01d00000 + (708+j)*128 : (uintptr_t)a;
                task[3] = TRAFFIC & 2 ? 0x01d00000 + (740+j)*128 : (uintptr_t)x;
                *x = 0;
                SYNC();
                d[1] = (uintptr_t)task;
                d[0] = 0x10b;
                SYNC();
                while (!(d[0] & 0x80)) {}
                if (*x != 0xaa00 || d[0] != 0x8b) out[0] |= 0x80000000u;
                d[0] |= 0x40;
                SYNC();
            }
            task[1] = src; task[3] = dst;
            SYNC();
        }
        h[0] = 0;
        SYNC();
    }
    h[1] = 0;
    SYNC();
    *a = sa; *b = sb; *x = sx; *y = sy;
    p[0] = ps; p[2] = pd;
    for (unsigned j = 0; j < DISTANCE; j++) {
        p[4+j] = saved[j]; p[36+j] = saved[32+j];
    }
    __asm__ volatile("csync\n\tsti" ::: "memory");
    out[6] = *dbg | h[0] | h[1] | d[1] | (d[0] != 8);
    out[7] = *a != sa || *b != sb || *x != sx || *y != sy || p[0] != ps || p[2] != pd;
    for (unsigned j = 0; j < DISTANCE; j++)
        out[7] += p[4+j] != saved[j] || p[36+j] != saved[32+j];
    return 8;
}
