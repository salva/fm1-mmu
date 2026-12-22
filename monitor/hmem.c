#include "probe.h"

PROBE {
    out[0] = *(volatile uint32_t *)0x01ee0300;
    out[1] = *(volatile uint32_t *)0x01ee0304;
    out[2] = *(volatile uint32_t *)0x01eee244;
    return 3;
}
