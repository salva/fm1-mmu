# Chinese-language sources and public device firmware

[Research index](README.md) · [MMU reference](MMU.md) · [Lab guide](experiments.md)

The closest new comparison is an **AC7912BB / WL82 watch and intercom**.
It has public firmware, an independent Chinese hardware manual, and
measurements on a USB DMA path we have not tested. The clearest public
example of *why* JieLi uses translation is in the related **AC792N / WL83**
allocator. Neither source defines additional WL82 page attributes.

## Which devices are comparable?

JieLi calls AC7916 **梧桐二代** (second-generation Wutong) in the
[Chinese AC79 DevKit introduction](https://doc.zh-jieli.com/AC79/zh-cn/master/board_description/board_overview/index.html).
It explicitly lists a dual-core DSP, MMU, 578 KiB total SRAM and two
32 KiB caches occupying SRAM. That total is not the size of the FM-1's
directly addressable main SRAM window. The [Chinese platform matrix](https://doc.zh-jieli.com/SDKWiki/master/Jieli-Tech/fw-AC79_AIoT_SDK/1-overview/1.1-sdk-overview.html)
groups AC7911B, AC7912A, AC7913A, AC7915A/B and AC7916A under WL82.
The [SDK wiki](https://doc.zh-jieli.com/SDKWiki/master/Jieli-Tech/fw-AC79_AIoT_SDK/)
is marked automatically generated; use the actual board selections and
register headers to check claims about individual products.

| Public project | What the code or project page establishes |
|---|---|
| [AC7912BB watch / Wi-Fi intercom](https://github.com/Wilddiscodog/fw-mini-sdk/blob/d54f033ec852b016cc7aebb996fb805931cf9d67/README.md#L1-L17) | The author identifies WL82 and AC79NN SDK 1.2.14. [Application](https://github.com/Wilddiscodog/fw-mini-sdk/blob/d54f033ec852b016cc7aebb996fb805931cf9d67/app/app_main.c#L410), FreeRTOS, LVGL, CherryUSB and actual CPU/system archives. |
| [AC7916AB / STA350BW amplifier](https://github.com/ZengYiiii/AC7916A-STA350BWTR-AMP/blob/46a1a6d91eb3b4fbd1de454ac6cd8ec2c317712c/apps/wifi_story_machine/board/wl82/board_config.h#L8-L25) | [Amplifier driver](https://github.com/ZengYiiii/AC7916A-STA350BWTR-AMP/blob/46a1a6d91eb3b4fbd1de454ac6cd8ec2c317712c/apps/wifi_story_machine/sta350bw/sta350bw.c). The WL82 `cpu.a`, `system.a`, SFC linker template and `csfr.h` have the same Git blob IDs as our [1.2.1 baseline](history.md). This is a separate application, not independent MMU code. |
| [AC791 Wi-Fi camera / RK3588](https://github.com/zzzokay/AC791-wifi_camera-rk3588/blob/363cc29f88b0785bb6855ab19fc85e4196afbe1a/wifi_camera/board/wl82/board_config.h#L25-L29) | Selects `CONFIG_BOARD_7916AB` and `CONFIG_BOARD_DEV_KIT`; the comment specifies 8 MB SDRAM and external flash. Useful application code, not a standalone MMU driver. |
| [AI_BOX touchscreen voice terminal](https://github.com/Colek-Code/AI_BOX/blob/0be952b38efb1e7b3b0e7af711d4a7c07c646454/apps/D_Code/app/app_main.c#L514) | [Chinese README](https://github.com/Colek-Code/AI_BOX/blob/0be952b38efb1e7b3b0e7af711d4a7c07c646454/README.md) identifies AC791N SDK 1.2.14. Same `csfr.h` blob as 1.2.1. The two library blobs in the Git tree are 132-byte LFS pointers, not the archives. |
| [AC7916 Bluetooth speaker](https://oshwhub.com/kaijun/jerry-ac7916-bluetooth-speaker) and [AC7916A custom board](https://oshwhub.com/aknice/jie-li-ac7916a-he-xin-ban) on 立创开源硬件平台 | The speaker's software link actually goes to [JieLi's generic Gitee SDK](https://gitee.com/Jieli-Tech/fw-AC79_AIoT_SDK). The board author describes adapting `wifi_story_machine`. Neither page supplies an independent translation implementation. |

## What the watch project adds

**A close register match.** Its [WL82](https://github.com/Wilddiscodog/fw-mini-sdk/blob/d54f033ec852b016cc7aebb996fb805931cf9d67/include_lib/driver/cpu/wl82/asm/csfr.h#L41-L80)
and [WL80](https://github.com/Wilddiscodog/fw-mini-sdk/blob/d54f033ec852b016cc7aebb996fb805931cf9d67/include_lib/driver/cpu/wl80/asm/csfr.h#L41-L80)
headers both place `JL_HMEM` at `0x01EE0000 + 0x300`, with `CON` and
`PAGE_END` (“page number - 1”). WL80 is a promising search target for
older source. A bundled header does not prove that WL80 silicon works
identically. Neither header gives the bit masks.

**One claim conflicts with our observations.** The community
[Cache、MMU 与异常调试](https://github.com/Wilddiscodog/fw-mini-sdk/blob/d54f033ec852b016cc7aebb996fb805931cf9d67/doc/chip-manual/cache-mmu.html#L83-L84)
page says “CPU0/CPU1 各 0x2000，共 16KB” (8 KiB per core, 16 KiB total).
Its own [SFC](https://github.com/Wilddiscodog/fw-mini-sdk/blob/d54f033ec852b016cc7aebb996fb805931cf9d67/cpu/wl82/sdk_ld_sfc.c#L16-L39)
and [SDRAM](https://github.com/Wilddiscodog/fw-mini-sdk/blob/d54f033ec852b016cc7aebb996fb805931cf9d67/cpu/wl82/sdk_ld_sdram.c#L12-L31)
scripts reserve 8 and 16 KiB **total**, respectively, without assigning
regions to cores. On the FM-1, CPU0 used entries 4096–8191, and
[both cores used entry 712](coherence.md#two-cores-one-table). The evidence
supports a shared array with independent cached answers. The manual's
two-table interpretation is not a suitable programming rule for the FM-1.
The [direct table selection experiment](coherence.md#can-a-bit-select-a-private-table)
also tested whether an undocumented bit could switch between these layouts.

**New peripheral evidence.** The author's [memory notes](https://github.com/Wilddiscodog/fw-mini-sdk/blob/d54f033ec852b016cc7aebb996fb805931cf9d67/doc/chip-manual/cpu-mem.html#L74-L79)
mark “HUSB EP≥1 DMA 仅 RAM0；EMI(LCD) DMA 可读 SDRAM” as measured:
high-speed USB nonzero endpoints required RAM0, while LCD DMA could
read SDRAM. The [USB chapter](https://github.com/Wilddiscodog/fw-mini-sdk/blob/d54f033ec852b016cc7aebb996fb805931cf9d67/doc/chip-manual/usb.html#L92-L99)
reports silent data loss with SDRAM. The [host porting log](https://github.com/Wilddiscodog/fw-mini-sdk/blob/d54f033ec852b016cc7aebb996fb805931cf9d67/doc/USB_HUSB_主机移植调试记录.md#L69-L84)
shows a buffer at `0x01C0BA20` reading back as `0x01C0BA00` in `TADDR`;
64-byte alignment removed the discrepancy. This is **not** a test of
`0x01D00000` aliases backed by RAM0. A useful follow-up would compare
the same aligned physical and virtual buffer on a spare endpoint, read
back the programmed address, and check actual payload bytes. Do not
generalize the [DCP result](coherence.md#hardware-copies-across-page-boundaries)
to every peripheral.

**What `vmalloc` means here.** JieLi's [Chinese AC79 allocation reference](https://doc.zh-jieli.com/AC79/zh-cn/master/module_example/system/malloc.html)
lists `vmalloc` and `vmem_get_phy_adr`. The watch's [allocation header](https://github.com/Wilddiscodog/fw-mini-sdk/blob/d54f033ec852b016cc7aebb996fb805931cf9d67/include_lib/system/malloc.h#L33-L43)
declares physical/virtual helpers. In the actual `system.a` member
`malloc.c.o`, the weak `vmalloc(size)` just calls `malloc(size)` and
returns its result. It can be overridden. Its name alone does not
demonstrate translation.

At commit `d54f033e`, I decoded all 76 LLVM bitcode members of
[cpu.a](https://github.com/Wilddiscodog/fw-mini-sdk/blob/d54f033ec852b016cc7aebb996fb805931cf9d67/cpu/wl82/liba/cpu.a)
and 43 of [system.a](https://github.com/Wilddiscodog/fw-mini-sdk/blob/d54f033ec852b016cc7aebb996fb805931cf9d67/cpu/wl82/liba/system.a)
with the [pi32v2 IR recipe](hmem.md). A search for decimal constants
`32375552`, `32375556`, `30408704` (CON, PAGE_END, virtual base) and
calls/definitions of `vmem_get_phy_adr`, `get_physic_address`, `mmu_malloc`,
`mmu_memory_init`, `vmm_init_` and `vmalloc` found only that weak
wrapper. This does not cover computed addresses, native objects, ROM
or other libraries.

## AC792N / WL83: the allocation policy is public

JieLi's [Chinese AC792 allocation reference](https://doc.zh-jieli.com/AC792/zh-cn/wifi_video_master/module_example/system/malloc.html)
explicitly lists `mmu_malloc`, `mmu_free`, `mmu_memory_init`, `mmu_stats`
and `vmem_get_phy_adr`. The public source goes further:

- [Without SDRAM and with MMU enabled](https://github.com/XiaoFanRen1/AC792N/blob/1b226eea849ba64a729276540ac82203adaac5ab/sdk/apps/common/system/mem_mmu.c#L6-L85),
  `malloc`, `pvPortMalloc`, `kmalloc` and `vmalloc` all call `mmu_malloc`.
  `memory_init` calls `mmu_memory_init`.
- [With MMU enabled](https://github.com/XiaoFanRen1/AC792N/blob/1b226eea849ba64a729276540ac82203adaac5ab/sdk/apps/common/system/mem_mmu.c#L87-L130),
  `ram_malloc` also uses `mmu_malloc`. With SDRAM, an early init hook
  initializes this pool; the no-SDRAM replacement of general `malloc`
  above is excluded. [Another SDK tree](https://github.com/hanfeihu/fw-AC792_SDK/blob/3960abbd93490ac6e3edc50c34f4ab897a4f76c6/sdk/apps/common/system/mem_mmu.c)
  contains the same file (blob `02ec1b69`), not a second implementation.
- The [WL83 SFC linker](https://github.com/XiaoFanRen1/AC792N/blob/1b226eea849ba64a729276540ac82203adaac5ab/sdk/cpu/wl83/sdk_ld_sfc.c#L16-L20)
  says “MMU表头需要4K对齐” (table base needs 4 KiB alignment).
  Its [header](https://github.com/XiaoFanRen1/AC792N/blob/1b226eea849ba64a729276540ac82203adaac5ab/sdk/include_lib/driver/cpu/wl83/asm/csfr.h#L99-L114)
  uses programmable bounds and 15 frame bits. Its [Chinese fault decoder](https://github.com/XiaoFanRen1/AC792N/blob/1b226eea849ba64a729276540ac82203adaac5ab/sdk/cpu/wl83/debug_exception.c#L274-L275)
  distinguishes invalid lookup from protected table access.

Together with the [WL83 allocator internals](related.md#what-the-wl83-allocator-actually-does),
this gives a concrete use case: a heap backed by individually allocated
SRAM pages, including RTOS allocations. It is not evidence that the FM-1
firmware uses that heap, or that its upper three entry bits encode
permissions. For the WL82 programming model use the [hardware reference](MMU.md).
