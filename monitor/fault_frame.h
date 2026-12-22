/* SPDX-License-Identifier: MPL-2.0
 * Interrupt frame based on Felucca fm1_isr.S (Leo Kuroshita, Hügelton Instruments).
 * Lab only: CPU1 held, monitor range mask 7, SRAM vector 1. */
#pragma once
#include "probe.h"
#define R(a) (*(volatile uint32_t *)(a))
#define SYNC() __asm__ volatile("csync" ::: "memory")
#define CON R(0x01ee0300)
#define END R(0x01ee0304)
#define LOCK R(0x01eee240)
#define DBG R(0x01eee244)
#define CLEAR R(0x01eee248)
#define EN R(0x01eee348)
#define CONTROL R(0x01eee344)
#define VEC R(0x01c7fe04)

extern void handler(void);
__asm__(".text\n.balign 2\n.globl handler\nhandler:\n"
        "[--sp] = {psr, rets, reti}\n[--sp] = {r15-r0}\n"
        "r0 = sp\ncall resolve\n{r15-r0} = [sp++]\n"
        "{psr, rets, reti} = [sp++]\ncsync\nrti\n");

static void acknowledge(unsigned cause)
{
    LOCK = 0xe7;
    CONTROL |= 1u << 18; /* Clearing DBG_MSG alone loses later deliveries. */
    SYNC();
    CLEAR = cause;
    SYNC();
    LOCK = 0xe7;
    SYNC();
}

static void vector(unsigned value)
{
    LOCK = 0xe7;
    EN = 3;
    SYNC();
    VEC = value;
    SYNC();
    EN = 7;
    SYNC();
    LOCK = 0xe7;
    SYNC();
    if (VEC != value || EN != 7 || LOCK & 1) for (;;) {}
}
