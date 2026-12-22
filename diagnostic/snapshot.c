/* SPDX-License-Identifier: MPL-2.0 */
#include <stdint.h>
#include <stddef.h>
#include "fm1_sys.h"
#include "fm1_lcd.h"
#include "csfr.h"

#define CHECK(reg, addr) _Static_assert(corex2_sfr_base + offsetof(JL_TypeDef_corex2, reg) == addr, #reg)
CHECK(DBG_MSG,         0x01eee244);
CHECK(DBG_EN,          0x01eee340);
CHECK(C0_CON,          0x01eee000);
CHECK(C1_CON,          0x01eee004);
CHECK(PRP_MMU_ERR_WID, 0x01eee378);
CHECK(PRP_MMU_ERR_RID, 0x01eee37c);
CHECK(CACHE_CON,       0x01eee008);
CHECK(DCACHE_WAY,      0x01eee00c);
CHECK(ICACHE_WAY,      0x01eee010);
#if READ_HMEM
/* csfr.h undefines this helper before JL_HMEM_BASE is expanded. */
#define map_adr(group, word) (((group) * 64u + (word)) * 4u)
_Static_assert(JL_HMEM_BASE + offsetof(JL_HMEM_TypeDef, CON) == 0x01ee0300, "CON");
_Static_assert(JL_HMEM_BASE + offsetof(JL_HMEM_TypeDef, PAGE_END) == 0x01ee0304, "PAGE_END");
#endif

/* Five columns per glyph, low bit at top. Only digits and letters used below. */
static const uint8_t font[][5] = {
    ['0'] = {62,81,73,69,62}, ['1'] = {0,66,127,64,0},
    ['2'] = {98,81,73,73,70}, ['3'] = {34,65,73,73,54},
    ['4'] = {24,20,18,127,16}, ['5'] = {39,69,69,69,57},
    ['6'] = {62,73,73,73,50}, ['7'] = {1,113,9,5,3},
    ['8'] = {54,73,73,73,54}, ['9'] = {38,73,73,73,62},
    ['A'] = {126,9,9,9,126}, ['B'] = {127,73,73,73,54},
    ['C'] = {62,65,65,65,34}, ['D'] = {127,65,65,65,62},
    ['E'] = {127,73,73,73,65}, ['F'] = {127,9,9,9,1},
    ['G'] = {62,65,73,73,58}, ['H'] = {127,8,8,8,127},
    ['I'] = {0,65,127,65,0}, ['M'] = {127,2,12,2,127},
    ['N'] = {127,4,8,16,127}, ['O'] = {62,65,65,65,62},
    ['P'] = {127,9,9,9,6}, ['R'] = {127,9,25,41,70},
    ['S'] = {38,73,73,73,50}, ['U'] = {63,64,64,64,63},
    ['W'] = {127,32,24,32,127}, ['Y'] = {3,4,120,4,3},
};

static int text(unsigned x, unsigned y, const char *s, uint16_t color)
{
    uint16_t pixels[14 * 10];
    for (; *s; ++s, x += 12) {
        const uint8_t *glyph = font[(unsigned char)*s];
        for (unsigned r = 0; r < 14; ++r)
            for (unsigned c = 0; c < 10; ++c)
                pixels[r * 10 + c] = glyph[c / 2] & (1u << (r / 2)) ? color : 0;
        if (fm1_lcd_blit(x, y, 10, 14, pixels, 140)) return -1;
    }
    return 0;
}

static int row(unsigned index, const char *label, uint32_t value)
{
    char hex[9];
    for (unsigned i = 0; i < 8; ++i)
        hex[i] = "0123456789ABCDEF"[(value >> (28 - i * 4)) & 15];
    hex[8] = 0;
    unsigned y = 8 + index * 21;
    return text(6, y, label, 0x07ff) || text(140, y, hex, 0xffff);
}

extern uint32_t _bss_start[], _bss_end[];

void fm1_cstart(void)
{
    /* No IRQ/guard initialization: those paths clear DBG_MSG. */
    const volatile JL_TypeDef_corex2 *regs = corex2(0);
    uint32_t dbg = regs->DBG_MSG;
    uint32_t wid = regs->PRP_MMU_ERR_WID;
    uint32_t rid = regs->PRP_MMU_ERR_RID;
    uint32_t cache = regs->CACHE_CON;
    uint32_t dw = regs->DCACHE_WAY;
    uint32_t iw = regs->ICACHE_WAY;
    uint32_t en = regs->DBG_EN;
    uint32_t c0 = regs->C0_CON;
    uint32_t c1 = regs->C1_CON;
#if READ_HMEM
    const volatile JL_HMEM_TypeDef *hm = JL_HMEM;
    uint32_t con = hm->CON;
    uint32_t end = hm->PAGE_END;
#endif
    for (uint32_t *p = _bss_start; p < _bss_end; ++p) *p = 0;
    fm1_time_init();
    fm1_wdt_arm(0x0d);
    while (fm1_lcd_init() || fm1_lcd_fill_rect(0, 0, 240, 240, 0) ||
           row(0, "DBG MSG", dbg) || row(1, "MMU WID", wid) ||
           row(2, "MMU RID", rid) || row(3, "CACHE CON", cache) ||
            row(4, "DC WAY", dw) || row(5, "IC WAY", iw) ||
            row(6, "DBG EN", en) || row(7, "C0 CON", c0) ||
            row(8, "C1 CON", c1) ||
#if READ_HMEM
            row(9, "HMEM CON", con) || row(10, "PAGE END", end)
#else
            text(6, 197, "HMEM OFF", 0xffe0)
#endif
    ) fm1_wdt_feed();
    for (;;) {
        fm1_delay_ms(250);
        fm1_wdt_feed();
    }
}
