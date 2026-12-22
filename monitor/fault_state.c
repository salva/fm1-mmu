/* SPDX-License-Identifier: MPL-2.0
 * Capture CPU0 state before the first C call. No instruction retry. */
#include "fault_frame.h"
#ifndef STORE
#define STORE 0
#endif
#ifndef PAGE
#define PAGE 1640
#endif
#ifndef OFFSET
#define OFFSET 4
#endif
#ifndef PAD
#define PAD 0
#endif
#ifndef BARRIER
#define BARRIER 0
#endif
#ifndef VIEW
#define VIEW 0
#endif
#ifndef GAP
#define GAP 0
#endif
#ifndef COUNTERS
#define COUNTERS 0
#endif
#ifdef EMU_ADD
_Static_assert(!(EMU_ADD & 0xbu) && VIEW == 0, "preserve baseline and return state view");
#endif
_Static_assert((COUNTERS & ~7) == 0, "CPU0 counters only");
_Static_assert(PAGE >= 0 && PAGE < 8192 && OFFSET >= 0 && OFFSET <= 124 &&
               !(OFFSET & 3) && VIEW >= 0 && VIEW < 3, "scratch access");
#define STR_(x) #x
#define STR(x) STR_(x)
#define VA (0x01d00000u + PAGE*128 + OFFSET)
#define PTE (*(volatile uint16_t *)(0x01c00000 + 2*PAGE))
#define WORD R(0x01c52000 + OFFSET)
#define EFFECT R(0x01c52100)
#define DSP(off) R(0x01eef000 + (off))
extern void snapshot(void);
extern void exercise(unsigned, unsigned, unsigned, unsigned);
extern char site[], after[], tail[];
static volatile unsigned hits, record[3][16];

/* ETM records branches: read all four slots before calling the C body.
 * The stack above the GPRs is reti, rete, retx, rets, psr. */
__asm__(".text\n.balign 2\n.globl snapshot\nsnapshot:\n"
        "[--sp] = {psr, rets, retx, rete, reti}\n[--sp] = {r15-r0}\n"
        "r0 = 0x01eef1c4\nr1 = [r0]\nr2 = [r0+4]\nr3 = [r0+8]\nr4 = [r0+12]\n"
        "[--sp] = {r4-r1}\nr0 = sp\ncall resolve\nsp += 16\n"
        "{r15-r0} = [sp++]\n{psr, rets, retx, rete, reti} = [sp++]\ncsync\nrti\n"
        ".globl exercise\nexercise:\ncsync\n.rept " STR(PAD) "\nnop\n.endr\n"
        ".globl site\nsite:\n"
#if STORE
        "[r0] = r1\n"
#else
        "r2 = [r0]\n"
#endif
        ".globl after\nafter:\n"
#if BARRIER
        "csync\n"
#endif
        ".rept " STR(GAP) "\nnop\n.endr\n"
        "r0 = r1\n[r3] = r1\nr2 += 1\n"
        ".rept 128\nnop\n.endr\n.globl tail\ntail:\nrts\n");

void __attribute__((used)) resolve(volatile unsigned *trace)
{
    volatile unsigned *f = trace + 4;
    if (++hits != 1 || DBG != (STORE ? 0x200 : 0x80)) for (;;) {}
    record[0][0] = DBG;
    record[0][1] = (uintptr_t)site;
    record[0][2] = (uintptr_t)after;
    for (unsigned i = 0; i < 5; i++) record[0][3+i] = f[16+i];
    record[0][8] = f[0]; record[0][9] = f[2];
    record[0][10] = EFFECT; record[0][11] = WORD;
    for (unsigned i = 0; i < 4; i++) record[0][12+i] = trace[i];
    record[1][0] = DSP(0x50); record[1][1] = DSP(0x5c);
    record[1][2] = DSP(0x60); record[1][3] = DSP(0x64);
    record[1][4] = DSP(0x68); record[1][5] = DSP(0x7c);
    record[1][6] = DSP(0xd4); record[1][7] = DSP(0x1c0);
    for (unsigned i = 0; i < 5; i++) record[1][8+i] = DSP(0x1d4 + 4*i);
    record[1][13] = CONTROL; record[1][14] = f[1]; record[1][15] = f[3];
    for (unsigned i = 0; i < 8; i++) record[2][i] = R(0x01eee360 + 4*i);
    for (unsigned i = 0; i < 4; i++) record[2][8+i] = DSP(0x40 + 4*i);
    record[2][12] = R(0x41c14); record[2][13] = R(0x40444);
    record[2][14] = (uintptr_t)exercise; record[2][15] = (uintptr_t)tail;
#ifdef EMU_ADD
    record[0][14] = DSP(0xd0);
    record[0][15] = DSP(0xd4);
    if (DSP(0xd4)) DSP(0xd4) = DSP(0xd4);
#endif
    acknowledge(DBG);
}

PROBE {
    if (CON || END || DBG || (LOCK & 1) || EN != 7 || R(0x01eee004) != 0x01000002) return 0;
    unsigned old = VEC, saved = WORD, effect = EFFECT, entry = PTE, control = CONTROL;
    if (control) return 0;
    __asm__ volatile("cli" ::: "memory");
    hits = 0;
    vector((uintptr_t)snapshot);
    LOCK = 0xe7;
    CONTROL = COUNTERS;
    SYNC();
    LOCK = 0xe7;
    SYNC();
    unsigned active = CONTROL;
#ifdef EMU_ADD
    unsigned emu = DSP(0xd0);
    if (emu != 0xb || DSP(0xd4)) for (;;) {}
    DSP(0xd0) = emu | EMU_ADD;
    SYNC();
    unsigned readback = DSP(0xd0);
#endif
    WORD = 0x12345678; EFFECT = 0x11111111;
    END = PAGE;
    SYNC();
    CON = 0x11;
    SYNC();
    PTE = 0x0a40;
    __asm__ volatile("csync\n\tsti" ::: "memory");
    exercise(VA, 0x76543210, 0x23456789, 0x01c52100);
    __asm__ volatile("csync\n\tcli" ::: "memory");
#ifdef EMU_ADD
    DSP(0xd0) = emu;
    SYNC();
    if (DSP(0xd0) != emu || DSP(0xd4)) for (;;) {}
    record[0][12] = emu;
    record[0][13] = readback;
#endif
    unsigned ok = hits == 1 && !DBG && EFFECT == 0x76543210 && WORD == 0x12345678;
    CON = 0;
    SYNC();
    END = 0;
    SYNC();
    PTE = entry; WORD = saved; EFFECT = effect;
    LOCK = 0xe7;
    CONTROL = control;
    SYNC();
    LOCK = 0xe7;
    SYNC();
    vector(old);
    if (DBG || (CONTROL & (1u<<21))) for (;;) {}
    ok &= !CON && !END && PTE == entry && WORD == saved && EFFECT == effect &&
          CONTROL == control && active == COUNTERS;
    for (unsigned i = 0; i < 16; i++) out[i] = record[VIEW][i];
    __asm__ volatile("csync\n\tsti" ::: "memory");
    return ok ? 16 : 0;
}
