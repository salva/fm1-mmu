/* SPDX-License-Identifier: MPL-2.0
 * FM-1 lab monitor. Startup and OTA integration adapted from Felucca hwtest
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments.
 */
#include <stdint.h>
#define FELUCCA_CDC 1
#define FELUCCA_OTA 1
#define FELUCCA_USB_PRODUCT "MMU Lab FM-1"
#define FELUCCA_USB_MANUFACTURER "G1"
#define FELUCCA_ID "FM-1_472000100"
#define FM1_FLASH_WRITE_REGIONS(X) X(0xe0000u, 0xe5000u)
#define RING_PUBLISH() __asm__ volatile("" ::: "memory")
#include "fm1_time.h"
#include "fm1_sys.h"
#include "fm1_irq.h"
#include "fm1_guard.h"
#include "fm1_timer.h"
#include "fm1_input.h"
#include "fm1_lcd.h"
#include "fm1_flash.h"
#include "libc.c"
#include "usb.c"
#include "ota.c"
#include "hello.h"

extern uint32_t _data_start[], _data_end[], _data_load[], _bss_start[], _bss_end[], _rt_load[];
extern void isr_timer5(void);
static volatile uint32_t ms;
static volatile struct { uint32_t magic, pending, failed; } guard __attribute__((section(".noinit")));
static uint32_t boot_debug, chip;
static uint8_t *const slot = (uint8_t *)0x01c20000;
enum { CAP = 128*1024, BLUE = 0x001f, GREEN = 0x07e0, RED = 0xf800, YELLOW = 0xffe0 };

void fm1_alnk0_irq(void) {}
void fm1_timer5_irq(void)
{
    static uint32_t sub;
    fm1_timer5_ack();
    fm1_input_tick();
    if (++sub % 5 == 0) usb_poll();
    if (sub == 10) { sub = 0; ms++; }
}

static void bar(uint32_t color) { fm1_lcd_fill_rect(0, 100, 240, 40, color); }
static void fm1_fault(const fm1_crash_t *c) { (void)c; fm1_reboot(); }
static uint32_t ota_now_ms(void) { return ms; }
static void ota_idle(void) { fm1_wdt_feed(); }
static int ota_erase(uint32_t off)
{
    uint32_t took;
    if ((off & 4095) || !FL_WRITE_OK(off, 4096)) return -8;
    return fl_erase4k(off, &took);
}
static int ota_prog(uint32_t off, const void *p, uint32_t n) { return fl_write(off, p, n); }
static int ota_fread(uint32_t off, void *p, uint32_t n) { return fl_read(off, p, n); }
static void ota_show(uint32_t step, int32_t code) { bar(step < 9 ? YELLOW : code == 1 ? GREEN : RED); }
static void ota_commit(const uint8_t *parm)
{
    guard.pending = guard.failed = 0;
    usb_detach();
    fm1_delay_ms(30);
    fm1_enter_update(parm);
}

static void reply(const char *s, const uint32_t *words, uint32_t n)
{
    uint32_t w = co_w;
    if (!cdc.dtr || w - co_r > CO_N - 192) return;
    while (*s) cdc_out[w++ % CO_N] = *s++;
    for (uint32_t i = 0; i < n; i++) {
        cdc_out[w++ % CO_N] = ' ';
        for (int j = 28; j >= 0; j -= 4)
            cdc_out[w++ % CO_N] = "0123456789abcdef"[(words[i] >> j) & 15];
    }
    cdc_out[w++ % CO_N] = '\n';
    RING_PUBLISH();
    co_w = w;
}

static uint32_t crc(uint32_t c, const uint8_t *data, uint32_t n)
{
    while (n--) {
        c ^= *data++;
        for (int j = 0; j < 8; j++) c = (c >> 1) ^ (0xedb88320u & -(c & 1u));
    }
    return c;
}

static uint32_t size, expected, received, last;
static void cancel(void) { size = received = 0; }
static void reject(const char *why) { cancel(); reply(why, 0, 0); }
static int hex(const char *p, unsigned n, uint32_t *v)
{
    *v = 0;
    while (n--) {
        char c = *p++;
        if (c >= '0' && c <= '9') *v = *v * 16 + c - '0';
        else if (c >= 'a' && c <= 'f') *v = *v * 16 + c - 'a' + 10;
        else return 0;
    }
    return 1;
}

static void run(void)
{
    uint32_t n = size, results[16] = {0};
    cancel(); /* No saved request to replay on a fault, disconnect or reboot. */
    if (~crc(~0u, slot, n) != expected) { reject("CRC"); return; }
    if ((n != sizeof hello || memcmp(slot, hello, n)) && !fm1_in.notes) {
        reject("HOLD_NOTE");
        return;
    }
    bar(YELLOW);
    memset(slot + n, 0, CAP - n);
    fm1_guard_pc_extend((uint32_t)slot + n);
    fm1_wdt_feed();
    __asm__ volatile("csync" ::: "memory");
    uint32_t count = ((uint32_t (*)(uint32_t *))slot)(results);
    fm1_guard_pc_extend((uint32_t)_rt_end);
    if (count > 16) { bar(RED); reject("COUNT"); return; }
    bar(GREEN);
    reply("RESULT", results, count);
}

static void command(const char *p, unsigned len)
{
    uint32_t off, v;
    if (len == 1 && *p == '?') {
        cancel();
        uint32_t info[] = {chip, boot_debug, FM1_DBG_MSG, FM1_DBG_EN, FM1_X2(0), FM1_X2(4),
                           FM1_X2(8), fm1_in.notes, guard.pending};
        reply("LAB1", info, 9);
    } else if (len == 1 && *p == 'C') {
        uint32_t info[] = {fm1_crash.magic, fm1_crash.count, fm1_crash.pc, fm1_crash.dbg,
                           fm1_crash.emu, fm1_crash.psr, fm1_crash.icfg, fm1_crash.sp};
        reply("CRASH", info, 8);
    } else if (len == 1 && *p == 'H' && !size) {
        uint8_t block[256];
        uint32_t c = ~0u;
        for (off = 0; off < 0x4000; off += sizeof block) {
            if (fl_read(off, block, sizeof block)) { reject("READ"); return; }
            c = crc(c, block, sizeof block);
            fm1_wdt_feed();
        }
        c = ~c;
        reply("HEAD", &c, 1);
    } else if (len == 17 && *p == 'B' && !guard.pending) {
        cancel();
        if (!hex(p+1, 8, &v) || v < 4 || v > CAP || (v & 3) || !hex(p+9, 8, &expected)) {
            reject("SIZE"); return;
        }
        size = v;
        bar(BLUE);
        reply("READY", 0, 0);
    } else if (*p == 'D' && size && len >= 11 && len <= 137 && (len & 1) &&
               hex(p+1, 8, &off) && off == received && (len-9)/2 <= size-received) {
        for (unsigned i = 9; i < len; i += 2) {
            if (!hex(p+i, 2, &v)) { reject("HEX"); return; }
            slot[received++] = v;
        }
        if (received == size) run();
        else reply("ACK", &received, 1);
    } else reject("INVALID");
}

static void console(void)
{
    static char line[137];
    static unsigned used;
    if (!cdc.dtr || !usb.config || (uint32_t)(ms-last) > 5000) {
        used = 0;
        cancel();
        if (!cdc.dtr || !usb.config) { ci_r = ci_w; return; }
    }
    while (ci_r != ci_w) {
        char c = cdc_in[ci_r % CI_N];
        ci_r++;
        last = ms;
        if (c == '\n') {
            if (used && used <= sizeof line) command(line, used);
            else if (used) reject("LONG");
            used = 0;
        } else if (used < sizeof line) line[used++] = c;
        else used = sizeof line + 1;
    }
}

void fm1_cstart(void)
{
    fm1_time_init();
    fm1_wdt_arm(0x0d);
    if (guard.magic != 0x4c414231 || guard.pending > 1 || guard.failed > 1) {
        guard.magic = 0x4c414231;
        guard.pending = guard.failed = 0;
    }
    if (guard.pending) guard.failed++;
    guard.pending = 1;
    if (guard.failed >= 2) {
        guard.pending = guard.failed = 0;
        fm1_enter_uboot();
    }
    uint32_t initial = FM1_DBG_MSG;
    fm1_irq_init();
    for (uint32_t *d = _bss_start; d < _bss_end; d++) *d = 0;
    for (uint32_t *d = _data_start, *s = _data_load; d < _data_end;) *d++ = *s++;
    for (uint32_t *d = _rt_start, *s = _rt_load; d < _rt_end;) *d++ = *s++;
    boot_debug = initial;
    fm1_guard_enable(FM1_GUARD_STACK | FM1_GUARD_WRITE | FM1_GUARD_BUS | FM1_GUARD_PC);
    chip = fl_jedec();
    int known = chip == 0x856014 || chip == 0xb36014;
    if (known) ota_boot_cleanup();
    fm1_lcd_init();
    fm1_lcd_fill_rect(0, 0, 240, 240, 0);
    bar(known ? 0x07ff : RED);
    fm1_input_init();
    fm1_adc_init();
    usb_start();
    fm1_timer5_start(isr_timer5, 4);
    fm1_guard_lock_top();
    fm1_irq_enable_all();
    fm1_lcd_backlight(1);
    for (;;) {
        fm1_wdt_feed();
        usb_retry(ms);
        if (guard.pending && ms > 2000) guard.failed = guard.pending = 0;
        if (usb.uboot_req) { usb_detach(); fm1_enter_uboot(); }
        ota_service();
        if (usb.ota_req) {
            usb.ota_req = 0;
            cancel();
            if (known) ota_session();
        }
        console();
    }
}
