# FM-1 memory management unit

**[Read the AC791N / WL82 MMU reference →](MMU.md)**

The reference explains how addresses translate, how to update a mapping
and why a missing page is difficult to retry. It is self-contained.
Use this index for the measurements, source material and tools behind it.

## Find the evidence

Hardware results are from one M-VAVE FM-1 running
[MMU Lab 0.1.1](monitor/README.md), firmware `FM-1_472000101`.
The bench revision is 2026-12-22. Treat the programming model as a
description of this configuration, not a vendor guarantee.

| Question | Results and supporting data |
|---|---|
| Can one pointer select different storage? | [Mapping and full-window coverage](mapping.md) · [Original CPU0 log](bench.md) |
| Can a page be read-only or executable? | [Entry attributes and instruction fetch](mapping.md#do-entries-carry-read-only-or-execute-permissions) · [Write ranges](mapping.md#can-a-write-range-cover-virtual-pages) |
| Why can reads and writes disagree? | [Translation caches, replacement and refresh](coherence.md) |
| Do both cores share a table? | [CPU1 tests](coherence.md#two-cores-one-table) · [Conflicting table candidates](coherence.md#can-a-bit-select-a-private-table) |
| Can hardware copy fragmented buffers? | [DCP payload and descriptor results](coherence.md#hardware-copies-across-page-boundaries) |
| How does a missing-page handler resume? | [Fault timing and retry](faults.md) · [One-frame pager](faults.md#a-working-one-frame-pager) |
| Can the debugger recover the pointer? | [ETM controls and watchpoints](exception-sources.md#which-etm-controls-carry-over) · [EMU bit sweep](exception-sources.md#which-emu_con-requests-survived-on-wl82) |

## Lab and tools

For CPU behavior outside HMEM, see [PC-relative loads and DSP saturation](isa-edges.md).

- [Lab guide](experiments.md): choose a probe, check initial state,
  interpret results and distinguish expected resets from errors.
- [USB monitor](monitor/README.md): SRAM layout, protocol, build,
  recovery and installation history. The monitor persists across resets;
  the uploaded probes do not. G1 uses the table space.
- [Offline audit](#reproduce-the-offline-audit): inspect linker overlap
  and register offsets without a device.
- [LCD diagnostic](diagnostic/README.md): standalone XIP build, not a
  monitor probe. [Original bench plan](experiment-plan.md): historical
  constraints and the superseded launch proposal.

## Source library

| Topic | What the source contributes |
|---|---|
| [WL82 registers and library code](hmem.md) | Header addresses, linker reservations, cache ways, ELF and LLVM inspection |
| [Address map](translation.md) | Direct SRAM, external RAM aliases, flash and published FM-1 timing results |
| [SDK history](history.md) | Revisions, matching blobs and missing public initialization code |
| [Chinese documentation and device firmware](chinese-sources.md) | Watch, camera, amplifier, voice terminal, USB DMA and allocation APIs |
| [Related processors](related.md) | BR register layouts and the WL83 allocator's page format |
| [Exception sources and tooling](exception-sources.md) | Translated examples, cross-chip differences, return registers and emulators |

### Community references

The [FM-1 Firmware Developers’ Wiki](https://fm1-dev.github.io/wiki/)
([source repository](https://github.com/fm1-dev/wiki)) covers the FM-1
and SMK-37. Its [memory map](https://fm1-dev.github.io/wiki/Memory-Map.html)
and [second core](https://fm1-dev.github.io/wiki/Second-Core.html)
pages provide the platform context. Neither page describes the HMEM
window at `0x01D00000` in the version reviewed.

See also [FM-1 hardware architecture](https://github.com/aroum/fm1-custom-fw/blob/HEAD/REVERSE_ENGINEERING.md),
[Optimist memory map](https://github.com/w0ts/optimist/blob/HEAD/docs/MEMORY-MAP.md)
and [pi32v2 instruction set](https://github.com/jvitkauskas/pi32v2-isa/blob/HEAD/docs/ISA.md)
with [hardware results and gaps](https://github.com/jvitkauskas/pi32v2-isa/blob/HEAD/docs/GAPS.md).

## Limits and unresolved questions

| Topic | Boundary of the evidence |
|---|---|
| Full-window reliability | [Compact sweep](mapping.md#full-window-read-sweep-and-a-reproducible-discrepancy): 32 mismatches starting at `0x5EFE0` in every compact run, none in the diagnostic build. Cause unknown. |
| Address spaces | No redirection of existing direct pointers, table relocation, task isolation or private table selector established. CPU1-local configuration and startup options remain open. |
| Entry encoding | Bits 15:13 have no established permission, cache or external-memory function. The full bit-12-clear matrix is incomplete. |
| Translation caches | No dedicated invalidate instruction identified. Exact organization, CPU1 replacement order, simultaneous edits and earlier [DCP build sensitivity](coherence.md#cpu0-and-dcp-can-see-different-mappings) remain unresolved. |
| Other users | CPU1 instruction fetch, other DMA engines and external backing remain unverified. |
| Transparent paging | No general recovery of the original PC, operands and side effects. The pager uses controlled accessors and simulated SRAM backing. |

WL83 has a different virtual base (`0x00400000`), valid bit (15) and
table bounds. Its initialization sequence is not a WL82 programming rule.

## Reproduce the offline audit

This repository contains the research subtree and its history. Older
notes refer to its original location (`repos/fm1-mmu/`); that directory
is now the repository root. The SDK, toolchain, BSP, firmware images
and device backups are external inputs. The lab-specific defaults in
the scripts can be overridden with absolute paths.

Run from the repository root with Python 3, GNU `readelf`, the
[AC79 SDK](history.md), JieLi tools and one or more existing ELFs.
The optional diagnostic builds also need [felucca-bsp](https://github.com/hugelton/felucca-bsp/tree/078a38ea46bfe5a255b427d126878294a0b05db3).

```sh
export AC79_SDK=/path/to/sdk
export JIELI_TOOLCHAIN=/path/to/jieli-linux-toolchains-20260730.1
export FM1_BSP=/path/to/felucca-bsp
python3 audit.py /path/to/g1.elf /path/to/loader.elf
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
