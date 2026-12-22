/* Four virtual pages, one frame. Backing storage is private probe SRAM. */
#include "fault_frame.h"
#define LO R(0x01eee2dc)
#define HI R(0x01eee29c)
#define BASE 0x01d34000u
#define TABLE ((volatile uint16_t *)(0x01c00000 + 2*1664))
#define FRAME ((volatile unsigned *)0x01c52000)
extern unsigned load(unsigned);
extern void store(unsigned, unsigned);
extern char rd[], rd_end[], wr[], wr_end[];

/* Preserve the effective address in r0 until delayed fault delivery. */
__asm__(".text\n.balign 2\n.globl load\nload:\ncsync\n"
        ".globl rd\nrd:\nr2 = [r0]\ncsync\n.rept 128\nnop\n.endr\n"
        ".globl rd_end\nrd_end:\nr0 = r2\nrts\n"
        ".globl store\nstore:\ncsync\n.globl wr\nwr:\n[r0] = r1\n"
        "csync\n.rept 128\nnop\n.endr\n.globl wr_end\nwr_end:\nrts\n");

static volatile unsigned backing[4][32], resident, dirty, loads, stores, marks, saves;

static void watch(unsigned page)
{
    LOCK = 0xe7;
    EN = 7;
    SYNC();
    if (page < 4) {
        LO = BASE + 128*page; HI = BASE + 128*page + 127;
        EN = 0x87;
    }
    SYNC();
    LOCK = 0xe7;
    SYNC();
}

static void evict(void)
{
    if (resident >= 4) return;
    watch(4);
    TABLE[resident] = 0;
    SYNC();
    if (dirty) {
        for (unsigned i = 0; i < 32; i++) backing[resident][i] = FRAME[i];
        saves++;
    }
    resident = 4;
    dirty = 0;
}

void __attribute__((used)) resolve(volatile unsigned *f)
{
    unsigned cause = DBG, page = (f[0]-BASE) >> 7, pc = f[16];
    unsigned reading = pc >= (uintptr_t)rd && pc < (uintptr_t)rd_end;
    unsigned writing = pc >= (uintptr_t)wr && pc < (uintptr_t)wr_end;
    if (page >= 4 || (f[0] & 3)) for (;;) {}
    if (cause == 0x2000 && writing && resident == page && !dirty) {
        /* The monitored store has already committed. Do not retry. */
        if (FRAME[(f[0] & 127)/4] != f[1]) for (;;) {}
        marks++;
        dirty = 1;
        watch(4);
    } else if ((cause == 0x80 && reading) || (cause == 0x200 && writing)) {
        if (resident == page) for (;;) {}
        evict();
        for (unsigned i = 0; i < 32; i++) FRAME[i] = backing[page][i];
        resident = page;
        TABLE[page] = 0x1a40;
        SYNC();
        if (reading) {
            loads++;
            watch(page);
            f[16] = (uintptr_t)rd;
        } else {
            stores++;
            dirty = 1;
            f[16] = (uintptr_t)wr;
        }
    } else for (;;) {}
    acknowledge(cause);
}

PROBE {
    if (CON || END || DBG || (LOCK & 1) || EN != 7 || R(0x01eee004) != 0x01000002 ||
        ((R(0x01eee34c) | R(0x01eee350)) & 128) || (CONTROL & (1u<<21))) return 0;
    unsigned old = VEC, lo = LO, hi = HI, saved[32], entries[4], errors = 0;
    __asm__ volatile("cli" ::: "memory");
    for (unsigned i = 0; i < 32; i++) saved[i] = FRAME[i];
    for (unsigned j = 0; j < 4; j++) {
        entries[j] = TABLE[j];
        for (unsigned i = 0; i < 32; i++) backing[j][i] = 0x1000 + j*32+i;
    }
    resident = 4; dirty = loads = stores = marks = saves = 0;
    vector((uintptr_t)handler);
    END = 1667;
    SYNC();
    CON = 0x11;
    SYNC();
    for (unsigned j = 0; j < 4; j++) TABLE[j] = 0;
    __asm__ volatile("csync\n\tsti" ::: "memory");
    for (unsigned j = 0; j < 4; j++) {
        unsigned va = BASE + 128*j;
        if (!(j & 1)) errors += load(va) != 0x1000 + j*32;
        store(va+4, 0xabc000+j);
        store(va+124, 0xdef000+j);
        errors += load(va+4) != 0xabc000+j;
    }
    for (unsigned j = 0; j < 4; j++)
        for (unsigned i = 0; i < 32; i++) {
            unsigned expected = i == 1 ? 0xabc000+j : i == 31 ? 0xdef000+j : 0x1000+j*32+i;
            errors += load(BASE + 128*j + 4*i) != expected;
        }
    __asm__ volatile("cli" ::: "memory");
    evict();
    CON = 0;
    SYNC();
    END = 0;
    LOCK = 0xe7;
    LO = lo; HI = hi;
    SYNC();
    LOCK = 0xe7;
    SYNC();
    vector(old);
    for (unsigned i = 0; i < 32; i++) FRAME[i] = saved[i];
    for (unsigned j = 0; j < 4; j++) TABLE[j] = entries[j];
    SYNC();
    out[0] = loads; out[1] = stores; out[2] = marks; out[3] = saves;
    out[4] = errors; out[5] = DBG; out[6] = CONTROL;
    out[7] = LO != lo || HI != hi || CON || END;
    for (unsigned i = 0; i < 32; i++) out[7] += FRAME[i] != saved[i];
    for (unsigned j = 0; j < 4; j++) out[7] += TABLE[j] != entries[j];
    __asm__ volatile("csync\n\tsti" ::: "memory");
    return 8;
}
