# What the JieLi sources say about delayed faults

[Research index](README.md) · [MMU reference](MMU.md) · [Lab guide](experiments.md)

The strongest lead was a **working watchpoint recipe** in two AC792
SDK trees. On the FM-1 it detects a chosen virtual range even on an
invalid lookup. It did not supply the exact address or instruction PC.
The newer chip has a *different* block for reporting addresses.

## What `reti` and the trace actually report

The [Chinese AC79 exception guide, §7.6](https://doc.zh-jieli.com/AC79/zh-cn/master/module_example/system/exception.html)
explicitly links to [AC63 serial debugging, §5.1.2.3](https://doc.zh-jieli.com/AC63/zh-cn/master/getting_started/code_debug/printf_debug.html).
Its key statement is “reti所在位置的指令未被执行”: **the instruction at
`reti` has not executed**. It describes the interruption point. The
guide calls CPU trace a history of *nonsequential* PC changes, including
`goto`, `call`, `rets` and `reti`, rather than the last few instructions.

The worked example is particularly relevant. An illegal store to address
8 occurs at `0x01E0F254`. The next instruction reuses `r0`. A later call
at `0x01E0F268` transfers control to `clr_wdt`, where `reti` points to
`0x01E125BE`. The author reconstructs the address from the **earlier**
assignment to `r0` in the listing. Subtracting a constant from `reti`
would select the wrong function. This is a related-chip illegal store,
not a WL82 MMU timing measurement. It explains why our
[observed 16/24-byte offsets](faults.md#what-survives-a-delayed-exception)
are unsuitable as a general retry rule.

The [AC792 guide](https://doc.zh-jieli.com/AC792/zh-cn/wifi_video_master/module_example/system/exception.html)
repeats even the WL82 tool path. Treat this as shared documentation.
At [AC79 revision d179b448](https://gitee.com/Jieli-Tech/fw-AC79_AIoT_SDK/tree/d179b4484759423312073f5fbb232501aa491047),
`cpu/wl82/tools/定位异常地址.bat` invokes `llvm-symbolizer.exe` on
`sdk.elf` with ten source-context lines. It symbolizes an address the
operator supplies. It does not derive a bad pointer from the frame.

## Which ETM controls carry over?

The WL82 JTAG [debug configuration](https://gitee.com/Jieli-Tech/fw-AC79_AIoT_SDK/blob/d179b4484759423312073f5fbb232501aa491047/cpu/wl82/tools/jtag/dbg.config)
lines 27–54 distinguish four PC breakpoints from **one memory watchpoint
per core**. It says `wl80` internally; the offsets independently agree
with WL82 `asm/csfr.h:327–336`. In WL82 `cpu/wl82/debug.c:99,1194`
the SDK names `etm_wp0_err` and enables trace bit 0. The related
[BR25](https://github.com/Jieli-Tech/fw-AC63_BT_SDK/blob/fdc018de81629e21e594d677cf05f87d288be0f0/include_lib/driver/cpu/br25/asm/csfr.h#L248-L257),
[BR30](https://github.com/Jieli-Tech/fw-AC63_BT_SDK/blob/fdc018de81629e21e594d677cf05f87d288be0f0/include_lib/driver/cpu/br30/asm/csfr.h#L250-L259)
and [BR28](https://github.com/LiteEMF/JL701n_earphone/blob/0fe1a8a39ed9b205eaf6a7ca59e985205261a52b/sdk/include_lib/driver/cpu/br28/asm/csfr.h#L284-L293)
headers have the same relative ETM layout.

The missing programming details come from the WL83
[mode enum](https://github.com/XiaoFanRen1/AC792N/blob/1b226eea849ba64a729276540ac82203adaac5ab/sdk/include_lib/driver/cpu/wl83/asm/debug.h#L6-L11)
and [cpu_etm_range_value_limit_detect](https://github.com/XiaoFanRen1/AC792N/blob/1b226eea849ba64a729276540ac82203adaac5ab/sdk/cpu/wl83/debug.c#L56-L77).
An [older combined source](https://github.com/hanfeihu/fw-AC792_SDK/blob/3960abbd93490ac6e3edc50c34f4ab897a4f76c6/sdk/cpu/wl83/debug.c#L933-L954)
uses the same sequence. The [exception decoder](https://github.com/XiaoFanRen1/AC792N/blob/1b226eea849ba64a729276540ac82203adaac5ab/sdk/cpu/wl83/debug_exception.c#L723-L725)
prints the four configured limits, not `WP0_PC`.

| CPU0 WL82 address | Programming rule tested on FM-1 |
|---|---|
| `0x01EEF0D0` / `0x01EEF0D4` | Enable `EMU_CON` bit 8; watchpoint reports `EMU_MSG=0x100`. |
| `0x01EEF1C0` | Keep ETM bit 0 set. Clear bits 11:9 while programming; set mode 2 for loads, 3 for stores, 4 for both. Mode 1 is SFR in the enum, untested here. |
| `0x01EEF1D4` / `0x01EEF1D8` | High / low address bounds. |
| `0x01EEF1DC` / `0x01EEF1E0` | High / low data bounds. ETM bit 8 clear matched in-range values; set matched out-of-range values at the selected address. |
| `0x01EEF1E4` | `WP0_PC` stayed `0x03FD5EAE` before, during and after matches, even when the probe tried writing a code label. No evidence that this is a captured PC in this mode. |

### Hardware results

Run `python3 verify_watch.py` from `monitor/`. The [driver](monitor/verify_watch.py)
checked 26 [scratch probes](monitor/watch.c) without a crash-record
change. CPU1 was held. Each case restores vector 1, the frame, entry,
ETM, EMU and watchpoint state. The virtual page `0x01D33400` maps
to `0x01C52000` via `0x1A40`; the invalid version is `0x0A40`.

| CPU0 access | Watched range | `EMU_MSG` | `DBG_MSG` load / store |
|---|---|---|---|
| Direct SRAM | Physical frame | `100` | `0 / 0` |
| Valid virtual | Virtual page | `100` | `0 / 0` |
| Valid virtual | Physical frame | `0` | `0 / 0` |
| Invalid virtual | Virtual page | `100` | `80 / 200` |
| Invalid virtual | Physical frame | `0` | `80 / 200` |

Hexadecimal. The invalid virtual match and MMU cause were observed in
**one handler entry**. The ETM comparator appears to see the address
issued by CPU0, unlike [write-limit slots](mapping.md#can-a-write-range-cover-virtual-pages)
which also matched the physical frame. With the pointer deliberately
overwritten immediately after access, the handler saw the replacement
value. The programmed bounds remained unchanged. Direction, adjacent
range, shifted code, offset 124 and data-filter controls distinguish
real matches from merely enabling EMU. The data tests use positive
words and bounds `0..0x7FFFFFFF` or `0..0x100`; signedness and boundary
inclusivity are not established.

For paging, this is a **membership test**. A watchpoint on one page
can identify an access to that page. Watching the entire virtual window
does not identify the missing page or undo subsequent instructions.

## AC792 really does have a fault-address register

The newer [WL83 exception source](https://github.com/XiaoFanRen1/AC792N/blob/1b226eea849ba64a729276540ac82203adaac5ab/sdk/cpu/wl83/debug_exception.c#L271-L278)
identifies HCORE cause 2 as invalid or out-of-range TLB1 lookup.
The [actual reporting code](https://github.com/XiaoFanRen1/AC792N/blob/1b226eea849ba64a729276540ac82203adaac5ab/sdk/cpu/wl83/debug_exception.c#L749-L762)
uses nonzero `CEMU.LOG1` for virtual causes 0 and 2, `LOG0[30]` for
write direction, and `LOG2` / `LOG0[29]` for physical causes 1 and 3.
This is stronger evidence than register names alone.

The [WL83 header](https://github.com/XiaoFanRen1/AC792N/blob/1b226eea849ba64a729276540ac82203adaac5ab/sdk/include_lib/driver/cpu/wl83/asm/csfr.h#L49-L67)
puts CEMU at `0x00FF0200`, `LOG1` at `+0x28`. WL82 group 2 is
`JL_MBIS` (memory self-test), not CEMU. No matching WL82 address field
was found. Even a fault address would not restore overwritten operands.

## Interrupt priority versus fault precision

The [AC79 interrupt chapter](https://doc.zh-jieli.com/AC79/zh-cn/master/module_example/system/interrupt.html)
defines priorities 0–7, highest last. Its [不可屏蔽中断 example](https://doc.zh-jieli.com/AC79/zh-cn/master/module_example/system/不可屏蔽中断.html)
uses `CONFIG_IPMASK_ENABLE` and a priority-7 table override, despite
the timer registration in the example passing 3. This lets selected
handlers run during critical sections. It does not specify when HMEM
raises a request relative to execution of the memory instruction.
WL82 `asm/hwi.h:38–40` assigns SDTAP, exception and syscall to vectors
0, 1 and 2. `cpu/wl82/debug.c:1142–1144` already requests priority 7
for vector 1. An [AC632N SDK comment](https://github.com/Jieli-Tech/fw-AC63_GP_MCU/blob/53fd6bc15600a4c06aa9932b1f1b7b66a2d54c29/sdk/bsp/AC632N/src/debug.c#L1130-L1134)
says SDTAP outranks the exception interrupt, but gives no way to route
an HMEM request to SDTAP.

The [AD17N guide §7.1](https://doc.zh-jieli.com/AD14/zh-cn/master/emu/emu_ad17n.html)
describes `reti` as the next instruction in a **misalignment** example.
Its raw log shows `rete = 0`, whereas the later discussion labels
`0x400b12e` as `rete`; the dump assigns that value to `rets`. This
is not evidence of a second saved PC for a bus fault.
The [AC82 guide](https://doc.zh-jieli.com/AC82/zh-cn/master/module_example/system/Generic%20Components/debug/index.html)
and AC63 §5.1.2.4 share a freed-buffer example that distinguishes CPU
and peripheral MMU errors by requester. They do not demonstrate retry.

## Which EMU_CON requests survived on WL82?

The [AC638N SDK definitions](https://github.com/Jieli-Tech/fw-AC63_GP_MCU/blob/53fd6bc15600a4c06aa9932b1f1b7b66a2d54c29/sdk/bsp/AC638N/src/debug.c#L62-L77)
name bits 29–31 as data cache, instruction cache and system error
enables. AD17N names 30 and 31 as cache and external errors. WL82's
`cpu/wl82/debug.c` marks all three message positions reserved.

Run `python3 verify_emu.py` in `monitor/`. For each direction we kept
CPU0's `0x0B` baseline, tested it alone, then added each of the 29
remaining bits individually. Readback before the access and in the
handler agreed in all 60 trials. The observed **additional** mask
was `0x001F0104` in both directions:

| Bits | Readback when requested | WL82 SDK message interpretation |
|---|---|---|
| 2 | Set | Divide by zero |
| 8 | Set | ETM watchpoint; comparator left unarmed here |
| 16–20 | Set | FPU invalid, infinity, tiny, huge, inexact |
| 4–7, 9–15, 21–31 | Clear | Reserved |

`EMU_MSG`, `RETE` and `RETX` stayed zero. All 30 loads reported
`DBG_MSG=0x80`, `RETI=site+16`; all 30 stores reported `0x200`,
`RETI=site+24` (byte offsets). The subsequent register changes and
independent SRAM write survived in every case. The crash record did
not change. This rules out a precision improvement from any *single
addition* tested, not combinations, changes to baseline bits or
write-only effects outside the observations.

## What other processor tools can establish

- Independent [FM-1 hardware tests](https://github.com/jvitkauskas/pi32v2-isa/blob/705af5ee5dc074e281ef0bc6e16976b4c97a6d3e/docs/GAPS.md#L78-L88)
  distinguish vector 0 debug events (`rete/rte`) from vector 1 delayed
  exceptions and vector 2 system calls. [Return instruction tests](https://github.com/jvitkauskas/pi32v2-isa/blob/705af5ee5dc074e281ef0bc6e16976b4c97a6d3e/docs/ISA.md#L202-L205)
  show `rtx` selects `retx`; that does not mean HMEM populates `retx`.
- [pi32v2 QEMU](https://github.com/ghhccghk/qemu-pi32v2/blob/066bb0a19299f1f62570355749c7da00b4531298/target/pi32v2/cpu.c#L313-L328)
  fills an identity mapping with RWX permissions. Its [csync](https://github.com/ghhccghk/qemu-pi32v2/blob/066bb0a19299f1f62570355749c7da00b4531298/target/pi32v2/translate.c#L712-L714)
  is a memory barrier. Neither models the FM-1's measured fault latency.
- [pskillen's emulator](https://github.com/pskillen/pi32v2-emu/blob/2b37a8b597b3b59105198cf8f7b0113fed985dfc/pi32v2_emu/emu.h#L107-L113)
  supports configurable two-byte translation entries, but passes an
  invalid access to a callback with the virtual address. That convenience
  is not evidence that a WL82 handler receives the address.
- [jieli-ida](https://github.com/donlon/jieli-ida/tree/59d6fabf0e5caa3f7d9a383e1b5594b0ff12c4ca)
  and the SDK listing tools can help reconstruct a *known* code path.
  Static decoding cannot recover arbitrary prior register contents.
