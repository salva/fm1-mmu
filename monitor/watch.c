/* Test the WL83 ETM recipe on a single WL82 scratch word. */
#include "fault_frame.h"
#define EMU R(0x01eef0d0)
#define MSG R(0x01eef0d4)
#define ETM R(0x01eef1c0)
#define WP ((volatile unsigned *)0x01eef1d4)
#define P 0x01c52000u
#define V 0x01d33400u
#define PTE (*(volatile uint16_t *)(0x01c00000 + 2*1640))
#ifndef STORE
#define STORE 0
#endif
#ifndef MODE
#define MODE (STORE ? 3 : 2)
#endif
#ifndef OUTSIDE
#define OUTSIDE 0
#endif
#ifndef ACCESS
#define ACCESS 0
#endif
#ifndef OFFSET
#define OFFSET 4
#endif
#ifndef PAD
#define PAD 0
#endif
#ifndef PHYSICAL
#define PHYSICAL 0
#endif
#ifndef MISS
#define MISS 0
#endif
#ifndef EXCLUDE
#define EXCLUDE 0
#endif
#ifndef SEED
#define SEED 0
#endif
#define STR_(x) #x
#define STR(x) STR_(x)
_Static_assert(OFFSET >= 0 && OFFSET <= 124 && !(OFFSET & 3) && ACCESS <= 2 &&
               MODE >= 2 && MODE <= 4, "scratch access");
extern unsigned exercise(unsigned, unsigned);
extern char site[], tail[];
static volatile unsigned hits, cause, emsg, retpc, wp_pc, address;
__asm__(".text\n.balign 2\n.globl exercise\nexercise:\ncsync\n"
        ".rept " STR(PAD) "\nnop\n.endr\n.globl site\nsite:\n"
#if STORE
        "[r0] = r1\n"
#else
        "r1 = [r0]\n"
#endif
        "r0 = r1\ncsync\n.rept 128\nnop\n.endr\n.globl tail\ntail:\nrts\n");

void __attribute__((used)) resolve(volatile unsigned *f)
{
    wp_pc = WP[4]; emsg |= MSG; cause |= DBG; retpc = f[16]; address = f[0];
    ETM &= ~(7u << 9);
    SYNC();
    if (++hits > 2 || (emsg & ~0x100u) || (cause & ~(STORE ? 0x200u : 0x80u)))
        for (;;) {}
    MSG = 0x100;
    SYNC();
    acknowledge(cause);
}

PROBE {
    if (CON || END || DBG || MSG || (LOCK & 1) || EN != 7 || ETM != 1 ||
        R(0x01eee004) != 0x01000002) return 0;
    unsigned vec = VEC, saved = R(P+OFFSET), old = PTE, emu = EMU, wp[5];
    unsigned base = (ACCESS && !PHYSICAL ? V : P) + (MISS ? 128 : 0);
    __asm__ volatile("cli" ::: "memory");
    for (unsigned i = 0; i < 5; i++) wp[i] = WP[i];
    hits = cause = emsg = retpc = wp_pc = address = 0;
    vector((uintptr_t)handler);
    R(P+OFFSET) = 0x12345678;
    END = 1640;
    SYNC();
    CON = 0x11;
    SYNC();
    PTE = ACCESS == 2 ? 0x0a40 : 0x1a40;
    SYNC();
    EMU = emu | 0x100;
    ETM = 1 | (OUTSIDE << 8);
    WP[3] = 0; WP[2] = EXCLUDE ? 0x100 : 0x7fffffff;
    WP[1] = base; WP[0] = base+127;
    if (SEED) WP[4] = (uintptr_t)tail;
    SYNC();
    ETM |= MODE << 9;
    SYNC();
    out[0] = ETM; out[1] = EMU; out[2] = WP[4];
    __asm__ volatile("csync\n\tsti" ::: "memory");
    unsigned value = exercise((ACCESS ? V : P)+OFFSET, 0x23456789);
    __asm__ volatile("csync\n\tcli" ::: "memory");
    ETM = 1;
    SYNC();
    out[3] = (uintptr_t)site; out[4] = hits; out[5] = cause; out[6] = emsg;
    out[7] = retpc; out[8] = wp_pc; out[9] = WP[4]; out[10] = address;
    out[11] = WP[1]; out[12] = WP[0]; out[13] = value; out[14] = R(P+OFFSET);
    EMU = emu;
    for (unsigned i = 0; i < 5; i++) WP[i] = wp[i];
    CON = 0;
    SYNC();
    END = 0;
    SYNC();
    PTE = old; R(P+OFFSET) = saved;
    vector(vec);
    if (DBG || MSG || (CONTROL & (1u<<21))) for (;;) {}
    out[15] = EMU != emu || ETM != 1 || CON || END || PTE != old || R(P+OFFSET) != saved;
    for (unsigned i = 0; i < 5; i++) out[15] |= (WP[i] != wp[i]) << (i+1);
    __asm__ volatile("csync\n\tsti" ::: "memory");
    return 16;
}
