# Translation caches, CPU1 and the DCP copy engine

[Research index](README.md) · [MMU reference](MMU.md) · [Lab guide](experiments.md)

**A shared table does not mean a shared cached answer.** In these
experiments A is the original frame and B is the new frame. An *offline*
edit changes the table while HMEM is disabled. An *active* edit stores
to an in-range entry while HMEM is enabled with permission for the writer.
The tests serialize the accesses; they do not establish atomic updates
while another core or the copy engine is using the page.

| Observer | Evidence for separate state | What displaced a cached translation? |
|---|---|---|
| [CPU0](#reads-and-writes-can-disagree) | A load and store through one pointer can disagree. | Four other read pages or two other write pages, in the corresponding direction. |
| [CPU1](#two-cores-one-table) | Priming the other core reverses which one sees A. | [Same thresholds](#cpu1-eviction-thresholds); replacement order unknown. |
| [DCP](#hardware-copies-across-page-boundaries) | A second copy can use the old source and new destination. | [Same thresholds](#dcp-retains-translations-between-descriptors) across descriptors. |

For remapping, use the [tested active store](#how-to-refresh-both-paths).
The eviction distances describe the test traces, not a flush API.

## Stale translation or stale data?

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

## Reads and writes can disagree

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

## Measuring capacity and replacement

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

## How to refresh both paths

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

## Two cores, one table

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

### Can a bit select a private table?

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

### CPU1 eviction thresholds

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

## Hardware copies across page boundaries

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

### CPU0 and DCP can see different mappings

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

### DCP retains translations between descriptors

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

### A completion flag is not proof of a table write

[dcp_table.c](monitor/dcp_table.c) transferred one aligned word directly
to or from entries 704/705. With `PAGE_END=703`, DCP changed the word
from `19001900` to `1B001B00`. With limit 704 or 705, the **entire word**
remained unchanged. Reads returned the original value at all three limits.
All four HMEM modes gave the same results, including `0x31`. DCP reported
`0x8B` and final `DBG_MSG` was zero even for the ineffective writes.
Bit 4's CPU0 table-write behavior does not extend to DCP, and bit 5
did not grant DCP write access either.
