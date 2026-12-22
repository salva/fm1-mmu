# FM-1 address map: SRAM, cache ways and external memory

[Research index](README.md) · [MMU reference](MMU.md) · [Lab guide](experiments.md)

**Scope:** [Hardware tests](bench.md) now demonstrate a separate virtual
window backed by internal SRAM. Remapping an existing physical SRAM pointer
is still unproven. The following is the original pre-bench analysis.

## What the sources alone establish

The WL82 SDK shows a second address convention for external RAM, and FM-1 measurements
show that cache storage can become usable RAM. Neither demonstrates that a
chosen address can be switched between two backing pages. The scope of any
optional translation hardware remains open, including for external memory.

This is a source review and interpretation of published results. No device
access or register writes. SDK references are to JieLi
[`fw-AC79_AIoT_SDK` at `d179b448`](https://gitee.com/Jieli-Tech/fw-AC79_AIoT_SDK/tree/d179b4484759423312073f5fbb232501aa491047).

## Address map and evidence

Ranges are half-open. These are software-visible addresses, not a claim about
physical bus wiring. A linker origin is not necessarily a decoder boundary.

| Address | Evidence | What follows |
|---|---|---|
| `0x01C00000–0x01C80000` | [FM-1 BSP SRAM bounds](https://github.com/hugelton/felucca-bsp/blob/078a38ea46bfe5a255b427d126878294a0b05db3/chip/fm1_flash_policy.h#L75-L76); [WL82 SFC linker](https://gitee.com/Jieli-Tech/fw-AC79_AIoT_SDK/blob/d179b4484759423312073f5fbb232501aa491047/cpu/wl82/sdk_ld_sfc.c#L10-41) | 512 KiB nominal internal SRAM. `ram0` starts at base plus `TLB_SIZE`; the SDK subtracts boot/update space below `0x01C7FE00`. The whole span is not free application RAM. |
| `0x01F20000` I ways, `0x01F28000` D ways | [FM1 Open linker](https://github.com/m-vave/fm1_open/blob/1c93fc6b3cf8a121b0cd1f96c117583972779087/sdk/config/linker.ld.in#L13-L29), [Optimist cache implementation](https://github.com/w0ts/optimist/blob/0c8769e946f89d3a463155b0a17982fe69774558/firmware/hal/fm1_cache.h#L1-L24) | Seven 4 KiB D ways yield `0x01F28000–0x01F2F000` in that configuration. These bytes come from the cache arrays, not a second view of `ram0`. |
| `0x02000000–0x04000000` | [WL82 `asm/cpu.h`](https://gitee.com/Jieli-Tech/fw-AC79_AIoT_SDK/blob/d179b4484759423312073f5fbb232501aa491047/include_lib/driver/cpu/wl82/asm/cpu.h#L43-53), FM1 Open linker above | SFC flash aperture; `rom` starts at `0x02000120`. The 32 MiB address interval is not installed capacity. Open declares 1 MiB. |
| `0x04000000 + x` and `0x08000000 + x` | Same header, [WL82 SDRAM linker](https://gitee.com/Jieli-Tech/fw-AC79_AIoT_SDK/blob/d179b4484759423312073f5fbb232501aa491047/cpu/wl82/sdk_ld_sdram.c#L10-42), [DMA test](https://gitee.com/Jieli-Tech/fw-AC79_AIoT_SDK/blob/d179b4484759423312073f5fbb232501aa491047/apps/common/system/sdram_test.c#L110-182) | CPU and no-cache forms for a valid external RAM offset `x`. SDRAM linker origin `0x04000120`; **FM1 Open declares `SDRAM_SIZE = 0`**. No basis to use either window as FM-1 scratch space. |

`NO_CACHE_ADDR` adds `0x04000000` only at or above `0x04000000`;
`CPU_ADDR` subtracts it only at or above `0x08000000`. For example,
`0x04000120 ↔ 0x08000120`. Both leave `0x01C00120` and `0x02000120`
unchanged. Manually adding the delta to SRAM would land in the external
address range, **not** produce an SDK-supported SRAM alias. The macros lack
upper bounds; they are neither address validators nor general conversions.
The DMA test flushes the SDRAM source or invalidates the SDRAM destination,
passes the alternate SDRAM pointer to DMA and leaves the internal pointer
alone. This is strong evidence for the intended DMA convention, not a test of
CPU loads or instruction fetch through the alternate address on an FM-1.

## How much does “MMU” establish?

* With `CONFIG_MMU_ENABLE` defined, the SFC linker reserves `0x1000 * 2`
  (8 KiB), the SDRAM linker `0x2000 * 2` (16 KiB), both **in SRAM**. Without
  it both reserve zero; FM1 Open hardcodes `TLB_SIZE = 0`. The SFC case
  weakens any claim that the reservation requires SDRAM. It does not identify
  the translated target: flash is also present. Storage for a table is not
  evidence that addresses *of that storage* undergo translation. Neither page
  size nor a per-core split follows from these numbers.
* [WL82 fault names](https://gitee.com/Jieli-Tech/fw-AC79_AIoT_SDK/blob/d179b4484759423312073f5fbb232501aa491047/cpu/wl82/debug.c#L30-45)
  distinguish CPU0, CPU1 and peripheral reads/writes; the
  [fault logger](https://gitee.com/Jieli-Tech/fw-AC79_AIoT_SDK/blob/d179b4484759423312073f5fbb232501aa491047/cpu/wl82/debug.c#L639-666)
  reports peripheral IDs. Protection checks alone could account for faults.
  These sources give no virtual range, frame format or successful page swap.
* The SDRAM linker selects `.text` in `rom` or `sdram` at link time
  [according to `CONFIG_SFC_ENABLE`](https://gitee.com/Jieli-Tech/fw-AC79_AIoT_SDK/blob/d179b4484759423312073f5fbb232501aa491047/cpu/wl82/sdk_ld_sdram.c#L37-78).
  Different linked addresses, or copying code to RAM, do not demonstrate
  runtime translation at a stable address.

## Published FM-1 measurements

[Optimist §§2.2–2.3](https://github.com/w0ts/optimist/blob/0c8769e946f89d3a463155b0a17982fe69774558/docs/MEMORY-MAP.md#L124-L154)
reports one instrument:

* **18 October 2026:** the seven-way RAM boot test passed. With only 4 KiB
  of D-cache left, flash data reads over a 16 KiB working set went from
  about 32 ns to 1.7 µs (reported as 57×). This supports a real capacity
  tradeoff for flash data. It does not show ordinary SRAM is cached.
* **25 October 2026:** CPU0, interrupts on, 2 KiB scratch per region.
  RAMTEXT, RAM and POOL all measured 35.2/37.9 ns per strided/sequential
  32-bit read and 35.1 ns per write. A 49-instruction loop took
  161.7/161.6/161.5 ns in RAMTEXT/RAM/warm XIP. Equal loop timings do not
  identify the backing store or rule out a cache or translation hit. CPU1,
  DMA contention and cold XIP were outside that comparison.

## What would distinguish the hypotheses?

Original evidence plan. The [A → B → A result](mapping.md#fixed-address-different-backing) now answers item 2 for the HMEM window. Use existing captures or documented, already
configured test environments; no speculative address scans or register writes.

1. **Fixed alias vs separate storage.** On an SDRAM-equipped WL82 reference
   with known valid buffers, compare the SDK's normal and no-cache DMA paths
   against offset-specific, changing data in a private buffer. Require correct
   cache ownership transitions, independent neighbour canaries and a second
   unrelated buffer as a negative control. Agreement at corresponding offsets
   across epochs supports shared backing. It says nothing about programmability.
   Do not transfer that result to the zero-SDRAM FM-1 build.
2. **Protection vs translation.** Seek two documented mapping states or
   traces with the *same* load address and instruction but independently
   identifiable backing A and B. Require A→B→A selection, unchanged originals,
   unchanged adjacent addresses, no copying or relocation, and independent
   confirmation of the destination (e.g. a bus trace). A fault versus success
   shows access control at most; a timing difference alone shows neither.
3. **Which side can be SRAM?** Score separately: external address→different
   external backing, external address→internal SRAM, and `ram0` address→a
   different SRAM page or external backing. Only the last demonstrates
   redirection of existing SRAM pointers. Repeat attribution per CPU, fetch
   versus data, and DMA; a DMA observer may itself be translated. A negative
   result without a positive translation control leaves the mechanism unresolved.
