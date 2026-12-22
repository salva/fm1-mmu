# JieLi HMEM and MMU: what carries over to WL82?

[Research index](README.md) · [MMU reference](MMU.md) · [Lab guide](experiments.md)

**Shared design evidence, no matching register interface.** BR23/25 put an MMU in the same relative core-register slot as WL82 HMEM. AC792/WL83 explicitly names HMEM faults caused by invalid or out-of-range TLB1 lookups. Neither establishes that WL82 exposes a programmable table pointer or uses the same entry encoding.

## WL82 baseline

Source: [JieLi AC79 SDK](https://gitee.com/Jieli-Tech/fw-AC79_AIoT_SDK/tree/d179b4484759423312073f5fbb232501aa491047), inspected locally at `/home/salva/g/ml/tmp/g1-mm7I4yrQ/sdk`, commit `d179b4484759423312073f5fbb232501aa491047`. Paths below are relative to that checkout.

- `include_lib/driver/cpu/wl82/asm/csfr.h:33–91`: group stride `0x100`, base `0x01ee0000`. Group 3 declares just two RW words: `JL_HMEM->CON` at `0x01ee0300` and `PAGE_END` at `0x01ee0304` (“page number - 1”). Group 4 is **FFT**. `cpu/wl82/debug.c:34–43,639–645` names peripheral and both cores’ read/write MMU faults and reports peripheral MMU IDs.
- `cpu/wl82/sdk_ld_sfc.c:16–39` and `cpu/wl82/sdk_ld_sdram.c:12–31`: with `CONFIG_MMU_ENABLE` defined, `ram0` starts at `0x01c00000 + TLB_SIZE`, leaving `0x1000 * 2` bytes (SFC) or `0x2000 * 2` bytes (SDRAM) below it. Otherwise `TLB_SIZE` is zero. This is a linker reservation, not evidence that a specific firmware enabled translation.

## Register comparisons

Each linked `csfr.h` declares the related MMU words in order `CON`, `TLB1_BEG`, `TLB1_END`. Where active, `JL_MMU_TLB1` casts the **value** of `TLB1_BEG` to an entry pointer. The final column gives C field widths in declaration order, not bit positions.

| SDK source | CSFR base | Group 3 / group 4 | TLB1 entry declaration |
|---|---:|---|---|
| JieLi [BR23](https://github.com/Jieli-Tech/fw-AC63_BT_SDK/blob/fdc018de81629e21e594d677cf05f87d288be0f0/include_lib/driver/cpu/br23/asm/csfr.h#L25-L73) / [BR25](https://github.com/Jieli-Tech/fw-AC63_BT_SDK/blob/fdc018de81629e21e594d677cf05f87d288be0f0/include_lib/driver/cpu/br25/asm/csfr.h#L25-L65) | `0x100000` | MMU / — | BR25 packed `page:13, vld:1, reserved:2`; BR23 entry and pointer macro **commented out**, register block active |
| JieLi [BR30](https://github.com/Jieli-Tech/fw-AC63_BT_SDK/blob/fdc018de81629e21e594d677cf05f87d288be0f0/include_lib/driver/cpu/br30/asm/csfr.h#L25-L104) / [BR34](https://github.com/Jieli-Tech/fw-AC63_BT_SDK/blob/fdc018de81629e21e594d677cf05f87d288be0f0/include_lib/driver/cpu/br34/asm/csfr.h#L25-L104) | `0x1b0000` | MPU / MMU | `page:13, vld:1, reserved:2` |
| LiteEMF [BR28](https://github.com/LiteEMF/JL701n_earphone/blob/0fe1a8a39ed9b205eaf6a7ca59e985205261a52b/sdk/include_lib/driver/cpu/br28/asm/csfr.h#L19-L104) | `0xff0000` | MPU / MMU | `page:15, vld:1` |
| TuoYun [AC792 platform](https://github.com/tuoYunAI/tuoyun_jieli_ac792/blob/225b658097e22f012d3704a26a06baadde0da34e/README.md#L111-L124), [WL83](https://github.com/tuoYunAI/tuoyun_jieli_ac792/blob/225b658097e22f012d3704a26a06baadde0da34e/sdk/include_lib/driver/cpu/wl83/asm/csfr.h#L19-L114) | `0xff0000` | TZMPU / MMU | `page:15, vld:1` |

BR23 also matches WL82’s preceding SDTAP and MBIS groups. But at relative `+0x304` BR23 declares a table start pointer where WL82 documents a page limit. WL82 declares no third HMEM word at `+0x308`. Even BR28 and BR30, whose MMU register names and group agree, differ in entry widths.

## AC792 fault semantics and limits

The Chinese [WL83 exception guide in source](https://github.com/tuoYunAI/tuoyun_jieli_ac792/blob/225b658097e22f012d3704a26a06baadde0da34e/sdk/cpu/wl83/debug_exception.c#L57-L69) describes a virtual access indexing beyond the space allocated by `tlb1_beg/tlb1_end`. Its [fault decoder](https://github.com/tuoYunAI/tuoyun_jieli_ac792/blob/225b658097e22f012d3704a26a06baadde0da34e/sdk/cpu/wl83/debug_exception.c#L272-L275) labels this `hmem access mmu exception`: “TLB1的valid位为0或TLB1寻址范围超过设定的范围” (valid bit zero or TLB1 addressing outside configured bounds). It distinguishes MPU permission faults and accesses to protected table space. [SFC0/1 MMU errors](https://github.com/tuoYunAI/tuoyun_jieli_ac792/blob/225b658097e22f012d3704a26a06baadde0da34e/sdk/cpu/wl83/debug_exception.c#L805-L812) use a separate decoder; its `CON0` bits are not HMEM evidence.

**Original inference from the SDK:** a 16-bit entry would fit the WL82 reservations as 4,096 or 8,192 entries. The factor of two and related `short` fields support testing that interpretation, but do not prove it. Neither reservation determines page size, table-base selection, validity mask, `CON` semantics, or which addresses are translated. These are SDK declarations and diagnostic comments, not a WL82 hardware specification or a verified page-walk implementation. For the subsequent FM-1 evidence see [mapping](mapping.md) and [shared-table tests](coherence.md#two-cores-one-table).

## What the WL83 allocator actually does

The [WL83 CPU archive](https://github.com/tuoYunAI/tuoyun_jieli_ac792/blob/225b658097e22f012d3704a26a06baadde0da34e/sdk/cpu/wl83/liba/cpu.a)
contains LLVM bitcode. This gives a stronger comparison than the headers:

- `sbrk.c.o:mmu_memory_init` tests `JL_DMC->SDR_CON0` bit 0
  ([DMC register map](https://github.com/tuoYunAI/tuoyun_jieli_ac792/blob/225b658097e22f012d3704a26a06baadde0da34e/sdk/include_lib/driver/cpu/wl83/asm/WL83.h)).
  If set it passes `RAM_HEAP_BEGIN/END` to `pmalloc_init`, otherwise
  `HEAP_BEGIN/END`. The first pair is internal SRAM in the SDRAM linker.
  Both branches call `vmm_init_` with a **separate virtual window** starting
  at `0x00400000`, length `(TLB_SIZE / 2) * 128`. This is a WL83 address only.
- `vmalloc.c.o:vmm_init_` rounds the start up and end down to 128-byte
  boundaries. It sets the table bounds using `MMU_TAG_ADDR` and
  `MMU_TAG_ADDR + TLB_SIZE - 1`. These are **byte addresses** on WL83.
  After these writes it reads `0x00ff0400` (`JL_MMU->CON`), ORs bit 0
  and writes it back. This strongly suggests an enable flag on WL83.
  `vmalloc_` calls `pmalloc()` and sets bit 15 in the resulting entry.
- `vmem_get_phy_adr` indexes by `(address - virtual_start) >> 7`, loads
  a 16-bit entry and masks with `32767`. Debug metadata names the low
  15 bits `phy_adr` and the top bit `page_en`. The helper returns a page
  address; it does not add the original intra-page offset.
- `pmalloc.c.o:get_physic_address` scales the page index by 128 after
  subtracting a base index. `heap_mmu.c.o` exports `mmu_malloc`,
  `mmu_free` and `pvPortVMallocStack`. This is evidence for a paged
  heap/stack allocator, not separate process address spaces.

WL83 reserves 4 KiB at the [last D-cache way for some SFC builds](https://github.com/tuoYunAI/tuoyun_jieli_ac792/blob/225b658097e22f012d3704a26a06baadde0da34e/sdk/cpu/wl83/sdk_ld_sfc.c)
or [low SRAM for SDRAM builds](https://github.com/tuoYunAI/tuoyun_jieli_ac792/blob/225b658097e22f012d3704a26a06baadde0da34e/sdk/cpu/wl83/sdk_ld_sdram.c).
**Table location does not identify backing memory.** Applying the same
arithmetic to WL82 gives 512 KiB (SFC) or 1 MiB (SDRAM) of virtual
coverage. The first matches nominal SRAM, but the second does not match
the 2/8 MiB SDRAM options. Neither is proof of WL82 page size or coverage.
In particular, WL82 `PAGE_END` is documented as a page count minus one,
not the WL83 table's last byte address.

Reproduce from this directory with `JIELI_TOOLCHAIN` set as in the README:

```sh
rev=225b658097e22f012d3704a26a06baadde0da34e
curl -fLsS "https://raw.githubusercontent.com/tuoYunAI/tuoyun_jieli_ac792/$rev/sdk/cpu/wl83/liba/cpu.a" -o wl83-cpu.a
echo '2b230bb467287268ab8e0c3c704aa6203a4acbe54e5b9fe75f3fd2d559e572c6  wl83-cpu.a' | sha256sum -c -
for member in sbrk vmalloc pmalloc heap_mmu; do
  ar p wl83-cpu.a "$member.c.o" |
    "$JIELI_TOOLCHAIN/pi32v2/bin/clang" -target pi32v2 -x ir - -S -emit-llvm -o - |
    grep -E '^define |@MMU_TAG_ADDR|name: "(phy_adr|page_en)"|shr .*32 .* 7,|shl i32 .* 7,|and i16 .*32767|16647680|16712704|or i32 .* 1,|@pmalloc_init|@vmm_init_|or i16 .*32768'
done
```

The compiler here reads IR, not executable WL83 instructions. No WL83
object is linked into the FM-1 diagnostic.
