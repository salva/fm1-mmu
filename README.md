# FM-1 / AC791N (WL82) memory translation investigation

**[Read the MMU reference](MMU.md)** for the address translation model,
worked examples, register and fault semantics, and the full-window test
discrepancy. This page indexes the research and build tools.

**Confirmed on hardware: CPU0 can read and write internal SRAM through a
programmable virtual window at `0x01D00000`.** See [bench results](bench.md)
for the table format, translation caching, recovery and limitations.

The [one-frame demand pager](MMU.md#a-working-one-frame-pager) demonstrates
CPU0 exception return, explicit retry, dirty notifications and eviction.
Run `python3 verify_pager.py` from `monitor/` with the lab monitor attached.
For [JieLi exception documentation, SDK comparisons and armed ETM
watchpoints](exception-sources.md), see also `monitor/verify_watch.py`.
Run `python3 verify_map.py` in `monitor/` on the instrument running the
[USB lab monitor](monitor/README.md). G1 itself uses the table space.

See also the [Chinese-language sources and public device firmware](chinese-sources.md)
for WL82 projects, USB DMA observations and WL83 heap allocation code.

## From linker reservations to hardware

**Measured on the FM-1:** `HMEM.PAGE_END` retains exactly bits 0–12
with `CON=0` ([37 trials](monitor/README.md#monitor-011--hmem-measurements)).
The header's “page number - 1” interpretation gives a maximum of 8,192
pages. Dividing the larger SDK reservation (16,384 bytes) by this count
gives two bytes per entry if it holds one full table. This independently
supports the related-chip hypothesis; it does not measure bytes per page.

The [related WL83 allocator](related.md#what-the-wl83-allocator-actually-does)
uses a table of 16-bit entries and 128-byte pages. That gives a new
interpretation of WL82's `0x1000 * 2`: **one entry per page**, rather than
two tables for two cores. With those assumptions:

| WL82 linker mode | Reserved | Entries | Virtual coverage |
|---|---:|---:|---:|
| Flash execution (SFC) | 8 KiB | 4,096 | 512 KiB |
| SDRAM execution | 16 KiB | 8,192 | 1 MiB |

The FM-1 tests used both table sizes' address ranges without SDRAM.
The virtual window is separate from the original SRAM pointers.
WL83 has different registers; its initialization sequence does not apply
directly. `CONFIG_MMU_ENABLE` is a **definedness** test in WL82's linker
scripts (even defining it as `0` reserves space), not an initialization API.

## What switches translation on?

The [WL83 initialization code](related.md#what-the-wl83-allocator-actually-does)
suggested testing bit 0. No CPU-specific enable instruction was needed.

| WL82 register | Evidence and interpretation |
|---|---|
| `HMEM.CON` `0x01EE0300` | Bit 0 enables mapping. Bits 4 and 5 permit [active table writes by CPU0 and CPU1 respectively](MMU.md#two-cores-one-table). |
| `HMEM.PAGE_END` `0x01EE0304` | Header: “page number - 1”. No adjacent table base field declared. |
| `C0_CON` / `C1_CON` `0x01EEE000/4` | Bits 1 and 3 participate in holding/releasing a core (`cpu/wl82/debug.c:466–470`, Felucca `chip/fm1_cpu1.h:250–251`). No evidence for translation control. |
| `CACHE_CON` `0x01EEE008` | Cache operations; no identified translation bit. |
| `DBG_EN` `0x01EEE340` | Debug enables. `debug.c:1160–1161` sets bits 4–5 and 16–21 for bus errors, distinct from MMU status. |
| `BANK_CON` / `BANK_NUM` | Declared per core by `asm/csfr.h:277–278`; no established relationship to HMEM. |

`asm/irq.h` uses `ICFG` for interrupt masking. `asm/startup.h:22` defines
`SYSCFG_VALUE 0x30`, but the SDK startup disassembly does not establish
an MMU use for it. `PSR`, `ICFG` and the stack pointers appear in saved
CPU context; their presence does not imply per-task translation. The
`q32DSP_mpu` macro refers to an undeclared type in this header and aliases
the breakpoint area at core offset `0x80`. Treat it as inconclusive.

## Evidence and tools

- [Hardware experiment plan](experiment-plan.md) — initial volatile-launch
  proposal and evidence required before a mapping test.
- [HMEM, cache and controller registers](hmem.md) — addresses, cache-way
  reuse and reproducible inspection of the local SDK.
- [SDK history](history.md) — what earlier public releases expose.
- [Related processors](related.md) — BR and WL83 comparisons and how to
  reproduce the allocator findings from public bitcode.
- [SRAM versus external memory](translation.md) — aliases, published FM-1
  measurements and tests that would distinguish translation from mirroring.
- [Standalone diagnostic](diagnostic/README.md) — raw XIP applications
  showing a post-bootloader snapshot on the LCD. HMEM reads are opt-in.

JieLi's [platform overview](https://doc.zh-jieli.com/SDKWiki/master/Jieli-Tech/fw-AC79_AIoT_SDK/1-overview/1.1-sdk-overview.html)
lists an MMU for the AC791N family. The [devkit](https://doc.zh-jieli.com/AC79/zh-cn/release_v1.2.0/board_description/board_overview/index.html)
uses AC7916; it is not an FM-1 silicon test.

## Reproduce the offline audit

Run here with Python 3, GNU `readelf`, the same AC79 SDK and JieLi tools
as H1, and one or more already-built ELFs. Local workspace example:

```sh
base=/home/salva/g/ml/tmp/g1-mm7I4yrQ
export AC79_SDK="$base/sdk"
export JIELI_TOOLCHAIN="$base/jieli-linux-toolchains-20260730.1"
python3 audit.py ../../../g1/app/build/g1.elf ../../../g1/app/build/loader/loader.elf
sh diagnostic/build.sh
sh diagnostic/build.sh --hmem
```

`audit.py` checks SDK register offsets with the target compiler, derives
the status mask from `cpu/wl82/debug.c`, and intersects allocated ELF
sections with both hypothetical reservations. It does not execute the ELF.
For local SDK `d179b448` and G1 ELF SHA-256 prefix `56ff63efbd8d`:

| ELF section | Overlap with 8 KiB SFC reservation |
|---|---:|
| `.ram_text` | 5,764 bytes |
| `.data` | 368 bytes |
| `.bss` | 2,048 bytes |
| **Total** | **8,180 bytes** |

Only 12 bytes of alignment gaps remain. Writing a table there would corrupt
the application. The loader ELF (`bb5cadceb3cc`) has no allocated-section
overlap; this says nothing about runtime scratch buffers, stacks or the SPL.

## Interpreting a snapshot

`DBG_MSG & 0x3ca` selects peripheral read/write (bits 1/3), CPU1 read/write
(6/8), and CPU0 read/write (7/9). This is a **status mask**, not an enable
value. The SDK prints the peripheral write ID even for a write-limit error
(bit 2), so an ID by itself is not evidence of translation. The SDK's
`debug_init` and Felucca's `fm1_guard.h` clear debug state; a later reading
can lose earlier faults.

The idle monitor reported zero control, page limit and fault status.
The [A → B → A trials](bench.md) changed the backing storage at a fixed
address. [CPU0 instruction fetch failed across all eight attribute settings](MMU.md#do-entries-carry-read-only-or-execute-permissions).
The [DCP copy engine](MMU.md#hardware-copies-across-page-boundaries) translated
both source and destination across page boundaries. [CPU1](MMU.md#two-cores-one-table)
also translates data addresses. Other DMA engines remain open.
