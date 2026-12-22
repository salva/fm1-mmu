# How the FM-1 memory management unit works

**JieLi AC791N / WL82 · CPU0, CPU1 and DCP · bench revision 2026-12-22**

The FM-1 can make two scattered pieces of internal SRAM look contiguous
to a program. It can also make two pointers refer to the same storage.
The hardware does this through a **second address range** starting at
`0x01D00000`. Software chooses which 128-byte piece of SRAM appears at
each position in that range. The original SRAM addresses still work.

The most important detail is what happens when software changes its mind.
**Changing the table in SRAM does not necessarily change where the next
access goes.** On this FM-1, a load through a pointer read the new page
while a store through that same pointer still modified the old one.
There is a [tested way to refresh both paths](#how-to-refresh-both-paths):
enable active table writes and store a halfword to an in-range entry.

This is an experimental reference, based on one instrument running
[MMU Lab 0.1.1](monitor/README.md), not a vendor specification. “Observed”
means measured on that instrument. The model below explains those results;
it does not assume the same behavior for instruction fetches or all
peripherals. [CPU1](#two-cores-one-table) and the
[DCP copy engine](#hardware-copies-across-page-boundaries) also translate
addresses, but can disagree with CPU0 after a table edit.

## 1. Three things to keep separate

| Name | What it is | Where it lives |
|---|---|---|
| **Frame** | A physical block of 128 bytes that holds data. | Main SRAM, `0x01C00000`–`0x01C7FFFF` |
| **Virtual page** | A 128-byte address range through which the CPU can access a frame. | HMEM window, `0x01D00000`–`0x01DFFFFF` |
| **Page table** | An array of 16-bit entries, one per virtual page, that selects the frame. | At the beginning of that same SRAM, starting at `0x01C00000` |

A fourth component, the **translation lookaside buffer** (TLB), remembers
recent translations. The SDK calls the SRAM reservation `TLB_SIZE`. This
document calls the large software-written array the *page table* and uses
*translation cache* or *TLB* for the smaller state that survives table edits.
That distinction is useful even though the hardware's internal implementation
is undocumented.

```text
CPU0 uses a direct pointer 0x01C4A1B4 ───────────────────────────┐
                                                               │
CPU0 uses a virtual pointer 0x01D00034                          │
                  │                                            │
                  ├── virtual page 0                           │
                  │     cached translation, or                 │
                  │     table[0] = 0x1943 → frame 0x943        │
                  │                         base 0x01C4A180    │
                  └── byte offset 0x34 ────────────────┐        │
                                                      ▼        ▼
                                           same SRAM word 0x01C4A1B4
```

The virtual window is 1 MiB wide. The SRAM range is only 512 KiB, and
the table, stacks, code and other allocations consume part of it. **There
is no extra megabyte of storage.** Different pages can select the same
frame. In the eviction tests four virtual pages selected the same scratch
word. Conversely, physical frames need not be adjacent for their virtual
pages to be adjacent.

## 2. What the hardware looks up

For an address `V` inside the window:

```text
relative address:    V - 0x01D00000

                     19                 7 6             0
                     +-------------------+---------------+
                     | virtual page (13) | offset (7)    |
                     +-------------------+---------------+

page index:          i = (V - 0x01D00000) >> 7
byte offset:         d = V & 0x7F
entry address:       0x01C00000 + 2*i
```

The **working entry format** for SRAM is:

```text
 15       13 12 11                                      0
 +----------+--+-----------------------------------------+
 | unknown  | V|            SRAM frame number            |
 +----------+--+-----------------------------------------+
```

| Bits | Meaning supported by the experiments |
|---|---|
| 11:0 | Frame number relative to `0x01C00000`, in units of 128 bytes. The encoding spans 4,096 frames; not all are free or individually tested. |
| 12 | Working valid bit, mask `0x1000`. An entry with this bit set worked. The same frame with no flag, or only bit 13, 14 or 15, caused a CPU0 MMU read fault. |
| 15:13 | All eight combinations with bit 12 set allowed CPU0 data reads and writes. None enabled instruction fetch. Other effects are unknown. |

For a **fresh lookup** of a valid entry `E`, the model predicts:

```text
physical address = 0x01C00000 + ((E & 0x0FFF) << 7) + d
```

The inverse, for an aligned internal SRAM frame base `P`, is
`E = 0x1000 | ((P - 0x01C00000) >> 7)`. This is an encoding rule, not
an allocator: the caller must already own the complete aligned frame.
The examples use native little-endian 16-bit table accesses.

### Worked example: why one more word can move a long way

Put `0x1943` in entry 0 and `0x1C3D` in entry 1. These point to frames
`0x943` and `0xC3D`, the two backing pages used in [remap.c](monitor/remap.c).

| CPU address | Page | Offset | Direct SRAM address |
|---|---:|---:|---|
| `0x01D00000` | 0 | `0x00` | `0x01C4A180` |
| `0x01D00034` | 0 | `0x34` | `0x01C4A1B4` |
| `0x01D0007C` | 0 | `0x7C` | `0x01C4A1FC` |
| `0x01D00080` | 1 | `0x00` | `0x01C61E80` |

At `+124` a 32-bit word occupies the last four bytes of page 0. The next
aligned word starts at `+128`: the offset wraps to zero and the hardware
uses **the next table entry**, not the next physical frame. Swapping the
entries and refreshing the translations reverses the order without moving
the two buffers. This is the basis of the A → B → A test below.

### Do entries carry read-only or execute permissions?

**No usable RO or X encoding was found with `CON=1`.** The attribute
number below is `entry >> 13`. Bit 12 stayed set. The data tests held
the physical frame at `0xA20` (`0x01C51000`); the fetch tests mapped
the frame containing a small compiled function instead.

| Bits 15:13 | Data entry | Read | Write | Virtual call |
|---|---|---|---|---|
| 000 | `1A20` | yes | yes | fetch fault |
| 001 | `3A20` | yes | yes | fetch fault |
| 010 | `5A20` | yes | yes | fetch fault |
| 011 | `7A20` | yes | yes | fetch fault |
| 100 | `9A20` | yes | yes | fetch fault |
| 101 | `BA20` | yes | yes | fetch fault |
| 110 | `DA20` | yes | yes | fetch fault |
| 111 | `FA20` | yes | yes | fetch fault |

[flags.c](monitor/flags.c) used a different virtual page for each case
(544–551 for reads, 552–559 for writes). It checked all 32 words before
any store, then verified the marker at byte offset 44 both virtually and
directly, and checked every other physical word. The entry remained
unchanged in memory after each test: no visible accessed or dirty bit
update. A preliminary run varying the frame from `0xA20` to `0xA27`
gave the same result. This does not establish that the upper bits are
available for software metadata in other modes or on other bus masters.

[fetch.c](monitor/fetch.c) first called a four-byte add-and-return
function directly in SRAM. It checked the same instruction word through
the virtual mapping and verified that the monitor's RAM program-counter
range included the virtual target before calling it. All eight attempts
reported `DBG_MSG=0x00080000` (CPU0 instruction bus invalid), **not**
`0x1000` (PC range violation) or `0x80` (MMU data read fault). Retained
PCs were target + 2. That does not prove any instruction retired.
Repeating attributes 0 and 7 with both neighboring pages mapped and
the PC range extended through the next page produced the same error.
All ten exceptions reset back to the monitor (counts 10–19).

The simplest explanation is that CPU0 data accesses can use HMEM but
instruction fetches cannot reach this window in the tested configuration.
That differs from a per-page execute-disable flag: no setting made the
same virtual code callable. Other control modes remain untested.

### Could a processor setting change the meaning of bits 15:13?

[attributes.c](monitor/attributes.c) holds the virtual page (600) and
physical frame (`0xA20`) fixed. It installs each of the eight patterns
using an active table write before switching to the requested mode.
Each case checks 32 words, changes word 11, checks the virtual and direct
results, and inspects the entry after both the reads and the store.

| Control varied | What actually changed | Result |
|---|---|---|
| `HMEM.CON` 1, `0x11`, `0x21`, `0x31` × CPU0 `EMU_CON` at `0x01EEF0D0` | All 16 combinations read back as requested. `EMU_CON` was `0x0B`, `0x0F`, `0x10B` or `0x10F` (SDK divide and watchpoint trap controls). | All 128 entry cases read and wrote the expected data. No visible entry updates. |
| `C0_CON` at `0x01EEE000`, bits 4–23 individually ORed into the initial value | Readback stayed `0x01000000`. | No observed effect. This does **not** test 20 confirmed CPU modes. |
| `DBG_EN` at `0x01EEE340`, requesting bits 7 and 9 separately and together | Readback stayed `0x003F0030` despite using the BSP debug write protocol. | The `DBG_MSG` CPU0 MMU status masks do not act as matching writable enables here. |

Bits 1 and 3 of the core controls participate in stopping/starting cores.
The low nibble and upper byte of `C0_CON` were excluded. The tests do
not cover arbitrary CPU states, instruction fetch in alternate modes,
or all possible combinations of processor flags.

The [replacement replay](monitor/policy.c) also gave the same ten
resident-page masks across all 32 combinations of HMEM mode and upper
entry pattern (42 observations each). There was no sign of pinning or
translation-cache bypass when all test pages carried the same pattern.
Mixed-priority pages and access latency remain untested.

### Do write ranges mask page permissions?

The monitor normally enables CPU0 write-limit slots 0 and 1 for stack
guards and 2 for the top of SRAM. Merely omitting a new range does not
disable these. [range_modes.c](monitor/range_modes.c) measured
`C0_WR_LIMIT_EN=7` at entry, with both CPU1 and peripheral enables zero.
It changed the CPU0 mask before enabling HMEM and checked it during
each trial. The tested word lies outside the monitor's protected ranges.

| CPU0 range mask | Correct virtual reads | Stores verified in physical RAM |
|---|---:|---:|
| `7` (baseline) | 96/96 | 64/64 |
| `0` (all ranges disabled) | 96/96 | 64/64 |
| `7` (restored) | 96/96 | 64/64 |

Each pass used page 1640, frame `0xA20`, bit 12 set, all eight upper
patterns and all four enabled HMEM modes. An active table edit refreshed
the mapping before each trial. Half the trials read before storing, half
stored first; every trial read back after the store. No fault, entry
change or restoration error occurred. Disabling the range enables at
runtime did not reveal an RO attribute. This does not test bit 12 clear,
overlapping ranges, or settings sampled only at processor startup.

Reproduce from `monitor/` with `python3 lab.py range_modes.c`. The
16 hexadecimal words are initial CPU0 and combined other enables,
three `(mask, reads, stores)` triples, trial count, errors, `DBG_MSG`,
restored CPU0 enable and restoration error. Two words mean the probe
declined to run because the starting state differed.

### Can a write range cover virtual pages?

**Yes, but the store reached SRAM even when the range fired.** The
SDK's `cpu/wl82/debug.c:914` uses inclusive low/high bounds and a
per-core enable mask for eight ranges. The monitor occupies slots 0–2.
[This probe](monitor/range_window.c) uses CPU0 slot 7 (`WR_LIMIT7_L`
`0x01EEE2DC`, `WR_LIMIT7_H` `0x01EEE29C`, bit 7 of `0x01EEE348`).
It verifies both bounds and mask `0x87` before issuing the store.

Pages 4095, 4096 and 4097 all map to `0x01C52000` via entry `0x1A40`.
Each trial reads then writes one word at offset 4 via the selected address.
All reads succeeded. The table shows CPU0 write-limit exceptions
(`DBG_MSG=0x2000`), not rejected stores.

| Inclusive range | Direct SRAM | VPN 4095 | VPN 4096 | VPN 4097 |
|---|---|---|---|---|
| `01D00000–01DFFFFF` (whole virtual window) | — | fault | fault | fault |
| `01D80000–01D8007F` (one virtual page) | — | — | fault | — |
| `01C52000–01C5207F` (physical frame) | fault | fault | fault | fault |

This is consistent with matching both the requested and translated
addresses. In all eight exception cases, after automatic reset, the
[host driver](monitor/range_window.py) read the **new** word `3377BB22`
instead of `55AA7711`, with both sentinels and the pre-store stage marker
intact (crash counts 27–34). That rules out using these ranges as
preventive RO protection for these stores. The [pager](#a-working-one-frame-pager)
subsequently verified the new word inside the handler and resumed without
replaying the store. With one slot per clean region, fragmentation matters.

Run `python3 range_window.py --acl` from `monitor/` for the 12 trials.
Expect resets; fault trials leave markers in scratch SRAM. The host
checks each new fault and reports retained data for comparison.

## 3. Registers and table size

The relevant registers are 32-bit memory-mapped words in the WL82 CPU
control block. No special CPU instruction was needed to enable the tested
mapping. Addresses come from the SDK's `asm/csfr.h`; [audit.py](audit.py)
checks the header layout with the pi32v2 compiler.

| Address | SDK field | Behavior |
|---|---|---|
| `0x01EE0300` | `JL_HMEM->CON` | Bit 0 enables translation. Bits 4 and 5 permit active table writes by CPU0 and CPU1 respectively. |
| `0x01EE0304` | `JL_HMEM->PAGE_END` | Inclusive highest virtual page index. Bits 0–12 retained writes; other bits read back zero in the [37 limit tests](monitor/README.md#monitor-011--hmem-measurements). |
| `0x01EEE244` | `corex2(0)->DBG_MSG` | Latched fault status. Read before clearing or reinitializing the debug hardware. |
| `0x01EEE340` | `corex2(0)->DBG_EN` | Debug enables, not the translation switch. The monitor reported `0x003F0030`. |
| `0x01EEE378`, `0x01EEE37C` | `PRP_MMU_ERR_WID`, `PRP_MMU_ERR_RID` | Peripheral write/read error IDs according to the SDK; not needed for successful DCP copies. |

With `N` virtual pages, use `PAGE_END = N - 1`. Thus **zero means one
page when enabled**, not “off”. With limit zero the word at `+124`
worked and `+128` faulted. With limit one, `+128` accessed the second
frame. Limit, entry validity and global enable are three distinct controls.

| `PAGE_END` | Pages | Table bytes | Virtual span |
|---:|---:|---:|---:|
| `0x0000` | 1 | 2 | 128 B |
| `0x0001` | 2 | 4 | 256 B |
| `0x0FFF` | 4,096 | 8 KiB | 512 KiB |
| `0x1FFF` | 8,192 | 16 KiB | 1 MiB |

The final entry starts at `0x01C03FFE`. The last virtual page starts at
`0x01DFFF80`. The full table occupies 128 SRAM frames, leaving at most
496 KiB of main SRAM before other uses. The table base worked as shown;
the public WL82 header exposes **no table relocation register**. This does
not prove that relocation is impossible.

The SDK's flash and SDRAM linker scripts reserve 8 and 16 KiB respectively
when `CONFIG_MMU_ENABLE` is **defined**, even as zero. They move the start
of normal SRAM allocations; they do not populate the table or enable HMEM.
The monitor tested the full range without external SDRAM. In the
[audited G1 build](README.md#reproduce-the-offline-audit), 8,180 of the
first 8,192 bytes already contain code or data. The monitor deliberately
keeps the first 16 KiB clear. A table cannot be inserted into G1 in place.

## 4. What changes when a mapping is edited

Think of a memory access as asking two questions: **which frame?** and
**what data is in that frame?** A translation cache remembers the answer
to the first question. This matters independently of the data cache.

1. The test read a virtual page mapped to A.
2. With translation disabled, it changed the entry to B and changed the
   marker in A. It synchronized and re-enabled translation.
3. The next load through the virtual address returned **A's new marker**.
   The data was current, but the choice of frame was stale.
4. After enough other virtual pages had been touched, the same load
   returned B's marker. Mapping it back repeated the effect.

This rules out merely re-reading the old data value. It is consistent
with cached translations surviving `CON=0`, table writes, `csync`, and
`CON=1`, even between separate uploads. `volatile` controls compiler
accesses. Neither it nor the observed synchronization sequence provides
a demonstrated TLB flush.

### Reads and writes can disagree

The strongest evidence is a store to virtual offset `+52` in the second
round of the swap. The virtual reads correctly selected B. The store
should have changed B's word to `0xCC000051`. Inspecting SRAM directly:

| Intervening accesses to other virtual pages | A at `+52` | B at `+52` |
|---|---|---|
| Four reads, no intervening writes | `0xCC000051` (wrong destination) | `0xBD00020D` (unchanged) |
| Four reads and four intervening writes | A's original marker | `0xCC000051` (expected destination) |

The observed thresholds were **four distinct intervening pages for loads**
and **two for stores** in the tested sequences. Three consecutive reads
were insufficient. Four worked at strides of 1, 2 and 4 pages. A single
read at stride 4 or 8 failed to displace the target. For stores, zero or
one intervening write failed; two, three and four passed. The intervening
addresses could alias one physical frame, so the count relates to virtual
pages, not simply the number of physical buffers.

Both paths consult the **same table** on a fresh lookup. They can remember
different versions of it. This is more state than a combinational address
translator, but does not require separate permissions or programmable
read/write destinations. A successful read is not proof that the next
write is safe.

### Measuring capacity and replacement

[residency.c](monitor/residency.c) first primes both paths on A. It then
touches 0–8 other virtual pages using only loads or only stores. With HMEM
off it changes the target entry to B. After re-enabling, a load and a
store reveal which paths still use A. The other pages alias one frame.

| Intervening traffic | First load selects B | First store selects B |
|---|---|---|
| Loads only | 4–8 other pages | Never through 8 |
| Stores only | Never through 8 | 2–8 other pages |

This held for strides 1, 2, 8, 32 and 64 pages. The result is not just
a count of elapsed memory operations: revisiting the target immediately
before the last intervening access kept it resident in these tests.

[policy.c](monitor/policy.c) measures simultaneous residency. Start cold,
touch the lettered pages in order, then change **one** entry with HMEM
off. An access using the old frame indicates a surviving translation.
Replay the whole trace separately for each candidate so one observation
cannot evict the next. Letters denote virtual pages, not physical frames.

| Path | Trace | Resident pages after trace |
|---|---|---|
| Read | ABCD | ABCD |
| Read | ABCDE | BCDE |
| Read | ABCDAE | ABDE |
| Read | ABCDBE, ABCDCE or ABCDDE | BCDE |
| Write | AB | AB |
| Write | ABC | BC |
| Write | ABAC | AC |
| Write | ABBC | BC |

The effective capacities are **four read translations and two write
translations**. The traces agreed at strides 1, 3 and 1,024 pages. The
read result `ABCDAE` distinguishes policies: FIFO would discard A, strict
LRU would discard B, but hardware discarded **C**. The write traces fit
two-entry LRU. These results constrain replacement without identifying
the circuit, associativity or exact algorithm. All four enabled `CON`
settings (`01`, `11`, `21`, `31` hex) gave the same baseline masks.

### How to refresh both paths

The key is **when the table store occurs**. With translation disabled,
the table is ordinary SRAM. With translation active, hardware treats
stores inside the table extent specially.

| `CON` | CPU0 direct halfword store to entry 64 with `PAGE_END=64` |
|---|---|
| `0x01` | Invalid write, `DBG_MSG=0x00200000`, even for unchanged data |
| `0x11` | Succeeds; changing A to B live refreshed both paths in 32/32 trials |
| `0x21` | Same invalid write as `0x01` |
| `0x31` | Same successful result as `0x11` |

With `CON=1`, reading entry 64 and writing entry 65 both succeeded.
This separates protection of the active **table** from permissions on
the **mapped data**. The same-value tests are in
[table_access.c](monitor/table_access.c). The failed writes reset the
monitor; they are excluded from the automated regression run.

For CPU0 with CPU1 held, interrupts masked, `PAGE_END` already set and
`CON=1`, the tested sequence is:

```c
/* h and table are volatile uint32_t* and volatile uint16_t* respectively.
   SYNC() emits pi32v2 csync with a compiler memory clobber. */
h[0] = 0x11;
SYNC();
table[i] = table[i];  /* i <= PAGE_END; a real volatile halfword store */
SYNC();
h[0] = 1;
SYNC();
```

For a live remap, store the new entry instead of the old one. In the
same-value test, stale translations were deliberately created *before*
the sequence. A store to entry 0 or 8191 with the full table active
refreshed unrelated targets. A read alone, or a store to 8191 with that
entry outside the active extent, did not. Repeating the victim traces
with the store inserted left **no observed stale victim** in 42 checks
per stride. This behaves like a global CPU0 translation flush; it does
not prove that all cores and bus masters are invalidated.

[control.c](monitor/control.c) also pulsed each bit 1–31 separately
with bit 0 clear and set, after editing the table while disabled. Only
bits 4 and 5 of those tested read back set. None of the pulses alone
refreshed either path. Bit 5 did not change the tested CPU0 capacity,
replacement or live-edit results. Readback cannot exclude write-only
commands or effects on other masters. The SDK uses `C0_CON`/`C1_CON`
bits 1 and 3 for core control, not as documented TLB controls; these
control-pulse experiments changed only HMEM registers and scratch RAM.

The follow-up `HOLD=1` test left the candidate bit requested during
the actual CPU0 loads and stores, rather than removing it before access.
For each base mode `0x01`, `0x11`, `0x21`, `0x31`, it ran one baseline
and 31 single-bit additions. All 128 trials read back the requested
value masked by **`0x00000031`**, both before priming A and after an
offline edit to B. The initial load and store reached A. The subsequent
load got A's updated marker and the store again reached A. No extra bit
forced a fresh lookup, prevented those accesses, changed the limit or
reported a fault. This does not exclude commands needing a sequence or
multiple unknown bits. `PAGE_END` is a separate word with a measured
readback mask of `0x00001FFF`.

### Two cores, one table

The permission is attached to the **writer of the table**, not to the
frame selected by the entry. This explains why bit 5 made no difference
to CPU0's data access tests.

| `CON` | CPU0 can write active entries | CPU1 can write active entries |
|---|---|---|
| `0x01` | No | No |
| `0x11` | Yes | No |
| `0x21` | No | Yes |
| `0x31` | Yes | Yes |

CPU1 changed entry 712 from `0x1900` to `0x1B00`, read it back, then
both processors used the new frame. With bit 5 clear, the CPU1 store
produced `DBG_MSG=0x00040000` (CPU1 invalid write, bit 18), distinct from
the CPU1 MMU write exception (bit 8). CPU0's equivalent illegal direct
table store raises bit 21. These controls do not make mapped data read-only.

The [dual-core probe](monitor/cpu1.c) starts CPU1 using the BSP's ROM
startup sequence and `fm1_cpu1.S` with private stacks in the experiment
slot. A direct SRAM mailbox orders the accesses. The CPU1 readiness
word is `CNUM+1`, observed as 2. The test restores the CPU1 entry word
in SRAM, clock divider and PC limits after startup and holds CPU1 again
before returning. No flash update is involved.

To distinguish a shared lookup from a shared cached answer, one core
first reads and writes virtual page 712 (`0x01D16400`) mapped to frame A.
CPU0 changes the entry to B, either with `CON=0` (offline) or with the
table active. Afterward CPU1 reads and writes the page, then CPU0 does
the same. Direct inspection identifies both store destinations.

| First access | Who changes the entry and how | CPU1 next read/write | CPU0 next read/write |
|---|---|---|---|
| CPU1 | CPU0 offline | A / A | B / B |
| CPU0 | CPU0 offline | B / B | A / A |
| CPU1 | CPU0 active (`0x11` during edit) | B / B | B / B |
| CPU0 | CPU1 active (`0x21` or `0x31`) | B / B | B / B |

In the first row CPU1 read `0xAA01` and wrote `0xC102` to A. CPU0 read
`0xBB01` and wrote `0xC002` to B. Reversing the priming core reversed the
destinations. An active write by either core refreshed the other core's
tested mapping. This demonstrates **independent translation state with
a common table**, not two independently programmable address spaces.
The accesses here were serialized; ordering of simultaneous edits is unknown.

#### Can a bit select a private table?

The [AC7912BB community manual](chinese-sources.md) suggests an 8 KiB
table per core. Job 6 tests that interpretation and a 4 KiB variant.
For a fresh virtual page `p` it installs three valid entries:

| Index from `0x01C00000` | Hypothetical table base for page `p` | Frame | Marker |
|---|---|---|---|
| `p` | `0x01C00000` | `0x01C48000` | `AA` |
| `p + 2048` | `0x01C01000` | `0x01C58000` | `BB` |
| `p + 4096` | `0x01C02000` | `0x01C52000` | `CC` |

CPU0 programs HMEM while CPU1 is running. Both load the same virtual
word, with no intervening edit. Each run uses pages 1024–1407 once
each, avoiding stale translations. For each of the four permission
modes, three inclusive limits (2047, 4095, 8191) and both core orders:

- 32 trials OR one `CON` bit into the mode (bit 0 is the baseline).
- 19 trials add one `PAGE_END` bit from 13 through 31.
- Eight trials vary entry bits 15:13 through every combination.
- Three trials set all unknown `CON` bits, all high `PAGE_END` bits,
  or both sets together with all three high entry bits.
- Two controls explicitly load `p + 2048` and `p + 4096` with limit 8191.

Both cores returned `AA` in **1,488 paired trials**, and the expected
`BB` or `CC` in **48 paired controls**. Readback matched masks `0x31`
and `0x1FFF`. Thus CPU1 can use the upper half as ordinary entries;
none of these settings selected it as a private table. This tests
data loads after CPU0 configuration, not CPU1-local configuration,
startup-latched options, arbitrary bit sequences or store-only routing.

#### CPU1 eviction thresholds

Job 5 runs the [same residency loop](monitor/residency.c) on CPU1 while
CPU0 waits in direct SRAM. CPU1 first writes the active target entry
under `0x21` to clear any previous translation. It then primes both
paths, touches 0–8 other virtual pages using only loads or only stores,
changes the target entry offline, and checks both the returned marker
and the physical store destination. Other pages all select a single
scratch frame. Each distance starts from a fresh trial.

| CPU1 intervening accesses | Next load uses new frame | Next store uses new frame |
|---|---|---|
| Loads only | 4–8 pages | Never through 8 |
| Stores only | Never through 8 | 2–8 pages |

The masks were `1F0/000` for loads and `000/1FC` for stores (read/write
outcomes, bit *n* denotes distance *n*). They matched at strides 1, 2,
8, 32 and 64 pages under both `CON=0x01` and `0x31`. A sixth sweep at
stride 1 revisited the target just before the last intervening access:
all masks then read zero. That revisit can reload an already evicted
mapping, so this control does not determine the replacement policy.
All 216 trials passed, including scratch and table restoration checks.
The **4-read / 2-write thresholds** match CPU0 and DCP; CPU1's exact
slot count and replacement order were not independently measured.

## 5. How the result was established

### Fixed address, different backing

The [verification driver](monitor/verify_map.py) ran the same three rounds
at page pairs 0/1, 4095/4096 and 8190/8191. They sample the beginning, the
512 KiB boundary and the end. In each round it seeded A and B through their
direct addresses, changed the order of the entries and read through the
same virtual pointer. The patterns changed every round:

| Round | Page order | Word at `+0` | Word at `+124` | Word at `+128` | Store at `+52` reached |
|---|---|---|---|---|---|
| 1 | A, B | `AC000100` | `AC00011F` | `BD000100` | A |
| 2 | B, A | `BD000200` | `BD00021F` | `AC000200` | B |
| 3 | A, B | `AC000300` | `AC00031F` | `BD000300` | A |

All nine checked stores went to their intended physical word using the
four-alias sequence. Other words and adjacent canaries matched. The test
restored the scratch data and affected table entries. This distinguishes
translation from simple copying, fixed mirroring or a permission check.

### Full-window read sweep and a reproducible discrepancy

[sweep.c](monitor/sweep.c) fills 512 scratch frames starting at `0x01C40000`
with distinct word markers. It checks all 32 aligned words of each of the
8,192 virtual pages, twice. For page `i` the two scratch frame indices are:

```text
pass 1: i mod 512
pass 2: 32 * floor(i / 512) + ((i + 17) mod 32)
```

The pair uniquely identifies `i`: the first gives the low nine bits and
the second contains the high four. A fixed alias between two virtual page
indices cannot satisfy both passes. Each run compares **524,288 words**.
This tests the virtual index range against 64 KiB of physical backing,
not every possible physical frame.

Two builds gave different results in [eight alternating pairs](monitor/compare_sweeps.py):

| Build | Runs with mismatches | Observed result per run |
|---|---:|---|
| Compact, 520 bytes | 8/8 | 32 mismatches; first at comparison `0x5EFE0` (zero-based) |
| Extra diagnostics, 632 bytes | 0/8 | All comparisons passed |

The compact build's first mismatch decodes to **pass 2, page `0xF7F`
(3967), offset 0, virtual address `0x01D7BF80`**. The expected table
entry is `0x18F0` at `0x01C01EFE`, selecting `0x01C47800`. Changing the
batch size from 32 to 16 or 64 pages, or the second-pass shift from 17
to 16 or 18, did not move the first mismatch in follow-up compact runs.
The latter changes which physical frame is expected.

The compact build captured the count and first index, **not the values or
last index**. We cannot conclude that all 32 errors were contiguous. The
diagnostic build records those details on error, but it never reproduced
the error. Both reported zero restoration errors, zero final HMEM registers
and clear final debug status. This is an unresolved build-dependent result,
not evidence of a permanently defective page. The next discriminating
test is to preserve the compact load loop and trace its returned words
independently of its comparison and counting code.

**Can instrumentation change cache behavior?** Yes. Accessing additional
virtual pages could evict translations without explicitly invalidating
them. Here, the extra virtual reread happens only *after* a mismatch,
so it cannot directly prevent the first one. Disassembly shows that the
instrumented build also adds four stack accesses between `cli` and `sti`
where the compact build has none, and moves the `frame` routine from
`0x01C201EE` to `0x01C2025E`. Those stack accesses are direct SRAM,
not HMEM page touches. The changed timing and instruction layout make
the builds different experiments; neither proves a TLB invalidation.

### Hardware copies across page boundaries

The **DCP** is a hardware copy engine. CPU0 supplies a descriptor; the
engine reads the source and writes the destination. The SDK's `cpu.a`
member `dma.c.o`, function `dma_copy`, uses `JL_DCP` (`0x41300` control,
`0x41304` descriptor address), not the `JL_DMA` priority registers.
[dcp.c](monitor/dcp.c) uses a 32-byte-aligned descriptor beginning with
four words: byte count, source, zero, destination. The descriptor itself
is in direct SRAM. This distinction matters: the tests establish
translation of **payload** addresses, not descriptor fetches.

Direct → direct, virtual → direct, direct → virtual and virtual → virtual
128-byte copies all worked. To distinguish translating just the starting
address from translating across pages, the next test made the source and
destination cross boundaries at **different points in one descriptor**:

| Bytes in transfer | Physical source | Physical destination |
|---|---|---|
| 0–63 | `0x01C48040` | `0x01C58020` |
| 64–95 | `0x01C4A000` | `0x01C58060` |
| 96–127 | `0x01C4A020` | `0x01C5A000` |

The source starts at virtual page 704 + 64 bytes, the destination at
page 706 + 32 bytes. Each next frame base is 8 KiB away. All 32 combinations
of the four HMEM modes and eight upper-bit patterns copied the expected
words, with neighboring words and entries unchanged. The engine can
therefore copy across fragmented SRAM using one contiguous virtual range.
This result concerns DCP only, not USB, audio or other DMA engines.

#### CPU0 and DCP can see different mappings

1. Prime CPU0's load and store translations on the first source and
   destination frames. Verify the store through the direct address.
2. Disable HMEM, change both entries to the second frames and re-enable
   **without** an active table store. Issue a DCP copy.
3. Check both physical destinations, then repeat the CPU0 load and store.

With both endpoints virtual, DCP copied the new source (`CAFE0000`) to
the new destination. CPU0 still read `ACED0000` from the old source and
its marker `12345678` landed in the old destination. Direct endpoint
controls and all four modes agreed. Thus DCP did not reuse CPU0's stale
translations. The repeated-transfer test below also shows that the DCP
path can retain its own stale answers.

An earlier build sometimes sent the CPU0 store to the new destination.
Changing address selection changed the generated code. The final driver
checks that the four endpoint variants differ **only in one selector
byte**. They agree on the stale CPU0 result. The cause of the earlier
build sensitivity remains unresolved.

#### DCP retains translations between descriptors

[dcp_repeat.c](monitor/dcp_repeat.c) issues two four-byte copies with
the same virtual endpoints. Initially the source selects A and the
destination X. The first transfer writes `AA00` to X. Next, change A's
contents to `AA01`, put `BB01` in B, clear both destinations, and repoint
the table to B and Y. Which word appears where identifies **two** decisions:

| Edit by CPU0 | X after second transfer | Y after second transfer |
|---|---|---|
| HMEM disabled | `AA01` | `0000` |
| Active table write under `0x11` | `0000` | `BB01` |

`AA01` is fresh data from the old frame, not the first payload replayed.
These results held under all four enabled HMEM modes, both with and
without returning the DCP control and descriptor registers to idle
between requests. Returning to idle is not a chip reset.

Extra transfers **before** the offline edit used different virtual pages
aliasing the same physical buffers. With distances 1, 2, 3, 4, 8, 16 and
32, direct-only copies never displaced either translation. Virtual
sources alone displaced the source at four pages, never the destination.
Virtual destinations alone displaced the destination at two, never the
source. Varying both gave the following:

| Other page pairs | Second copy |
|---|---|
| 1 | A → X |
| 2 or 3 | A → Y |
| 4, 8, 16 or 32 | B → Y |

The intermediate A → Y result separates read from write state. These
thresholds match CPU0's, but do not locate the cache in the DCP versus
a shared peripheral port or prove an exact physical entry count.

#### A completion flag is not proof of a table write

[dcp_table.c](monitor/dcp_table.c) transferred one aligned word directly
to or from entries 704/705. With `PAGE_END=703`, DCP changed the word
from `19001900` to `1B001B00`. With limit 704 or 705, the **entire word**
remained unchanged. Reads returned the original value at all three limits.
All four HMEM modes gave the same results, including `0x31`. DCP reported
`0x8B` and final `DBG_MSG` was zero even for the ineffective writes.
Bit 4's CPU0 table-write behavior does not extend to DCP, and bit 5
did not grant DCP write access either.

## 6. Faults and recovery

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

The default monitor handler records an exception and **resets**, rather than repairing
the entry and retrying the instruction. Nine fault resets returned to the
monitor. A deliberate stall also recovered via watchdog; the last crash
count did not advance. A retained crash may therefore describe an earlier
experiment. The reported PC can reflect deferred fault delivery; do not
take it as the failing virtual address. See [recovery notes](bench.md#recovery).

### Returning from an invalid page access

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

### What survives a delayed exception?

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

### Rearming the exception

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

### A working one-frame pager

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

## 7. Reading the experiments as a programming sequence

The following describes the controlled, single-core bench setup, not a
general-purpose live remapping API:

1. Keep the table, monitor code, stack and test frames in disjoint direct
   SRAM ranges. Start with `CON`, `PAGE_END` and `DBG_MSG` clear.
2. Save the original words. Fill known frames and install native halfword
   entries for the virtual pages the experiment will use.
3. Synchronize, mask interrupts briefly, set the inclusive limit, synchronize,
   write `CON=1`, then synchronize again.
4. Account for previously cached translations. In the original swap experiment,
   touch pages 6–9, all backed by a dedicated scratch frame, for both
   reads and writes. Compare markers at the beginning and boundary before
   the targeted store. The second variant instead performs the active
   table store above before any virtual access. Both passed all nine
   targeted stores with the same boundary and neighbor checks.
5. Synchronize, clear `CON`, synchronize, restore the limit, synchronize
   and re-enable interrupts. Check both direct physical destinations,
   neighbors and status. Restore the saved data and table and verify them.

Use the [monitor directory](monitor/) on the matching lab firmware:

```sh
python3 lab.py info          # check device and idle state
python3 lab.py hmem.c        # CON, PAGE_END, DBG_MSG
python3 verify_map.py        # checked A/B swaps and boot-region checksum
python3 verify_tlb.py        # 36 control, residency and replacement cases
python3 verify_attributes.py # 147 CPU control, replacement and DCP cases
python3 verify_dcp_cache.py  # 16 retention/refresh and 28 eviction cases
python3 flags.py --group 1 read 0 1 2 3 4 5 6 7
python3 flags.py --group 1 write 0 1 2 3 4 5 6 7
python3 lab.py sweep.c       # detailed read sweep
python3 compare_sweeps.py    # deliberately reproduces the discrepancy; exits 1 on mismatch
```

`verify_map.py` expects this instrument's boot CRC. The sweep's first
seven output words are comparison count, mismatch count, first bad index
(`FFFFFFFF` if none), restoration error count, final `CON`, `PAGE_END`
and `DBG_MSG`. The detailed build adds expected, actual, reread, direct
word, entry and last bad index. The test suite is specific to the monitor
memory layout. No bootloader modification is needed.

For CPU1 use [dual.py](monitor/dual.py), which also links the BSP startup
assembly. Start each trial on a fresh boot: after holding CPU1, releasing
it again did not reliably restart its entry code. `--reset` requests
a watchdog reboot before uploading the worker. `--acl` renews local
serial access after USB re-enumeration if needed.

```sh
python3 dual.py 1 1 --reset --acl     # CPU1 primes, CPU0 edits offline
python3 dual.py 2 1 --reset --acl     # CPU0 primes, CPU0 edits offline
python3 dual.py 4 1 --reset --acl     # CPU1 primes, CPU0 edits live
python3 dual.py 3 0x21 --reset --acl  # CPU0 primes, CPU1 edits live
python3 dual.py 5 1 --reset --acl     # CPU1 eviction distances
python3 dual.py 5 0x31 --reset --acl  # repeat with both table writers enabled
for mode in 1 0x11 0x21 0x31; do
    python3 dual.py 6 "$mode" --reset --acl || break  # shared vs private tables
done
```

Job 0 checks startup and shutdown. Job 3 with `0x01` or `0x11` is a
deliberate fault trial. The first negative tests left `DBG_EN` zero
after the CPU1 fault handler ran. The probe now waits for watchdog
recovery on a fault or failed restoration instead of returning to USB
with changed guards. Expect a nonzero exit; check for a new crash count
and `dbg=00040000`. The retained PC is in CPU1's worker.

To reproduce a single fetch trial from `monitor/`, select `ATTR` 0–7
and `PAD` 0 or 1. Expect a disconnect, nonzero exit and automatic
reconnection; compare the retained count against the previous record.

```sh
python3 lab.py crash
printf '#define ATTR 7\n#define PAD 1\n#include "fetch.c"\n' > build/x.c
python3 lab.py --acl build/x.c
```

## 8. What is still unknown

| Question | What the current evidence permits |
|---|---|
| Is there a dedicated invalidate instruction? | Unknown. A store to the active table with `CON=0x11` refreshed both CPU0 paths. A control toggle alone was insufficient. |
| Which masters translate? | Both cores and DCP translate data. Other peripherals, CPU1 fetch and CPU1 replacement order remain untested. |
| Can existing direct SRAM pointers be redirected? | The tested direct pointer stayed fixed. The proven mechanism is a separate virtual window. |
| What do the higher entry bits do? | No established permission, cache, external-memory or execute attributes. |
| Can a fault be resumed, or can tasks have separate address spaces? | CPU0 retries controlled accesses in the [pager](#a-working-one-frame-pager). General restart, address-space identifiers and per-task isolation remain unproven. |
| Is this ready for arbitrary remapping? | The read/write coherency issue and compact-sweep discrepancy remain open. |

The [Chinese sources and device survey](chinese-sources.md) compares
WL82 watch, amplifier, voice terminal and camera code, including USB
DMA measurements and a conflicting claim about separate tables. The
closest public allocator comparison is the [WL83 allocator](related.md). It
suggested the page size and table width, but its valid bit is 15, its
window starts at `0x00400000`, and it programs table bounds differently.
Those are **not WL82 settings**. For traceability see the [WL82 register
sources](hmem.md), [SDK revisions](history.md), [original bench log](bench.md)
and [memory map analysis](translation.md).
