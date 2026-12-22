/* SPDX-License-Identifier: MPL-2.0
 * CPU1 startup adapted from Felucca BSP chip/fm1_cpu1.h (Hügelton
 * Instruments, Kerem Kilic and contributors). Volatile SRAM only. */
#include "probe.h"
#include "fm1_cpu1_stop.h"

#ifndef MODE
#define MODE 1
#endif
#ifndef JOB
#define JOB 0
#endif
_Static_assert((MODE & ~0x30u) == 1 && JOB <= 5, "test settings");
#define REG(a) (*(volatile uint32_t *)(a))
#define SYNC() __asm__ volatile("csync" ::: "memory")
#define C1 REG(0x01eee004)
#define DIV REG(0x10008)
#define ENTRY REG(0x01c7fff8)
#define LOCK REG(0x01eee240)
#define DBG REG(0x01eee244)
#define TOP REG(0x01eee348)
#define CON REG(0x01ee0300)
#define END REG(0x01ee0304)
#define PTE (*(volatile uint16_t *)(0x01c00000 + 712*2))
#define A REG(0x01c48000)
#define B REG(0x01c58000)
#define V REG(0x01d00000 + 712*128)
extern void fm1_cpu1_entry(void);
static volatile unsigned ready, request, done, result;

#if JOB == 5
#define CPU1_RESIDENCY
#include "residency.c"
static volatile uint32_t masks[12];

static void measure_worker(void)
{
    static const unsigned strides[] = {1, 2, 8, 32, 64, 1};
    uint32_t words[8];
    for (unsigned i = 0; i < 6; i++) {
        if (measure_residency(words, strides[i], i == 5, 1) != 8 ||
            words[4] != 18 || words[5] || words[6] || words[7]) return;
        /* Low half: load selects B. High half: store selects B. */
        masks[2*i] = words[0] | (words[1] << 16);
        masks[2*i+1] = words[2] | (words[3] << 16);
        result = i+1;
    }
}
#endif

void __attribute__((noreturn, used)) fm1_cpu1_main(void)
{
    ready = FM1_FLASH_CORE() + 1;
    SYNC();
    for (;;) {
        unsigned cmd = request;
        if (cmd == done) continue;
        SYNC();
#if JOB == 5
        measure_worker();
#else
        if (cmd == 3) {
            PTE = 0x1b00;
            SYNC();
            result = PTE;
        } else {
            result = V;
            SYNC();
            V = 0xc100 + cmd;
        }
#endif
        SYNC();
        done = cmd;
        SYNC();
    }
}

static int wait_for(volatile unsigned *word, unsigned value)
{
    unsigned start = REG(0x10804);
    while (*word != value) {
        if (REG(0x10804) - start >= 480000u) return 0;
        SYNC();
    }
    SYNC();
    return 1;
}

static int send(unsigned cmd)
{
    SYNC();
    request = cmd;
    SYNC();
    return wait_for(&done, cmd);
}

PROBE {
    if (CON || END || DBG || C1 != 0x01000002 || (LOCK & 1)) return 0;
    volatile uint32_t *pc = (volatile uint32_t *)0x01eee380;
    volatile uint32_t *irq = (volatile uint32_t *)0x01eef300;
    unsigned saved[32], bounds[4], div = DIV, top = TOP, entry = ENTRY;
    unsigned a = A, b = B, old = PTE;
    ready = request = done = result = 0;
    __asm__ volatile("cli" ::: "memory");
    for (unsigned i = 0; i < 32; i++) { saved[i] = irq[i]; irq[i] = 0; }
    LOCK = 0xe7;
    for (unsigned i = 0; i < 4; i++) bounds[i] = pc[i];
    /* ROM startup before CPU1 enters the probe's normal RAM code range. */
    pc[1] = 0; pc[0] = 0xffffffff;
    TOP = top & ~4u;
    LOCK = 0xe7;
    ENTRY = (uintptr_t)fm1_cpu1_entry;
    DIV = div | 8;
    SYNC();
    C1 |= 8;
    C1 &= ~2u;
    int running = wait_for(&ready, 2);
    if (!running) fm1_cpu1_stop();
    DIV = div;
    ENTRY = entry;
    SYNC();
    LOCK = 0xe7;
    pc[0] = bounds[0]; pc[1] = bounds[1];
    TOP = top;
    LOCK = 0xe7;
    SYNC();
    out[0] = ready; out[1] = C1;
    if (!running || DBG || JOB == 0) goto finish;
#if JOB == 5
    if (!send(5)) goto finish;
#else
    A = 0xaa; B = 0xbb;
    END = 712;
    SYNC();
    CON = 0x11;
    SYNC();
    PTE = 0x1900;
    SYNC();
    CON = MODE;
    SYNC();
    if (JOB == 1 || JOB == 4) {
        if (!send(1)) goto finish;
        out[2] = result;
    } else {
        out[2] = V;
        V = 0xc001;
    }
    SYNC();
    out[3] = A;
    A = 0xaa01; B = 0xbb01;
    SYNC();
    if (JOB == 3) {
        if (!send(3)) goto finish;
        out[4] = result;
    } else {
        CON = JOB == 4 ? 0x11 : 0;
        SYNC();
        PTE = 0x1b00;
        SYNC();
        CON = MODE;
        SYNC();
    }
    if (!send(2)) goto finish;
    out[5] = result; out[6] = A; out[7] = B;
    out[8] = V;
    V = 0xc002;
    SYNC();
    out[9] = A; out[10] = B;
#endif
finish:
    out[11] = done; out[12] = DBG;
    if (running) fm1_cpu1_stop();
    CON = 0;
    SYNC();
    END = 0;
    SYNC();
    PTE = old; A = a; B = b;
    unsigned errors = 0;
    for (unsigned i = 0; i < 32; i++) { irq[i] = saved[i]; errors += irq[i] != saved[i]; }
    for (unsigned i = 0; i < 4; i++) errors += pc[i] != bounds[i];
    SYNC();
    out[13] = C1; out[14] = DBG;
    out[15] = errors + (ENTRY != entry || TOP != top || DIV != div || (LOCK & 1) ||
                        PTE != old || A != a || B != b || CON || END);
    /* A CPU1 exception can enter the monitor's fatal handler and change
     * shared debug state. Let the watchdog reboot before serving more jobs. */
    if (out[12] || out[14] || out[15] || REG(0x01eee340) != 0x003f0030)
        for (;;) {}
#if JOB == 5
    for (unsigned i = 0; i < 12; i++) out[1+i] = masks[i];
    out[14] = done;
    out[15] = result;
#endif
    __asm__ volatile("csync\n\tsti" ::: "memory");
    return 16;
}
