#include "probe.h"

/* Deliberately withhold the normal main-loop feed. TIMER4 runs at 24 MHz.
 * If the watchdog doesn't reset within 12 seconds, return normally. */
PROBE {
    volatile const uint32_t *const ticks = (volatile const uint32_t *)0x10804;
    uint32_t start = *ticks;
    while ((uint32_t)(*ticks - start) < 288000000u) {}
    out[0] = *ticks - start;
    return 1;
}
