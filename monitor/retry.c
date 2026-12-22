/* SPDX-License-Identifier: MPL-2.0
 * Interrupt frame based on Felucca fm1_isr.S (Leo Kuroshita, Hügelton Instruments).
 * One isolated instruction, with the address deliberately kept in r0. */
#include "fault_frame.h"
#ifndef STORE
#define STORE 0
#endif
#ifndef RETRY
#define RETRY 0
#endif
#define PTE (*(volatile uint16_t *)(0x01c00000 + 2*1640))
#define PHYS R(0x01c52004)
#define VA (0x01d00000 + 1640*128 + 4)
extern unsigned access_word(unsigned, unsigned);
extern char site[], following[], finish[];
static volatile unsigned hits, status, pc, addr, data, dest, seen, cleared;

__asm__(".text\n.balign 2\n"
        ".globl access_word\naccess_word:\nr2 = r1\ncsync\n"
        ".globl site\nsite:\n"
#if STORE
        "[r0] = r1\n"
#else
        "r2 = [r0]\n"
#endif
        ".globl following\nfollowing:\ncsync\n.rept 256\nnop\n.endr\n"
        ".globl finish\nfinish:\nr0 = r2\nrts\n");

void __attribute__((used)) resolve(volatile unsigned *f)
{
    if (++hits != 1 || DBG != (STORE ? 0x200 : 0x80)) for (;;) {}
    status = DBG; pc = f[16]; addr = f[0]; data = f[1]; dest = f[2];
    seen = PHYS;
    PTE = 0x1a40;
    SYNC();
    acknowledge(status);
    cleared = DBG;
    if (cleared || addr != VA || pc < (uintptr_t)site || pc > (uintptr_t)finish)
        for (;;) {}
    if (RETRY) f[16] = (uintptr_t)site;
}

PROBE {
    if (CON || END || DBG || (LOCK & 1) || EN != 7 || R(0x01eee004) != 0x01000002) return 0;
    unsigned old = VEC, saved = PHYS, entry = PTE;
    __asm__ volatile("cli" ::: "memory");
    hits = status = pc = addr = data = dest = seen = cleared = 0;
    vector((uintptr_t)handler);
    PHYS = 0x12345678;
    END = 1640;
    SYNC();
    CON = 0x11;
    SYNC();
    PTE = 0x0a40;
    __asm__ volatile("csync\n\tsti" ::: "memory");
    unsigned ret = access_word(VA, 0x76543210);
    __asm__ volatile("csync\n\tcli" ::: "memory");
    out[0] = hits; out[1] = status; out[2] = pc; out[3] = (uintptr_t)site;
    out[4] = (uintptr_t)following; out[5] = addr; out[6] = data; out[7] = dest;
    out[8] = seen; out[9] = ret; out[10] = PHYS; out[11] = hits ? R(VA) : 0;
    out[12] = PTE; out[13] = cleared; out[14] = DBG;
    CON = 0;
    SYNC();
    END = 0;
    SYNC();
    PTE = entry; PHYS = saved;
    vector(old);
    out[15] = CON || END || PTE != entry || PHYS != saved || DBG || CONTROL & (1u << 21);
    if (DBG) for (;;) {}
    __asm__ volatile("csync\n\tsti" ::: "memory");
    return 16;
}
