# WL82 registers, memory windows and SDK library code

[Research index](README.md) · [MMU reference](MMU.md) · [Lab guide](experiments.md)

**HMEM exposes a page-count limit, but the SDK examined here does not establish
how to program a translation.** The cache tag arrays, memory-controller range
checks and linker space named `TLB_SIZE` are independently observable. None
identifies an HMEM page format. The static audit below requires no
device. The [hardware comparison](#from-linker-reservations-to-hardware)
at the end relates those sources to the FM-1 measurements.

## Register map

Paths below are relative to the [Jieli AC79 SDK](https://gitee.com/Jieli-Tech/fw-AC79_AIoT_SDK/tree/d179b4484759423312073f5fbb232501aa491047),
revision `d179b4484759423312073f5fbb232501aa491047`. In
`include_lib/driver/cpu/wl82/asm/`, `csfr.h:33–115,186–187` and
`WL82.h:1–95` use byte offset `group * 0x100 + word * 4`. The two bases
are different: CSFR `0x01ee0000`, HSFR `0x00040000`.

| Byte address | SDK name | Direct evidence |
|---|---|---|
| `0x01ee0300`, `0x01ee0304` | `JL_HMEM->CON`, `JL_HMEM->PAGE_END` | Both RW 32-bit. Only field comment: `page number - 1`. |
| `0x01eee244`, `0x01eee340` | `corex2(0)->DBG_MSG`, `corex2(0)->DBG_EN` | Latched status and enables, respectively. [audit.py](audit.py) checks SDK offsets and the status mask. |
| `0x01eee008`, `0x01eee00c`, `0x01eee010` | `corex2(0)->CACHE_CON`, `DCACHE_WAY`, `ICACHE_WAY` | Cache controls, separate from HMEM. |
| `0x01eee378`, `0x01eee37c` | `PRP_MMU_ERR_WID`, `PRP_MMU_ERR_RID` | RO peripheral fault IDs, printed in `cpu/wl82/debug.c:639–654`. |
| `0x00040200` | `JL_SFC->CON` | Serial flash controller. |
| `0x00040400–0x00040434` | `JL_SDR->CON0…CON13` | `CON1` marked WO; others RW. |
| `0x00040438/3c/40/44` | SDR `DBG_INFO/START/END/ADR` | Range check and fault reporting. |
| `0x00040500/04/08` | `JL_PSRAM->CON/BAUD/QUCNT` | RW, WO, WO respectively. |

`cpu/wl82/debug.c:34–43,354–364` distinguishes peripheral and CPU0/1
read/write MMU exceptions. The [vendor board overview](https://doc.zh-jieli.com/AC79/zh-cn/master/board_description/board_overview/index.html)
advertises an MMU on AC7916. Neither source says that HMEM is its control
interface. No `JL_HMEM` or `PAGE_END` use beyond the declaration surfaced
in the WL82 sources searched, nor a direct decimal address match in the 77
LLVM bitcode members of `cpu.a` (recipe below). A raw little-endian match
for `0x01ee0300` at file offset `0x5e5d1` in `cpu/wl82/tools/loader_tools/sdk.elf`
falls in `.debug_info`, not executable code. Computed addresses, assembly,
ROM, other libraries and other SDK versions remain open.

## Memory windows and reserved RAM

* `asm/cpu.h:45–53` bounds SFC at `0x02000000` and `0x04000000`.
  `NO_CACHE_ADDR` adds `0x04000000` for inputs ≥ `0x04000000`;
  `CPU_ADDR` subtracts it for inputs ≥ `0x08000000`. Thus the SDK pairs
  `0x04000000+x` with `0x08000000+x` for external RAM. The macros have
  no upper-bound validation; this does not establish installed capacity,
  general virtual-to-physical translation or DMA coherence.
* `cpu/wl82/sdk_ld_{sfc,sdram}.c` (first 42 lines) place ROM and SDRAM
  origins at `0x02000120` and `0x04000120`. With `CONFIG_MMU_ENABLE`,
  RAM0 starts at `0x01c00000 + TLB_SIZE`, reserving **8 KiB** in the SFC
  script (`0x1000*2`) or **16 KiB** in the SDRAM script (`0x2000*2`);
  otherwise zero is reserved. The factor two does not establish per-core
  tables, entry width or page size. No inference of 4 KiB MMU pages from
  the 4 KiB cache ways is warranted.
* `sdk_ld_sdram.c` releases no cache ways. `sdk_ld_sfc.c` releases seven
  D ways unless `CONFIG_DYNAMIC_SDRAM_ONOFF_ENABLE`, and no I ways.
  The linker formula is `0x01f20000 + (8−free_I)*4096`, length
  `(free_I+free_D)*4096`. The seven-way case is **28 KiB**
  `[0x01f28000,0x01f2f000)`. This is cache storage repurposed as RAM,
  distinct from the metadata below. The [vendor memory guide](https://doc.zh-jieli.com/AC79/zh-cn/master/module_example/system/memory.html)
  also distinguishes `CACHE_RAM_SIZE` from ordinary internal RAM.

## What the library actually does

`cpu/wl82/liba/cpu.a(cache.c.o)` contains LLVM IR. The board overview lists
32 KiB each of eight-way I and D cache; 128 lines × 32 bytes per way agrees
with the following loops. Addresses and masks are observations; names for
undocumented bits are interpretations.

* `cache_way_config` skips reconfiguration if both free counts are zero.
  Otherwise it waits for `CACHE_CON` bit 14 (`CACHE_WAIT` in `cpu.h:65–66`
  also uses `csync` and this bit), clears bits 8–9, rewrites D low 24 bits
  as three copies of a mask retaining the **high** `8−free_D` bits and I
  low 16 as two copies retaining the **low** `8−free_I` bits. Thus seven
  free D and zero free I give `0x808080` and `0xffff` in those fields.
  It zeroes `[0x01f00000,0x01f04000)`, `[0x01f08000,0x01f0a000)`,
  and 512 bytes each at `0x01f0a000` and `0x01f0b000`. The last two
  arrays' roles are unresolved. It sets bit 8 and sets bit 9 if SDR `CON0`
  bit 11 or PSRAM `CON` bit 0 is set. This supports I/D enable-like
  roles respectively; it is not a full register specification.
* `flush_all_dcache` scans 32-bit words at `0x01f00000` with index
  `i = 256*free_D + 1; i < 2048; i += 2`. For word `w` with bit 18 set,
  it issues `flush` for `((w << 12) & 0x07fff000) | ((i << 4) & 0xfe0)`.
  This reconstructs a line address, not a page-table entry. Bit 18 selects
  flush candidates; dirty versus valid semantics remain unresolved.
* `flush_all_icache` clears bit 15 in `128*(8−free_I)` successive words
  at `0x01f08000`, consistent with invalidation. **`flush_icache(ptr,len)`
  simply returns** in this member. `flush_dcache` and `flushinv_dcache`
  instead use `flush` and `flushinv`, 32-byte stepping, `csync` and bit-14
  polling. See also `asm/cache.h:22–32`. These routines alone cannot prove
  instruction/data coherence across cores or aliases.
* `sdram.c.o`: `sdram_init` contains SDR configuration writes and a PSRAM
  path; `sdram_test` uses byte, halfword and word accesses from `0x04000000`
  with `flushinv_dcache` between writes and checks. `tag_clean` sets
  `CACHE_CON` bit 9; `sdram_uninit` clears it and zeros SDR `CON0`.
  `asm/sdram.h` defines size, test size, timing and calibration inputs.
  [Vendor SDRAM configuration](https://doc.zh-jieli.com/AC79/zh-cn/master/module_example/system/sdram_cfg.html)
  requires matching `__SDRAM_SIZE__` to the package; support in the library
  is not evidence that a specific board has SDRAM or PSRAM.
* `cpu/wl82/debug.c:960–1026` comments that a full flush is required before
  `sdr_read_write_range_limit`. It uses one start/end pair, two master
  selectors `(id >> 6) & 15` in bits 3:0 and 9:6, read/write permit flags
  in 5/4 and 11/10, outside-write flags 14/15, sets bit 13 and finally
  bit 12 (cleared on disable). Fault reporting reads `DBG_ADR` at lines
  721–725. This is a hardware range check; no remapping is shown.

## Reproduce without extracting or running target code

Run in Bash; all commands stream to stdout. The toolchain directory is
`q32s`, but `-target pi32v2` matches the archive IR.

```bash
R=/home/salva/g/ml/tmp/g1-mm7I4yrQ
S=$R/sdk
A=$S/cpu/wl82/liba/cpu.a
B=$R/jieli-linux-toolchains-20260730.1/q32s/bin
git -C "$S" rev-parse HEAD
rg -n 'JL_HMEM|PAGE_END|1ee030[04]' -i "$S/include_lib/driver/cpu/wl82" "$S/cpu/wl82" -g '*.[chS]'
head -42 "$S"/cpu/wl82/sdk_ld_{sfc,sdram}.c
ir() { ar p "$A" "$1" | "$B/clang" -target pi32v2 -S -emit-llvm -x ir - -o -; }
ir cache.c.o | sed -n '/^define /,/^}/p' | grep -v llvm.dbg
ir sdram.c.o | grep -E '^define|263168|263424|32432136|67108864|tag_clean'
for m in $(ar t "$A"); do
  if ar p "$A" "$m" | file - | grep -q 'LLVM IR'; then
    ir "$m" | grep -E '32375552|32375556|JL_HMEM|PAGE_END' | sed "s/^/$m: /"
  fi
done
E=$S/cpu/wl82/tools/loader_tools/sdk.elf
readelf -SW "$E" | grep debug_info
python3 -c 'import sys; print(hex(open(sys.argv[1],"rb").read().find(bytes.fromhex("0003ee01"))))' "$E"
```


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
two tables for two cores. The [FM-1 mappings](mapping.md) subsequently confirmed the resulting geometry:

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
| `HMEM.CON` `0x01EE0300` | Bit 0 enables mapping. Bits 4 and 5 permit [active table writes by CPU0 and CPU1 respectively](coherence.md#two-cores-one-table). |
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

JieLi's [platform overview](https://doc.zh-jieli.com/SDKWiki/master/Jieli-Tech/fw-AC79_AIoT_SDK/1-overview/1.1-sdk-overview.html)
lists an MMU for the AC791N family. The [devkit](https://doc.zh-jieli.com/AC79/zh-cn/release_v1.2.0/board_description/board_overview/index.html)
uses AC7916; it is not an FM-1 silicon test.
