#include "probe.h"

#ifndef DETAILS
#define DETAILS 1
#endif

/* Read every aligned word via HMEM twice. Each page's pair of backing
 * frame numbers uniquely identifies its 13-bit virtual index. */
enum { PAGES = 8192, FRAMES = 512, WORDS = 32, BATCH = 32 };
static uint16_t old_table[PAGES];
static uint32_t old_data[FRAMES * WORDS];

static inline unsigned frame(unsigned pass, unsigned page)
{
    /* Second pass retains bits 9..12, with low five bits for locality. */
    return pass ? ((page >> 9) << 5) | ((page + 17) & 31) : page & 511;
}

#define SYNC() __asm__ volatile("csync" ::: "memory")
PROBE {
    volatile uint32_t *const h = (volatile uint32_t *)0x01ee0300;
    volatile uint32_t *const dbg = (volatile uint32_t *)0x01eee244;
    volatile uint16_t *const table = (volatile uint16_t *)0x01c00000;
    volatile uint32_t *const scratch = (volatile uint32_t *)0x01c40000;
    volatile const uint32_t *const v = (volatile const uint32_t *)0x01d00000;
    if (h[0] || h[1] || *dbg) return 0;
    for (unsigned i = 0; i < PAGES; i++) old_table[i] = table[i];
    for (unsigned i = 0; i < FRAMES * WORDS; i++) {
        old_data[i] = scratch[i];
        scratch[i] = 0x531d0000u + i;
    }
    unsigned read_count = 0, mismatches = 0, first_bad = ~0u, restore_errors = 0;
#if DETAILS
    uint32_t expected = 0, actual = 0, reread = 0, direct = 0, entry = 0, last_bad = ~0u;
#endif
    for (unsigned pass = 0; pass < 2; pass++) {
        for (unsigned i = 0; i < PAGES; i++)
            table[i] = 0x1800u + frame(pass, i);
        SYNC();
        for (unsigned start = 0; start < PAGES; start += BATCH) {
            __asm__ volatile("cli" ::: "memory");
            h[1] = PAGES - 1;
            SYNC();
            h[0] = 1;
            SYNC();
            if (!start) {
                /* Displace translations left by earlier experiments. */
                for (unsigned i = 8; i < 16; i++) (void)v[i * WORDS];
            }
            for (unsigned page = start; page < start + BATCH; page++) {
                unsigned tag = 0x531d0000u + frame(pass, page) * WORDS;
                for (unsigned j = 0; j < WORDS; j++) {
#if DETAILS
                    uint32_t value = v[page * WORDS + j];
                    if (value != tag + j) {
                        if (!mismatches) {
                            first_bad = read_count;
                            expected = tag + j;
                            actual = value;
                            reread = v[page * WORDS + j];
                            direct = scratch[frame(pass, page) * WORDS + j];
                        }
                        last_bad = read_count;
#else
                    if (v[page * WORDS + j] != tag + j) {
                        if (!mismatches) first_bad = read_count;
#endif
                        mismatches++;
                    }
                    read_count++;
                }
            }
            SYNC();
            h[0] = 0;
            SYNC();
            h[1] = 0;
            __asm__ volatile("csync\n\tsti" ::: "memory");
#if DETAILS
            if (mismatches && !entry) entry = table[(first_bad / WORDS) % PAGES];
#endif
            if (h[0] || h[1] || *dbg) goto restore;
        }
    }
restore:
    for (unsigned i = 0; i < PAGES; i++) table[i] = old_table[i];
    for (unsigned i = 0; i < FRAMES * WORDS; i++) scratch[i] = old_data[i];
    SYNC();
    for (unsigned i = 0; i < PAGES; i++) restore_errors += table[i] != old_table[i];
    for (unsigned i = 0; i < FRAMES * WORDS; i++) restore_errors += scratch[i] != old_data[i];
    out[0] = read_count;
    out[1] = mismatches;
    out[2] = first_bad;
    out[3] = restore_errors;
    out[4] = h[0]; out[5] = h[1]; out[6] = *dbg;
#if DETAILS
    out[7] = expected; out[8] = actual; out[9] = reread;
    out[10] = direct; out[11] = entry; out[12] = last_bad;
    return 13;
#else
    return 7;
#endif
}
