# Mapping evidence: page selection, permissions and write ranges

[Research index](README.md) · [MMU reference](MMU.md) · [Lab guide](experiments.md)

The first experiment asks whether a fixed pointer can select different
storage. The second asks whether **every index** works. The last three
questions concern access rights: what a valid entry permits, whether CPU
settings change that, and whether a separate range detector can stop a store.

[Remapping](#fixed-address-different-backing) · [Sweep discrepancy](#full-window-read-sweep-and-a-reproducible-discrepancy) · [Entry bits](#do-entries-carry-read-only-or-execute-permissions) · [Range controls](#do-write-ranges-mask-page-permissions) · [Range matches](#can-a-write-range-cover-virtual-pages)

In the swap test, A and B are the two [worked example frames](MMU.md#worked-example-crossing-a-page-boundary),
`0x01C4A180` and `0x01C61E80` in [remap.c](monitor/remap.c).
VPN means virtual page number. A fault means the CPU reported an event;
direct inspection of the frame tells us whether a store took effect.

## Fixed address, different backing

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
The [active-store variant](coherence.md#how-to-refresh-both-paths)
passed the same nine stores without relying on eviction.

## Full-window read sweep and a reproducible discrepancy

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

## Do entries carry read-only or execute permissions?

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

## Could a processor setting change the meaning of bits 15:13?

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

## Do write ranges mask page permissions?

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

## Can a write range cover virtual pages?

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
preventive RO protection for these stores. The [pager](faults.md#a-working-one-frame-pager)
subsequently verified the new word inside the handler and resumed without
replaying the store. With one slot per clean region, fragmentation matters.

Run `python3 range_window.py --acl` from `monitor/` for the 12 trials.
Expect resets; fault trials leave markers in scratch SRAM. The host
checks each new fault and reports retained data for comparison.
