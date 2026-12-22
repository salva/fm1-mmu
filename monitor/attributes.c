#include "probe.h"

/* Test each upper PTE pattern on the same frame and virtual page.
 * A live table write forces a new lookup before each case. */
#ifndef MODE
#define MODE 1
#endif
#ifndef EMU
#define EMU 0
#endif
#ifndef DEBUG
#define DEBUG 0
#endif
#ifndef CORE
#define CORE 0
#endif
#define REG(a) (*(volatile uint32_t *)(a))
#define SYNC() __asm__ volatile("csync" ::: "memory")
#define DBG REG(0x01eee244)
#define LOCK REG(0x01eee240)
#define EN REG(0x01eee340)
#define CPU REG(0x01eee000)
#define TRAP REG(0x01eef0d0)
_Static_assert(!(CORE & ~0x00fffff0u), "exclude core lifecycle and upper byte");
_Static_assert(!(DEBUG & ~0x280u) && !(EMU & ~0x107u), "additional traps only");
_Static_assert((MODE & ~0x30u) == 1, "enabled HMEM modes");

static void debug_enable(uint32_t value)
{
    unsigned locked = !(LOCK & 1);
    if (locked) LOCK = 0xe7;
    EN = value;
    if (locked) LOCK = 0xe7;
}

PROBE {
    volatile uint32_t *h = (volatile uint32_t *)0x01ee0300;
    volatile uint16_t *pte = (volatile uint16_t *)(0x01c00000 + 2*600);
    volatile uint32_t *a = (volatile uint32_t *)0x01c51000;
    volatile uint32_t *v = (volatile uint32_t *)(0x01d00000 + 128*600);
    if (h[0] || h[1] || DBG || CPU != 0x01000000) return 0;
    uint32_t cpu = CPU, en = EN, trap = TRAP, saved[32];
    uint16_t old = *pte;
    for (unsigned j = 0; j < 32; j++) saved[j] = a[j];
    unsigned reads = 0, stores = 0, changed = 0, bad = 0;
    __asm__ volatile("cli" ::: "memory");
    if (DEBUG) debug_enable(en | DEBUG);
    if (EMU) TRAP = trap | EMU;
    if (CORE) CPU = cpu | CORE;
    SYNC();
    out[0] = CPU; out[1] = EN; out[2] = TRAP;
    h[1] = 600;
    SYNC();
    for (unsigned i = 0; i < 8; i++) {
        unsigned bit = 1u << i, tag = 0x76200000u + i*64;
        uint16_t entry = 0x1a20 | (i << 13);
        for (unsigned j = 0; j < 32; j++) a[j] = tag+j;
        SYNC();
        h[0] = 0x11;
        SYNC();
        *pte = entry;
        SYNC();
        h[0] = MODE;
        SYNC();
        if (h[0] != MODE || *pte != entry) { bad |= bit; break; }
        unsigned wrong = 0;
        for (unsigned j = 0; j < 32; j++) wrong += v[j] != tag+j;
        SYNC();
        if (*pte != entry) changed |= bit;
        if (wrong || DBG) { bad |= bit; break; }
        reads |= bit;
        v[11] = ~tag;
        SYNC();
        if (*pte != entry) changed |= bit;
        if (v[11] == ~tag && a[11] == ~tag) stores |= bit;
        for (unsigned j = 0; j < 32; j++)
            if (a[j] != (j == 11 ? ~tag : tag+j)) bad |= bit;
        if (DBG || bad) break;
    }
    h[0] = 0;
    SYNC();
    h[1] = 0;
    if (CORE) CPU = cpu;
    if (EMU) TRAP = trap;
    if (DEBUG) debug_enable(en);
    SYNC();
    *pte = old;
    for (unsigned j = 0; j < 32; j++) a[j] = saved[j];
    SYNC();
    unsigned errors = *pte != old || CPU != cpu || TRAP != trap || EN != en;
    for (unsigned j = 0; j < 32; j++) errors += a[j] != saved[j];
    out[3] = reads; out[4] = stores; out[5] = changed; out[6] = bad;
    out[7] = errors; out[8] = DBG; out[9] = h[0] | h[1];
    __asm__ volatile("sti" ::: "memory");
    return 10;
}
