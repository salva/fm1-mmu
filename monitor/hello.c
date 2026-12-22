#include "probe.h"

PROBE {
    out[0] = 0x464d3101;
    out[1] = *(volatile uint32_t *)0x01eee244; /* DBG_MSG */
    out[2] = *(volatile uint32_t *)0x01eee008; /* CACHE_CON */
    return 3;
}
