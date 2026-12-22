#pragma once
#include <stdint.h>

/* probe() returns the number of result words written (0..16). */
#define PROBE __attribute__((section(".entry"), used)) uint32_t probe(uint32_t *out)
