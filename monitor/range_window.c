#include "probe.h"

/* Three virtual pages alias one scratch frame. Slot 7 only. */
#define R(a) (*(volatile uint32_t *)(a))
#define SYNC() __asm__ volatile("csync" ::: "memory")
#define CON R(0x01ee0300)
#define END R(0x01ee0304)
#define LOCK R(0x01eee240)
#define DBG R(0x01eee244)
#define HI R(0x01eee29c)
#define LO R(0x01eee2dc)
#define EN R(0x01eee348)
#define P 0x01c52000u
#define V 0x01d80000u
#define BEFORE 0x55aa7711u
#define AFTER 0x3377bb22u

PROBE {
    volatile uint32_t *p = (volatile uint32_t *)P;
#ifdef INSPECT
    for (unsigned i = 0; i < 4; i++) out[i] = p[i];
    return 4;
#else
    _Static_assert(KIND <= 2 && TARGET <= 3, "scratch only");
    volatile uint16_t *t = (volatile uint16_t *)(0x01c00000 + 4095*2);
    unsigned en = EN, lo = LO, hi = HI, save[4], entries[3];
    unsigned base = KIND == 0 ? 0x01d00000 : KIND == 1 ? V : P;
    unsigned last = KIND == 0 ? 0x01dfffff : base + 127;
    unsigned addr = TARGET == 3 ? P : V - 128 + TARGET*128;
    if (CON || END || DBG || (LOCK & 1) || en != 7 ||
        ((R(0x01eee34c) | R(0x01eee350)) & 128)) return 0;
    __asm__ volatile("cli" ::: "memory");
    for (unsigned i = 0; i < 4; i++) save[i] = p[i];
    for (unsigned i = 0; i < 3; i++) entries[i] = t[i];
    p[0] = 0xabcd0000 | (KIND << 8) | TARGET;
    p[1] = BEFORE; p[2] = 0; p[3] = 0x1234abcd;
    END = 8191;
    SYNC();
    CON = 0x11;
    SYNC();
    for (unsigned i = 0; i < 3; i++) t[i] = 0x1a40;
    SYNC();
    CON = 1;
    SYNC();
    LOCK = 0xe7;
    LO = base; HI = last; EN = en | 128;
    SYNC();
    LOCK = 0xe7;
    SYNC();
    out[0] = LO; out[1] = HI; out[2] = EN;
    out[3] = R(addr+4);
    if (LO == base && HI == last && EN == (en | 128) && !(LOCK & 1) &&
        out[3] == BEFORE && !DBG) {
        p[2] = 0xfeed0001;
        SYNC();
        R(addr+4) = AFTER;
        SYNC();
    }
    out[4] = p[1]; out[5] = DBG;
    LOCK = 0xe7;
    EN = en; LO = lo; HI = hi;
    SYNC();
    LOCK = 0xe7;
    CON = 0;
    SYNC();
    END = 0;
    SYNC();
    for (unsigned i = 0; i < 3; i++) t[i] = entries[i];
    for (unsigned i = 0; i < 4; i++) p[i] = save[i];
    SYNC();
    out[6] = LO != lo || HI != hi || EN != en || (LOCK & 1) || CON || END;
    for (unsigned i = 0; i < 3; i++) out[6] += t[i] != entries[i];
    for (unsigned i = 0; i < 4; i++) out[6] += p[i] != save[i];
    __asm__ volatile("sti" ::: "memory");
    return 7;
#endif
}
