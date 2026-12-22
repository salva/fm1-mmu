# CPU0 faults, delayed delivery and demand paging

[Research index](README.md) · [MMU reference](MMU.md) · [Lab guide](experiments.md)

Three decisions matter in a handler: **what failed, what already
happened, and where to resume**. The first comes from status registers.
For the other two, our pager relies on a known instruction and preserved
operands. Read the [retry comparison](#returning-from-an-invalid-page-access),
[timing experiment](#what-survives-a-delayed-exception) and
[rearm sequence](#rearming-the-exception) in order, or go straight to
the [pager](#a-working-one-frame-pager).

## Interpreting a snapshot

An out-of-range access and an invalid entry did **not** give the same
status. These are the observed CPU0 read cases, with the monitor's debug
configuration:

| Condition | `DBG_MSG` | Interpretation from the SDK |
|---|---:|---|
| HMEM disabled, read window base | `0x00100000` | CPU0 invalid read |
| HMEM enabled, address beyond `PAGE_END` | `0x00100000` | CPU0 invalid read |
| In range, tested entry missing bit 12 | `0x00000080` | CPU0 MMU read exception |
| Other candidate bases `0x00400000`, `0x01000000`, `0x01800000` | `0x00000010` | AXI invalid read |

The SDK names additional MMU status bits: peripheral read/write 1/3,
CPU1 read/write 6/8 and CPU0 read/write 7/9. `0x3CA` selects all six
status bits, **not** the invalid-bus cases above. The peripheral ID
registers do not establish that DMA uses the same translations. Hardware
write-range guards, PC limits and stack limits are separate mechanisms.

The SDK prints the peripheral write ID even for a write-limit error
(bit 2), so an ID by itself is not evidence of translation. The SDK's
`debug_init` and Felucca's `fm1_guard.h` clear debug state; a later reading
can lose earlier faults.

The default monitor handler records an exception and **resets**, rather than repairing
the entry and retrying the instruction. Nine fault resets returned to the
monitor. A deliberate stall also recovered via watchdog; the last crash
count did not advance. A retained crash may therefore describe an earlier
experiment. The reported PC can reflect deferred fault delivery; do not
take it as the failing virtual address. See [recovery notes](bench.md#recovery).

## Returning from an invalid page access

**CPU0 can recover repeatedly, but `rti` does not automatically retry.**
[retry.c](monitor/retry.c) temporarily replaces CPU0 exception vector 1
in SRAM (`0x01C7FE04`). The [wrapper](monitor/fault_frame.h) saves
`r0..r15`, `reti`, `rets` and `psr`; the C handler sees `reti` at
`f[16]`. The probe enables interrupts for the access. The handler
changes entry 1640 from `0x0A40` to `0x1A40` under `CON=0x11`, then
acknowledges the exception. No reboot is involved in normal recovery.

The test holds `0x01D33404` in `r0`. A two-byte load or store is
followed by `csync` and NOPs. In the verified build the instruction
was at `0x01C20188`, the following instruction at `0x01C2018A` and
saved `reti` at **`0x01C20198`** in all four cases. The handler saw
the initial physical word `0x12345678` every time.

| Invalid access | `DBG_MSG` | Keep `reti` | Set `reti` to the access label |
|---|---|---|---|
| `r2 = [r0]` | `0x80` | `r2` was zero, not the preloaded sentinel | returned `0x12345678` |
| `[r0] = r1` | `0x200` | physical word unchanged | physical word became `0x76543210` |

This directly tests a **store first** with bit 12 clear. Unlike a range
notification, this invalid store did not commit to the target frame.
The offset of 16 bytes is an observation, **not a rule for subtracting
from `reti`**. The accessors preserve the effective address and operands
and provide a known retry site. No general fault-address register, precise
instruction boundary or rollback of subsequent instructions is established.

## What survives a delayed exception?

**Later operations can commit.** [fault_state.c](monitor/fault_state.c)
uses a separate SRAM vector that saves `reti`, `rete`, `retx`, `rets`,
`psr` and all 16 GPRs. It samples four ETM branch trace slots before
the first C call. The handler inspects the saved registers and a scratch
word, acknowledges the fault and returns without repairing or retrying.
The test leaves a long NOP region before returning to the caller.

```asm
r2 = [r0]      ; invalid load (store variant: [r0] = r1)
               ; optionally csync and/or a variable number of NOPs
r0 = r1        ; destroy effective address
[r3] = r1      ; independent store to direct SRAM
r2 += 1        ; consumes failed load result
```

For the load at `0x01C20206` from `0x01D33404`, without padding after
the access, the handler found `r0=0x76543210`, the independent SRAM word
already changed from `0x11111111` to `0x76543210`, and `r2=1` (zero
plus one). With 32 intervening NOPs it found the original address in
`r0`, the original SRAM word and `r2=0`. For the invalid store the
target word remained unchanged but the following independent store
still committed at zero gap. These are measurements **inside** the
handler, not observations after `rti`.

| Access | Immediate barrier | Saved `reti` minus site | Largest tested NOP gap still showing the later SRAM write |
|---|---|---:|---:|
| Load | none | 16 bytes | 5 |
| Load | `csync` | 16 bytes | 4 |
| Store | none | 24 bytes | 8 (10 did not; 9 not tested) |
| Store | `csync` | 16 bytes | 4 |

Each row covers gaps 0–8, 10, 12, 16 and 32. The offsets were stable
within each row. Neither the offsets nor NOP counts are architectural
guarantees. In particular, `csync` did not stop subsequent operations.
The SDK counter enables (`DBG_CON` bits 0–2) read back in all seven
nonzero combinations and did not suppress the zero-gap side effects.
In [60 additional CPU0 trials](exception-sources.md#which-emu_con-requests-survived-on-wl82),
adding each clear `EMU_CON` bit individually to `0x0B` preserved the
zero-gap delays and side effects. Only bits 2, 8 and 16–20 read back
set in addition to the baseline. The [AC79 priority-7 mechanism](exception-sources.md#interrupt-priority-versus-fault-precision)
addresses interrupt masking; the manual makes no promise of instruction retry.

**Search for the original PC and virtual address.** `RETE` and `RETX`
were zero. `RETS` pointed back to the caller. Moving the faulting
instruction by 1, 7, 17 or 37 NOPs did not make an ETM slot track it.
The probe also sampled `SR04`, `SR07`–`SR10`, `PCRS`, `EMU_MSG`, ETM
control, the five `WP0` registers, core write-limit/AXI/peripheral MMU
error fields, memory-mapped return registers, `JL_DBG->WR_LIMIT_ID` and
`JL_SDR->DBG_ADR`. None identified the original address in this setup.
Watchpoint registers were sampled as configured, not armed for this test.
The [armed ETM follow-up](exception-sources.md#hardware-results) then
confirmed that a selected virtual range can be detected even on an
invalid lookup. It did not yield an exact access PC or address. See also
the [Chinese guide's example](exception-sources.md#what-reti-and-the-trace-actually-report)
of an exception delivered after a function call.

For each direction, accesses at offsets 4 and 124 of page 1640 with
no gap produced identical results across all three 16-word views.
Changing to page 3072 offset 4 or page 6145 offset 68 changed only
code locations or PC-related values, not a field tracking the requested
address. Each view is a separate replay, not an atomic 48-word sample.
The experiment does not rule out undocumented state or other modes.

Run `python3 verify_fault_state.py` from `monitor/` for 98 fault trials:
24 address/view cases, eight placement changes, 52 timing cases and
14 counter cases. All returned without resetting or changing the crash
record. The driver prints observations so timing differences remain visible.
View 0 reports cause, site, following PC, saved `reti/rete/retx/rets/psr`,
`r0`, `r2`, scratch word, target word and four trace slots.

## Rearming the exception

Clearing just `DBG_MSG` made it read zero, but `DBG_CON` bit 21 stayed
set. A second invalid access latched its status without reaching our
handler. A retained SRAM log distinguished this from a second handler
entry. A watchdog recovered those development trials. The SDK's
`cpu/wl82/debug.c:debug_msg_clear()` requests bits 17 and 18. Testing
both, then each separately, showed **bit 18 alone sufficed** for the
CPU0 read case; bit 17 alone did not. The working sequence with the
debug register lock initially closed is:

1. Write `0xE7` to `DBG_WR_EN` (`0x01EEE240`) to unlock.
2. OR `0x40000` into `DBG_CON` (`0x01EEE344`), `csync`.
3. Write the captured cause to `DBG_MSG_CLR` (`0x01EEE248`), `csync`.
4. Write `0xE7` again to relock, `csync`; restore registers and `rti`.

Bit 21 then read zero. The sequence also handled CPU0 stores and
range notifications. This does not assign a function to bit 17 or prove
the same protocol works for other masters.

## A working one-frame pager

The pager uses **write-limit slot 7**, not the ETM watchpoint. The
[range tests](mapping.md#can-a-write-range-cover-virtual-pages) showed
that a write notification arrives after the new value is visible. That
is exactly what dirty tracking needs. For comparison, the [armed ETM
tests](exception-sources.md#hardware-results) distinguish reads from
writes but do not recover an arbitrary pointer.

```text
absent -- load miss  --> copy in, arm range, retry load  --> clean
absent -- store miss --> copy in, mark dirty, retry store --> dirty
clean  -- first store --> mark dirty, disarm, no retry    --> dirty
```

When a page is resident, `evict()` first calls `watch(4)` to disable
slot 7 while preserving slots 0–2. It then clears the old entry,
synchronizes and saves the frame only if dirty. The range stays off
through copy-in. This matters even for clean pages: although the probe
watches a virtual page, a [physical-frame range](mapping.md#can-a-write-range-cover-virtual-pages)
could also match the handler's direct SRAM writes and raise `0x2000`.

[pager.c](monitor/pager.c) maps four 128-byte pages starting at
`0x01D34000` onto **one** frame at `0x01C52000`. A separate SRAM array
simulates backing storage; this demonstrates paging semantics, not an
increase in available RAM. CPU1 is held. Metadata, stack and handler
are outside the virtual window.

- A missing load evicts the resident page, copies in 128 bytes, maps
  the new page, arms virtual write range 7 and retries the load.
- A missing store follows the same path but starts dirty and retries
  without arming a range. A dirty eviction writes the frame back.
- On the first store to a clean resident page, `0x2000` fires. The
  handler verifies the new data directly in SRAM, marks the page dirty,
  disarms the range and **does not retry**. Subsequent stores run normally.

For example, the first load from page 1664 returns `0x1000` after
retry. The store of `0xABC000` at offset 4 marks it dirty. A second
store of `0xDEF000` at offset 124 does not trigger another notification.
The first store to page 1665 evicts page 1664 and writes back both
changes. Reading page 1664 again in the final pass checks their survival.

The four table slots start at `0x01C00D00`. The probe clears them
under `CON=0x11`, uses `PAGE_END=1667` and installs `0x1A40` for the
resident page. It recognizes the load or store by checking saved `reti`
against the corresponding assembly routine's address range. `r0` still
holds the address and `r1` the store value. Each routine leaves 128 NOPs
after `csync`, keeping the handler from having to infer a site from a
fixed byte displacement.

`python3 verify_pager.py` in `monitor/` runs the four return/retry
controls followed by three full pager runs on one USB connection.
Each run returned `6 2 2 4 0 0 0 0`: six load misses, two store misses,
two first-write notifications, four dirty writebacks, zero data errors,
zero debug status, zero debug control and zero restoration errors.
The final pass verified all 128 words, including untouched data and
the last word of each page. All **34 exceptions** returned without
a reset or change to the retained crash record.

**VM feasibility:** controlled data accessors work. Arbitrary compiled
pointer accesses remain unproven: the [state experiment](#what-survives-a-delayed-exception)
observed address loss, dependent arithmetic and a committed independent
store before handler inspection. Rewinding the PC alone cannot undo them. The NOPs
are a test margin, not a guaranteed latency bound. A general OS also
needs a policy for simultaneous faults, range exhaustion, backing I/O
and context switching. This prototype does not demand-page instructions.
