#include "probe.h"

/* Paired CPU0 experiment: change only the range enable mask. Never
 * address the guarded stacks or top of RAM through the test mappings. */
#define REG(a) (*(volatile uint32_t *)(a))
#define SYNC() __asm__ volatile("csync" ::: "memory")
#define CON REG(0x01ee0300)
#define END REG(0x01ee0304)
#define LOCK REG(0x01eee240)
#define DBG REG(0x01eee244)
#define EN REG(0x01eee348)
#define OTHER (REG(0x01eee34c) | REG(0x01eee350))

static void ranges(unsigned mask)
{
    LOCK = 0xe7;
    SYNC();
    EN = mask;
    SYNC();
    LOCK = 0xe7;
    SYNC();
}

PROBE {
    volatile uint32_t *p = (volatile uint32_t *)0x01c51000;
    volatile uint32_t *v = (volatile uint32_t *)(0x01d00000 + 128*1640);
    volatile uint16_t *t = (volatile uint16_t *)(0x01c00000 + 2*1640);
    unsigned en = EN, old = *t, saved = p[11];
    out[0] = en; out[1] = OTHER;
    if (CON || END || DBG || (LOCK & 1) || en != 7 || OTHER) return 2;
    __asm__ volatile("cli" ::: "memory");
    unsigned errors = 0, count = 0;
    for (unsigned pass = 0; pass < 3; pass++) {
        unsigned mask = pass == 1 ? 0 : en;
        unsigned reads = 0, writes = 0;
        ranges(mask);
        out[2+pass*3] = EN;
        if (EN != mask || (LOCK & 1)) { errors++; break; }
        for (unsigned i = 0; i < 64; i++) {
            unsigned entry = 0x1a20 | ((i & 7) << 13);
            unsigned mode = 1 | (((i >> 3) & 3) << 4);
            unsigned marker = 0x51700000 + count;
            p[11] = marker;
            END = 1640;
            SYNC();
            CON = 0x11;
            SYNC();
            *t = entry; /* Active edit refreshes both translation paths. */
            SYNC();
            CON = mode;
            SYNC();
            if (i < 32) reads += v[11] == marker;
            SYNC();
            v[11] = ~marker;
            SYNC();
            writes += p[11] == ~marker;
            reads += v[11] == ~marker;
            SYNC();
            errors += *t != entry || EN != mask || OTHER || CON != mode || DBG;
            CON = 0;
            SYNC();
            END = 0;
            SYNC();
            count++;
        }
        out[3+pass*3] = reads;
        out[4+pass*3] = writes;
    }
    ranges(en);
    *t = old; p[11] = saved;
    SYNC();
    out[11] = count; out[12] = errors; out[13] = DBG;
    out[14] = EN; out[15] = *t != old || p[11] != saved || CON || END || OTHER;
    if (EN != en || (LOCK & 1)) for (;;) {} /* watchdog */
    __asm__ volatile("csync\n\tsti" ::: "memory");
    return 16;
}
