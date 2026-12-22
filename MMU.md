# How the FM-1 memory management unit works

**M-VAVE FM-1 · JieLi AC791N / WL82 · HMEM data translation**

HMEM gives CPU0, CPU1 and the DCP copy engine a second way to address
internal SRAM. It maps **128-byte virtual pages** to **128-byte physical
frames**. Consecutive pages can refer to scattered frames, and several
pages can refer to the same frame. Direct SRAM pointers still work.

Two rules matter most:

1. **Refresh translations when editing the table.** A load and a store
   through the same pointer can otherwise reach different frames.
2. **A missing page does not stop execution at the access.** Later
   instructions can change registers and memory before the handler runs.

[Address space](#address-space) · [Translation](#address-translation) · [Registers](#registers-and-table-size) · [Remapping](#changing-a-mapping) · [Access rights](#access-rights-and-monitoring) · [Faults](#faults-and-recovery) · [Paging](#demand-paging)

## Address space

| Name | What it is | Where it lives |
|---|---|---|
| **Frame** | A physical block of 128 bytes that holds data. | Main SRAM, `0x01C00000`–`0x01C7FFFF` |
| **Virtual page** | A 128-byte address range through which the CPU can access a frame. | HMEM window, `0x01D00000`–`0x01DFFFFF` |
| **Page table** | An array of 16-bit entries, one per virtual page, that selects the frame. | At the beginning of that same SRAM, starting at `0x01C00000` |

The virtual window provides 1 MiB of **addresses**, not additional
storage. Main SRAM contains 512 KiB, including the table, code, stacks
and other allocations. A frame remains accessible at its direct address
when its virtual mapping changes.

The **page table** is the array software writes in SRAM. The
**translation cache** (TLB) remembers recent page-to-frame choices.
The linker name `TLB_SIZE` refers to space for the array, not the
capacity of the translation cache.

## Address translation

For a virtual address `V`, first check that translation is enabled and
the page index does not exceed `PAGE_END`. A fresh lookup reads a
little-endian halfword at the entry address:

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

### Page table entry

```text
 15       13 12 11                                      0
 +----------+--+-----------------------------------------+
 | unknown  | V|            SRAM frame number            |
 +----------+--+-----------------------------------------+
```

| Bits | Meaning |
|---|---|
| 11:0 | SRAM frame number relative to `0x01C00000`. There are 4,096 possible frame numbers. |
| 12 | Valid bit (`0x1000`) for the SRAM format. Use a zero entry for an absent page. |
| 15:13 | Unknown. Leave clear. They provide no known read-only or execute permission. |

For a valid entry `E`, the frame changes but the low seven address bits
pass through unchanged:

```text
physical address = 0x01C00000 + ((E & 0x0FFF) << 7) + d
```

The inverse, for an aligned internal SRAM frame base `P`, is
`E = 0x1000 | ((P - 0x01C00000) >> 7)`. This is an encoding rule, not
an allocator: the caller must already own the complete aligned frame.
The examples use native little-endian 16-bit table accesses.

### Worked example: crossing a page boundary

Take two consecutive entries, `0x1943` and `0x1C3D`. The first selects
frame `0x943`, the second frame `0xC3D`.

```text
0x01D00034 → page 0, offset 0x34 → entry 0x1943
                                  → 0x01C00000 + (0x943 << 7) + 0x34
                                  → 0x01C4A1B4
```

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
the buffers.

## Registers and table size

Both HMEM registers are 32-bit memory-mapped words.

| Register | Address | Fields |
|---|---|---|
| `HMEM.CON` | `0x01EE0300` | Bit 0 enables translation. Bits 4 and 5 authorize CPU0 and CPU1 respectively to write the active table. Readback mask `0x31`. |
| `HMEM.PAGE_END` | `0x01EE0304` | Bits 12:0 hold the inclusive last virtual page index. Readback mask `0x1FFF`. |

Set `PAGE_END = N - 1` for `N` pages. **Zero means one page** when
enabled: the word at byte offset 124 fits, the word at 128 does not.
Clear `CON` to disable translation.

For initial setup, reserve the direct SRAM first. Initialize every
entry in the intended extent, using zero for unused slots. With other
users idle, synchronize, write `PAGE_END`, synchronize, set `CON=1`
and synchronize again. Before the first virtual access, [refresh any
previously cached mappings](#how-to-refresh-both-paths).

| `PAGE_END` | Pages | Table bytes | Virtual span |
|---:|---:|---:|---:|
| `0x0000` | 1 | 2 | 128 B |
| `0x0001` | 2 | 4 | 256 B |
| `0x0FFF` | 4,096 | 8 KiB | 512 KiB |
| `0x1FFF` | 8,192 | 16 KiB | 1 MiB |

The final entry starts at `0x01C03FFE`. The last virtual page starts at
`0x01DFFF80`. The full table occupies 128 SRAM frames, leaving at most
496 KiB of main SRAM before other uses. Reserve the table from
`0x01C00000` through `0x01C00000 + 2*N - 1` inclusive, separate from
data frames. No table relocation control is known.

The WL82 linker scripts reserve 8 KiB for flash execution or 16 KiB
for SDRAM execution when `CONFIG_MMU_ENABLE` is **defined**, even as
zero. The reservation neither initializes the entries nor turns on
translation. A 16 KiB table does not require external SDRAM.
**The 1 MiB span is an address limit, not a reliability guarantee.**
Full-window reads can produce build-dependent mismatches. Verify the
entire range with the target firmware build before relying on it.

### Two cores, one table

The two CPUs share the table. The write permissions below apply to the
**entries themselves**, not to the data those entries map.

| `CON` | CPU0 can write active entries | CPU1 can write active entries |
|---|---|---|
| `0x01` | No | No |
| `0x11` | Yes | No |
| `0x21` | No | Yes |
| `0x31` | Yes | Yes |

An entry above `PAGE_END` lies outside the active table. With
translation disabled the table is ordinary SRAM. Neither CPU permission
bit gives DCP permission to update the active table.

## Changing a mapping

An **offline edit** changes the table while HMEM is off. Clearing
`CON`, writing an entry, executing `csync` and enabling HMEM again can
leave an old translation in use. The data in the old frame can be
perfectly current; it is the **choice of frame** that is stale.

CPU0, CPU1 and DCP can each retain a different choice. Reads and writes
also retain translations independently. For example, after a change
from A to B, a load can return B's data while the next store updates A.

### How to refresh both paths

Use an **active edit**: issue a real halfword store to an in-range
entry while translation and the writer's permission are enabled.
For CPU0, start with `CON=1`, CPU1 held, interrupts masked, other users
idle and `i <= PAGE_END`. Here `h[0]` is `HMEM.CON`.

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

To change the mapping, write the new entry instead of the old one.
To refresh an existing mapping, the volatile self-assignment is
intentional. A read alone, a control toggle or a write outside the
active table cannot substitute for the store.

An active store can refresh unrelated translations as well as the
edited page. An edit by either CPU can refresh the other CPU's mapping;
a CPU0 edit can also refresh DCP's source and destination. There is no
known atomicity guarantee for concurrent users. Serialize access and
finish outstanding copies before reusing a frame.

### Translation cache behavior

| User | Other distinct read pages to displace a read | Other distinct write pages to displace a write |
|---|---:|---:|
| CPU0 | 4 | 2 |
| CPU1 | 4 | 2 |
| DCP | 4 source pages | 2 destination pages |

These are eviction distances for distinct intervening pages, not a
general invalidation rule. Different virtual pages can count separately
even if they share one frame. Reads alone need not displace a write,
or vice versa. Revisiting the target changes the outcome. CPU0 read
replacement is neither strict FIFO nor strict LRU.

### Hardware copies across page boundaries

DCP can copy between direct and virtual buffers in either direction,
including virtual to virtual. Source and destination can cross page
boundaries at different offsets in one transfer. Keep the descriptor
in direct SRAM. A completed copy does not imply that a write overlapping
the active page table took effect. DCP behavior does not establish
support for USB, audio or other DMA engines.

## Access rights and monitoring

Valid SRAM entries allow CPU0 data reads and writes with any value
of bits 15:13. No hardware-maintained accessed or dirty flag is known.
CPU0 instruction fetch through this window faults with `CON=1` for
all eight patterns. Keep executable code outside the window.

| Mechanism | Capacity | What it reports |
|---|---|---|
| Write limits | Eight address ranges with separate enable masks | CPU0 stores can match the virtual address or the physical frame. The new data can already be visible. |
| ETM data watchpoint | One per core | Reads, writes or both, with address and value bounds. CPU0 matches the issued virtual address even on a missing page. |
| Instruction breakpoints | Four per core | Execution at selected code addresses, separate from data monitoring. |

The watchpoint can identify a selected range, not the exact accessed
byte within it. `WP0_PC` is not a reliable faulting PC in this mode.
A write limit is useful for tracking dirty pages, not enforcing
read-only memory.

### CPU0 watchpoint registers

| Address | Field | Function |
|---|---|---|
| `0x01EEF0D0` / `0x01EEF0D4` | `EMU_CON` / `EMU_MSG` | Bit 8 enables / reports a watchpoint match. |
| `0x01EEF1C0` | `ETM_CON` | Bit 0 enables branch tracing. Bits 11:9 select watch mode: 2 read, 3 write, 4 both. |
| `0x01EEF1D4` / `0x01EEF1D8` | `WP0_ADRH` / `WP0_ADRL` | High / low address bounds |
| `0x01EEF1DC` / `0x01EEF1E0` | `WP0_DATH` / `WP0_DATL` | High / low data bounds |
| `0x01EEF1E4` | `WP0_PC` | No reliable access PC in these modes |

Clear the mode field before writing the bounds. With the address in
range, `ETM_CON` bit 8 clear selects values inside the data range;
set selects values outside it. Set the mode last. Signedness and exact
endpoint behavior are unspecified.

## Faults and recovery

Read `DBG_MSG` at `0x01EEE244` before clearing it. The mask `0x3CA`
selects MMU status for peripheral reads/writes (bits 1/3), CPU1 (6/8)
and CPU0 (7/9). It is not an enable value for `DBG_EN` at `0x01EEE340`.
Peripheral write and read IDs are at `0x01EEE378` and `0x01EEE37C`;
an ID alone does not identify a translation fault.

| CPU0 event unless noted | `DBG_MSG` | Meaning |
|---|---|---|
| Invalid AXI read | `0x10` | Bus error, distinct from a missing page |
| Invalid in-range load | `0x80` | Load returns zero |
| Invalid in-range store | `0x200` | Store to the selected frame is suppressed |
| PC range violation | `0x1000` | Execution range check |
| Write-limit notification | `0x2000` | Store can already have committed |
| CPU1 unauthorized active table write | `0x40000` | CPU1 invalid write |
| Virtual instruction fetch | `0x80000` | Instruction bus invalid |
| Window read while disabled or above limit | `0x100000` | Invalid read, not an invalid entry |
| CPU0 unauthorized active table write | `0x200000` | CPU0 invalid write |

An ETM match sets `EMU_MSG` bit 8 (`0x100`), separate from `DBG_MSG`.
Both an ETM match and a missing-page cause can be present at once.

### What survives a delayed exception?

CPU0 exception vector 1 is at `0x01C7FE04`. `RETI` identifies where
execution resumes, **not necessarily the instruction responsible**.
The CPU can overwrite the address register, use zero from a failed
load and complete a later independent store before handler entry.
`csync` does not prevent these side effects. There is no fixed
displacement to subtract from `RETI`, and no known source of the
original virtual address or access PC in `RETE`, `RETX` or the branch
trace. Branch history records changes of control flow, not every access.

### Rearming the exception

Clearing `DBG_MSG` alone can leave `DBG_CON` bit 21 set and prevent
delivery of the next exception. For CPU0 with the debug lock initially
closed, save the cause and service it, then:

1. Write `0xE7` to `DBG_WR_EN` (`0x01EEE240`) to unlock.
2. OR `0x40000` into `DBG_CON` (`0x01EEE344`), `csync`.
3. Write the captured cause to `DBG_MSG_CLR` (`0x01EEE248`), `csync`.
4. Write `0xE7` again to relock, `csync`; restore registers and `rti`.

## Demand paging

Mapping a missing page and returning with `rti` does not repeat the
access. A recoverable accessor must preserve the address, store operand
and retry location, and avoid irreversible work before delivery.

### A working one-frame pager

Four virtual pages starting at `0x01D34000` can share one resident
frame at `0x01C52000`. The table contains `0x1A40` for the resident
page and zero for absent pages. Each page has a separate 128-byte
backing buffer. Keep the handler, stack, metadata and buffers in direct
SRAM. This arrangement demonstrates replacement without adding capacity.

On either kind of miss, **disarm the old page's write range first**,
even if the page is clean. A range covering the physical frame can
otherwise report the handler's own copy as a `0x2000` write. Invalidate
the old entry, write back the frame only if dirty, then copy in the
requested page and install its mapping with an active table store.

| Event | Handler action before returning | Resume at |
|---|---|---|
| Missing load | Arm a write range on the newly mapped clean page | Load instruction |
| Missing store | Mark the new page dirty and leave the range disarmed | Store instruction |
| First store to a clean page | Confirm the committed value, mark dirty, disarm the range | Saved `RETI`; **do not repeat the store** |

This works for controlled data accessors. Transparent paging of arbitrary
compiled code would also require reconstructing lost operands and
handling later side effects. Rewinding the PC alone cannot do that.
