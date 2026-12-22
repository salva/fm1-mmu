#include "probe.h"
/* BSP fm1_guard.h also brings in monitor-only exception vectors. */
#define FM1_X2(off) (*(volatile uint32_t *)(0x01eee000u + (off)))
#define FM1_PC_LIMIT1_H FM1_X2(0x388)
static void pc_high(uint32_t value)
{
    unsigned locked = !(FM1_X2(0x240) & 1);
    if (locked) FM1_X2(0x240) = 0xe7;
    FM1_PC_LIMIT1_H = value;
    if (locked) FM1_X2(0x240) = 0xe7;
}

/* Call the same position-independent leaf directly and through HMEM. */
#ifndef ATTR
#define ATTR 0
#endif
#ifndef PAD
#define PAD 0
#endif
_Static_assert(PAD == 0 || PAD == 1, "optional neighbor aliases");
_Static_assert(ATTR >= 0 && ATTR < 8, "three attribute bits");
enum { PAGE = 800 + 4*ATTR, VA = 0x01d00000 + 128*PAGE };
#define SYNC() __asm__ volatile("csync" ::: "memory")
typedef uint32_t (*leaf_fn)(uint32_t);
static __attribute__((noinline, aligned(128))) uint32_t leaf(uint32_t x)
{
    return x + 37 + ATTR;
}

PROBE {
    volatile uint32_t *const h = (volatile uint32_t *)0x01ee0300;
    volatile uint16_t *const p = (volatile uint16_t *)(0x01c00000 + 2*PAGE);
    uintptr_t addr = (uintptr_t)leaf;
    uint32_t hi = FM1_PC_LIMIT1_H;
    if (h[0] || h[1] || FM1_X2(0x244) || addr < 0x01c20000 ||
        (addr & 127) || addr + 3 > hi || hi >= 0x01c40000) return 0;
    leaf_fn volatile call = leaf;
    out[0] = call(100);
    call = (leaf_fn)VA;
    uint16_t old[3];
    for (int i = -PAD; i <= PAD; i++) {
        old[i+1] = p[i];
        p[i] = 0x1000 | (ATTR << 13) | ((addr - 0x01c00000) >> 7);
    }
    SYNC();
    __asm__ volatile("cli" ::: "memory");
    h[1] = PAGE + PAD;
    SYNC();
    h[0] = 1;
    SYNC();
    out[1] = *(volatile uint32_t *)VA;
    out[2] = *(volatile uint32_t *)addr;
    out[3] = 0;
    if (out[1] == out[2] && out[0] == 137 + ATTR) {
        /* Extend the monitor's RAM PC range only for the test call. */
        pc_high(VA + 127 + PAD*128);
        SYNC();
        if (FM1_PC_LIMIT1_H == VA + 127 + PAD*128) out[3] = call(200);
        pc_high(hi);
    }
    SYNC();
    h[0] = 0;
    SYNC();
    h[1] = 0;
    SYNC();
    out[4] = *p;
    for (int i = -PAD; i <= PAD; i++) p[i] = old[i+1];
    __asm__ volatile("csync\n\tsti" ::: "memory");
    out[5] = FM1_PC_LIMIT1_H != hi;
    for (int i = -PAD; i <= PAD; i++) out[5] += p[i] != old[i+1];
    out[6] = h[0] | h[1] | FM1_X2(0x244);
    return 7;
}
