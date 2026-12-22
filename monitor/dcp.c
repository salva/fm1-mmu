#include "probe.h"

/* WL82 cpu.a(dma.c.o): DCP single-copy descriptor, byte length. */
static volatile uint32_t task[8] __attribute__((aligned(32)));
#ifndef PATH
#define PATH 0
#endif
#ifndef MODE
#define MODE 1
#endif
#ifndef ATTR
#define ATTR 0
#endif
#ifndef SPLIT
#define SPLIT 0
#endif
#ifndef STALE
#define STALE 0
#endif
_Static_assert(!STALE || !SPLIT, "CPU0 stale translation test");
#define VS (0x01d00000 + 704*128)
#define VD (0x01d00000 + 706*128)
_Static_assert(!SPLIT || PATH == 3, "split needs virtual endpoints");
_Static_assert(PATH >= 0 && PATH < 4 && ATTR >= 0 && ATTR < 8, "trial");
_Static_assert((MODE & ~0x30u) == 1, "HMEM settings");
#define SYNC() __asm__ volatile("csync" ::: "memory")
PROBE {
    volatile uint32_t *d = (volatile uint32_t *)0x41300;
    volatile uint32_t *h = (volatile uint32_t *)0x01ee0300;
    volatile uint32_t *dbg = (volatile uint32_t *)0x01eee244;
    volatile uint16_t *p = (volatile uint16_t *)(0x01c00000 + 2*704);
    volatile uint32_t *src = (volatile uint32_t *)0x01c48000;
    volatile uint32_t *dst = (volatile uint32_t *)0x01c58000;
    uint32_t con = d[0], adr = d[1];
    out[0] = con; out[1] = adr;
    if (con != 8 || adr || *dbg || h[0] || h[1]) return 2;
    volatile uint32_t *src2 = (volatile uint32_t *)0x01c4a000;
    volatile uint32_t *dst2 = (volatile uint32_t *)0x01c5a000;
    uint32_t saved[4][50];
    uint16_t prev[4] = {p[0], p[1], p[2], p[3]};
    /* Each successive virtual page jumps 8 KiB in physical SRAM. */
    for (int i = -1; i <= 48; i++) {
        saved[0][i+1] = src[i]; saved[1][i+1] = dst[i];
        saved[2][i+1] = src2[i]; saved[3][i+1] = dst2[i];
        src[i] = 0xaced0000u + i;
        dst[i] = 0xbeef0000u + i;
        src2[i] = 0xcafe0000u + i;
        dst2[i] = 0xdead0000u + i;
    }
    /* Keep address selection at runtime across stale-cache variants. */
    static volatile unsigned selection = 0x44435000u | PATH;
    unsigned path = selection & 3;
    task[0] = 128;
    task[1] = path & 1 ? VS + SPLIT*64 : (uintptr_t)src;
    task[2] = 0;
    task[3] = path & 2 ? VD + SPLIT*32 : (uintptr_t)dst;
    SYNC();
    __asm__ volatile("cli" ::: "memory");
    if (PATH || STALE) {
        h[1] = 707;
        SYNC();
        h[0] = 0x11;
        SYNC();
        p[0] = 0x1900 | (ATTR << 13);
        p[1] = 0x1940 | (ATTR << 13);
        p[2] = 0x1b00 | (ATTR << 13);
        p[3] = 0x1b40 | (ATTR << 13);
        SYNC();
        h[0] = MODE;
        SYNC();
        if (STALE) {
            volatile uint32_t *s = (volatile uint32_t *)VS;
            volatile uint32_t *t = (volatile uint32_t *)VD;
            out[10] = s[0];
            t[0] = 0x98765432;
            SYNC();
            out[15] = dst[0];
            dst[0] = 0xbeef0000;
            SYNC();
            h[0] = 0;
            SYNC();
            p[0] = p[1];
            p[2] = p[3];
            SYNC();
            h[0] = MODE;
            SYNC();
        }
    }
    d[1] = (uintptr_t)task;
    d[0] = con | 0x103;
    SYNC();
    unsigned n = 0;
    while (!(d[0] & 0xa0) && n < 100000) n++;
    uint32_t status = d[0];
    if (!(status & 0x80)) for (;;) {} /* watchdog; don't reuse an active buffer */
    d[0] = status | 0x40;
    SYNC();
    d[0] = con;
    d[1] = adr;
    SYNC();
    if (PATH || STALE) {
        if (STALE) {
            out[4] = dst[0];
            out[11] = dst2[0];
            out[12] = *(volatile uint32_t *)VS;
            *(volatile uint32_t *)VD = 0x12345678;
            SYNC();
            out[13] = dst[0]; out[14] = dst2[0];
            dst[0] = out[4]; dst2[0] = out[11];
            SYNC();
        }
        h[0] = 0;
        SYNC();
        h[1] = 0;
        SYNC();
    }
    __asm__ volatile("sti" ::: "memory");
    out[2] = status; out[3] = n;
    out[4] = dst[0]; out[5] = dst[31];
    unsigned errors = 0;
    for (int i = -1; i <= 48; i++) {
        errors += src[i] != 0xaced0000u+i;
        errors += src2[i] != 0xcafe0000u+i;
        int j = i - SPLIT*8;
        uint32_t want = 0xbeef0000u+i;
        if (j >= 0 && i < 32)
            want = SPLIT && j >= 16 ? 0xcafe0000u+j-16 : 0xaced0000u+j+SPLIT*16;
        if (STALE && i >= 0 && i < 32) {
            errors += dst[i] != out[4]+i || dst2[i] != out[11]+i;
        } else {
            errors += dst[i] != want;
            errors += dst2[i] != (SPLIT && i >= 0 && i < 8 ? 0xcafe0008u+i : 0xdead0000u+i);
        }
        src[i] = saved[0][i+1]; dst[i] = saved[1][i+1];
        src2[i] = saved[2][i+1]; dst2[i] = saved[3][i+1];
    }
    if (PATH || STALE) {
        for (unsigned j = 0; j < 4; j++) {
            errors += p[j] != ((j < 2 ? 0x1900 : 0x1b00) | ((STALE || (j & 1)) << 6) | (ATTR << 13));
            p[j] = prev[j];
        }
    }
    SYNC();
    for (int i = -1; i <= 48; i++)
        errors += src[i] != saved[0][i+1] || dst[i] != saved[1][i+1] ||
                  src2[i] != saved[2][i+1] || dst2[i] != saved[3][i+1];
    out[6] = errors; out[7] = d[0]; out[8] = d[1];
    out[9] = h[0] | h[1] | *dbg;
    for (unsigned j = 0; j < 4; j++) out[9] |= p[j] != prev[j];
    return STALE ? 16 : 10;
}
