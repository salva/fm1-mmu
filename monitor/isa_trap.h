/* SPDX-License-Identifier: MPL-2.0
 * Include after defining the assembly stub. CPU0 only, SRAM operands. */
#include "fault_frame.h"
#define EMU_MSG R(0x01eef0d4)
extern void exercise(unsigned, unsigned, unsigned, unsigned);
extern char site[], landing[];
static volatile unsigned hits, saved[9];
static unsigned data[4] __attribute__((aligned(16))) = {0x11223344, 0x55667788, 3, 5};

void __attribute__((used)) resolve(volatile unsigned *f)
{
    unsigned msg = EMU_MSG;
    if (++hits != 1 || DBG || !msg || (msg & ~3u) ||
        f[16] < (uintptr_t)site || f[16] >= (uintptr_t)landing)
        for (;;) {}
    saved[0] = msg;
    saved[1] = f[16] - (uintptr_t)site;
    for (unsigned i = 0; i < 6; i++) saved[2+i] = f[i];
    saved[8] = R(0x01eef06c);
    EMU_MSG = msg;
    SYNC();
    f[16] = (uintptr_t)landing;
}

PROBE {
    if (CON || END || DBG || EMU_MSG || EN != 7 || LOCK & 1 ||
        R(0x01eee004) != 0x01000002) return 0;
    unsigned old = VEC;
    __asm__ volatile ("cli" ::: "memory");
    vector((uintptr_t)handler);
    __asm__ volatile ("csync\n\tsti" ::: "memory");
    exercise(11, 0, (uintptr_t)data, (uintptr_t)(data+1));
    __asm__ volatile ("csync\n\tcli" ::: "memory");
    vector(old);
    out[0] = (uintptr_t)site;
    out[1] = hits;
    for (unsigned i = 0; i < 9; i++) out[2+i] = saved[i];
    out[11] = data[0]; out[12] = data[1];
    out[13] = DBG; out[14] = EMU_MSG; out[15] = VEC != old;
    __asm__ volatile ("csync\n\tsti" ::: "memory");
    return 16;
}
