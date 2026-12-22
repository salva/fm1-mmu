# FM-1 / AC791N (WL82) memory translation investigation

**The WL82 SDK anticipates an MMU, but there is no verified recipe here for
remapping FM-1 SRAM.** Its linker reserves table space and its fault decoder
distinguishes MMU faults from range violations. Neither establishes that the
unit is active, which addresses it covers, or whether faults are restartable.
All FM-1 findings here are from static analysis or cited measurements by
others. The diagnostic has been built, not run on a device.

## Strongest lead

The [related WL83 allocator](related.md#what-the-wl83-allocator-actually-does)
uses a table of 16-bit entries and 128-byte pages. That gives a new
interpretation of WL82's `0x1000 * 2`: **one entry per page**, rather than
two tables for two cores. With those assumptions:

| WL82 linker mode | Reserved | Hypothetical entries | Virtual coverage |
|---|---:|---:|---:|
| Flash execution (SFC) | 8 KiB | 4,096 | 512 KiB |
| SDRAM execution | 16 KiB | 8,192 | 1 MiB |

512 KiB matches the main SRAM window exactly. This is a useful hypothesis,
not independent evidence for 128-byte pages. A virtual window backed by a
pool of SRAM pages would also differ from redirecting existing SRAM pointers.
WL83 has different registers; its initialization sequence does not apply
directly. `CONFIG_MMU_ENABLE` is a **definedness** test in WL82's linker
scripts (even defining it as `0` reserves space), not an initialization API.

## Evidence and tools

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

The next useful observation is a base snapshot followed by the optional
HMEM variant under the same boot conditions. Record the board, boot path
and raw values. If `PAGE_END` is `0xfff` or `0x1fff`, that would fit
4,096 or 8,192 pages under the header's count-minus-one comment. Neither
would prove page size. Zero status, a blank screen or an unchanged value
cannot settle the question. The decisive result would be a controlled
change in backing storage at one fixed virtual address.
