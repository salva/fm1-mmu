/* SRAM-only CPU0 checks for pi32v2-isa's alignment and saturation gaps. */
#include "probe.h"

extern unsigned aligned_load(unsigned), shifted_load(unsigned);
extern void signed_add(unsigned, unsigned, unsigned, unsigned *);
extern void unsigned_add(unsigned, unsigned, unsigned, unsigned *);

/* Each stub starts on a word boundary. The register offset is 16 or 20
 * in the baseline build and 12 or 16 in the separate-register build.
 * The markers are at stub +20, +24, +28. Only the instruction placement
 * changes; neither candidate address overlaps executable instructions. */
#ifdef SEPARATE_REGISTER
#define PREFIX_BYTES 4
#define FETCH "r2 = r0\nnop\nr0 = [npc + r2]\nrts\n.balign 4\n.rept 4\nnop\n.endr\n"
#define MARKERS ".long 0x10203040, 0x50607080, 0x90a0b0c0\n"
#else
#define PREFIX_BYTES 0
#define FETCH "r0 = [npc + r0]\nrts\n.balign 4\n.rept 6\nnop\n.endr\n"
#define MARKERS ".long 0x11223344, 0x55667788, 0x13572468\n"
#endif
#define LOAD(name, pad) \
    ".balign 4\n.globl " #name "\n" #name ":\n" pad \
    FETCH MARKERS
#define ADD(name, mode) \
    ".balign 4\n.globl " #name "\n" #name ":\n" \
    "r1_r0 += r2.h,r2.l *|* 2 (" #mode ")\n" \
    "[r3] = r0\n[r3+4] = r1\nrts\n"
__asm__(".text\n" LOAD(aligned_load, "") LOAD(shifted_load, "nop\n")
        ADD(signed_add, ssat) ADD(unsigned_add, usat));

PROBE {
    out[0] = (uintptr_t)aligned_load + PREFIX_BYTES;
    out[1] = (uintptr_t)shifted_load + PREFIX_BYTES + 2;
    out[2] = aligned_load(16 - PREFIX_BYTES);
    out[3] = shifted_load(16 - PREFIX_BYTES);
    out[4] = aligned_load(20 - PREFIX_BYTES);
    out[5] = shifted_load(20 - PREFIX_BYTES);
    /* low lane +4, high lane -6; then swap the overflow directions. */
    signed_add(0x7ffffffe, 0x80000002, 0xfffd0002, out+6);
    signed_add(0x80000002, 0x7ffffffe, 0x0002fffd, out+8);
    signed_add(100, 100, 0xfffd0002, out+10);
    unsigned_add(0xfffffffe, 100, 0x00030002, out+12);
    unsigned_add(100, 0xfffffffe, 0x00030002, out+14);
    return 16;
}
