# FM-1 boot register snapshot

[Research index](../README.md) · [MMU reference](../MMU.md) · [Lab guide](../experiments.md)

**Build-only XIP application.** For an SRAM experiment on the installed monitor use [the USB lab](../monitor/README.md) instead.

## Build and inspect

Standalone PI32v2 application for the FM-1 panel. Build from the companion root
on Linux with `sh` and `awk`:

```sh
cd repos/fm1-mmu/diagnostic
sh build.sh          # build/base/app.bin (nine registers; HMEM OFF)
sh build.sh --hmem   # optional, separate build/hmem/app.bin (eleven registers)
```

Defaults: `JIELI_SDK=/home/salva/g/ml/tmp/g1-mm7I4yrQ/sdk`,
`JIELI_TOOLCHAIN=/home/salva/g/ml/tmp/g1-mm7I4yrQ/jieli-linux-toolchains-20260730.1`,
`FM1_BSP=../../h1/base/bsp` (relative to this directory). Override with
absolute paths if needed. The BSP supplies `chip/crt0.S`, headers and
`examples/hwtest/app.ld`; the SDK supplies the WL82 `asm/csfr.h` layout.
Each build checks register offsets, XIP entry and absence of extra initialized
RAM payloads. Inspect `layout.txt` and `app.elf` beside each binary, e.g.:

```sh
tc=${JIELI_TOOLCHAIN:-/home/salva/g/ml/tmp/g1-mm7I4yrQ/jieli-linux-toolchains-20260730.1}
"$tc/common/bin/objdump" -d build/base/app.elf | grep -A20 '^fm1_cstart:'
```

`app.bin` is a raw SPL application mapped at `0x02000120`, **not** an update
package, full flash image or RAM-loadable executable. Build only; no installer,
USB update service or automatic recovery. Hardware operation is unverified.

## Reading the panel

On entry the application takes one sequential snapshot before LCD setup.
No keypress is needed. Record the variant and photograph the full screen;
each white value is eight hexadecimal digits, most significant first.
The screen stays fixed until reset. `HMEM OFF` means skipped, not disabled.

| Label | SDK field | Address |
|---|---|---|
| DBG MSG | DBG_MSG | 0x01EEE244 |
| MMU WID | PRP_MMU_ERR_WID | 0x01EEE378 |
| MMU RID | PRP_MMU_ERR_RID | 0x01EEE37C |
| CACHE CON | CACHE_CON | 0x01EEE008 |
| DC WAY | DCACHE_WAY | 0x01EEE00C |
| IC WAY | ICACHE_WAY | 0x01EEE010 |
| DBG EN | DBG_EN | 0x01EEE340 |
| C0 CON | C0_CON | 0x01EEE000 |
| C1 CON | C1_CON | 0x01EEE004 |
| HMEM CON | HMEM.CON (opt-in) | 0x01EE0300 |
| PAGE END | HMEM.PAGE_END (opt-in) | 0x01EE0304 |

These are post-SPL values, not power-on defaults or a capture of running
stock firmware. Error IDs may be stale or meaningless without a corresponding
fault. Values alone cannot establish CPU address translation, cache behavior
or even that the WL82 map applies to this silicon. An unsupported read,
especially HMEM, could stall or fault before anything appears. There is no
exception handler; a blank display is inconclusive.

The probe only loads the listed registers. It skips IRQ and guard setup
that would clear debug status. Startup disables interrupts and writes RAM;
display and timing require GPIO, SPI1/DMA, TIMER4 and watchdog/P33 writes.
LCD transfer failures retry with the original snapshot. No flash writes,
MMU configuration changes or deliberate fault generation.
