# pi32v2 ISA gaps on the FM-1

Baseline: [upstream 705af5e](https://github.com/jvitkauskas/pi32v2-isa/tree/705af5ee5dc074e281ef0bc6e16976b4c97a6d3e).
Compare `docs/GAPS.md` and `docs/ISA.md` with the instruction table,
models and dated `hw/` records before treating a question as open.
The [SRAM monitor](monitor/README.md) runs on a separate AC791N unit
(JEDEC `b36014`, firmware `FM-1_472000101`, boot CRC32 `24495288`).

## Addressing and saturation

The [first two probes](isa-edges.md) discriminate PC+2 from PC+6 and
exercise both lanes of signed and unsigned saturating multiply-add.
The four-byte register form rounds its end down. A model shared with
the six-byte immediate form must account for instruction length.

## CPU0 captures

[Raw records](monitor/isa-cpu0.jsonl) are ordered `[case, hex words]`
pairs. The [generator](monitor/isa_cases.py) checks the monitor state and
boot CRC before each SRAM upload. From `monitor/` with Bash:

```sh
python3 isa_cases.py cc{0,1} push{0,4} rep{0,1,2,3,31,32,33,63,64} copex{15,15,0,0,1,14,16,31,15}
```

Unused output words are zero. The sequence matters for `copex`.

### Carry and stack

For initial PSR 0, 2, 13 and 15, triples record PSR after `cc = bit`
and two fall-through markers (`ifcs`, `ifcc`). Clearing gives PSR
0, 0, 13, 13 and markers 1, 0; setting gives 2, 2, 15, 15 and
markers 0, 1. Thus `cc` is carry, PSR bit 1. This agrees with the
upstream `cc.set` entry despite the pending text in ISA §2.

`push0` and `push4` differ in opcode bit 2 (plain versus `.c`).
Each group records SP before/after, live PSR and the first two stack
words. Both variants consume 8, 12 and 8 bytes respectively for
`{r1-r0}`, `{rets,r1-r0}` and `{psr,rets}`. Both GPR cases preserve
PSR 15 and store `11223344 55667788` first. The special mask stores
`01c20016 0000000f` and clears live PSR. No distinction in these
observables; the third word of the 12-byte push was not sampled.

### Register repeat

The first two words count increments and report the residual count.
Inputs 0, 1, 2, 3 and 31 give exactly that many increments and zero
remaining. Inputs 32, 33, 63 and 64 give `(1,31)`, `(2,31)`,
`(32,31)` and `(1,63)`. This independently matches upstream
[groups 4–5](https://github.com/jvitkauskas/pi32v2-isa/tree/705af5ee5dc074e281ef0bc6e16976b4c97a6d3e/hw/fm1-2026-11-15-excprobe):
one register `rep` need not exhaust the count.

### `copex.ppi` history

Each case issues one unrecorded prefix (mode in the case name), then
eight mode-15 targets. Each issue starts with `r4/r5=10000000/08000000`,
`r0/r1=13579bdf/12569ade`, PSR 15 and is followed by 32 nops.
Read each target as a pair `(r0,r1)`:

| Symbol | Hex pair |
|---|---|
| A | `0d402406 06a01200` |
| B | `0d402412 06a0121a` |
| C | `0d4023fe 06a011ec` |
| D | `0d40240a 06a01206` |
| E | `0e605f2a 08a904cd` |

Consecutive prefix-15 batches gave `AAAABCBC` then `CBCBCBCB`.
Both prefix-0 batches and the prefix-16 batch gave `DDDDCBCB`.
Prefixes 1, 14, 31 and the final 15 gave `EDCBCBCB`, `CBCBCBCB`,
`BCBCBCBC` and `CBCBCBCB`. Even identical consecutive mode-15
operations with restored explicit operands can alternate. This does
not identify a reset command, internal state size or numerical rule.

## Control-flow baseline and remaining work

The next `mode0` control timed out. Its original setup pushed
`{rets,retx,rete,reti}`, assigned four SRAM targets, sampled the banks,
used `nop`, then was meant to restore the saved registers with a pop.
There was no result, so even reaching `nop` is unconfirmed. No `callns`
case ran. Watchdog recovery returned no reply; a USB reset failed and
the port stopped enumerating. The revised generator saves the return
registers in GPRs instead. Test read-only `special` separately first.
Nested blocks and [vector-1 captures](monitor/isa_trap.h) are staged,
not observations.

Upstream [CPU1](https://github.com/jvitkauskas/pi32v2-isa/blob/705af5ee5dc074e281ef0bc6e16976b4c97a6d3e/docs/CPU1.md)
already reports CNUM 1 on the worker versus 0 on CPU0.
[App4](https://github.com/jvitkauskas/pi32v2-isa/tree/705af5ee5dc074e281ef0bc6e16976b4c97a6d3e/hw/fm1-2026-10-24-app4)
found no blocking WFE receiver. A return alone cannot demonstrate
delivery. For lock ownership, separate recursive acquisition from
non-owner release and use a peer progress marker. For ordering, keep
handshake fences outside the measured store/load pair; absence of a
weak outcome in finite trials cannot prove a barrier guarantee.

## After reconnect: 64 more captures

[Raw records](monitor/isa-resume.jsonl). The boot CRC matched before
and after. The power cycle left no valid retained crash record.
From `monitor/`, with `FM1_BSP` pointing to the Felucca BSP:

```sh
python3 isa_cases.py special unaligned btbclr pairalu
python3 isa_cases.py mul{e970,e9f0,ec70}{0,1} ve53{8,9,a,b,c,d}_{4,14} bff{04,0e,24,2e,44,4e} fff{44,45,46,47,4e}
python3 isa_cases.py {ifif,ifrep,repif,reprep}{0,1}{0,1}
python3 isa_cases.py peer
# Before each independent CPU1 run, use lab.py watchdog.c --acl and
# confirm "Monitor ready" (the deliberate disconnect returns status 1).
python3 isa_cases.py recursive
# Repeat recursive after another watchdog restart.
python3 isa_cases.py mode{0..7} alu1c00 aludc00 inner0 inner1
```

### Vector 1

The temporary handler records site, hits, EMU_MSG, saved RETI minus
site, r0..r5, a DSP register, two scratch words, final DBG_MSG,
EMU_MSG and vector mismatch. Without a hit the snapshot is empty.
The handler redirects to the landing pad after a run of increments.
The +1 unaligned load delivered cause 1 with the aligned word already
in r0. `btbclr` gave cause 2. Both saved site+16.

All six `mem2.hh.i` forms (aligned distinct pointers, zero strides),
12 unnamed vector compares (selectors 4 and 14), six unnamed integer
branches and five floating branches gave **one illegal instruction
exception**, EMU_MSG 2. The 4/6-byte instructions saved site+18/+20
respectively, with seven increments completed. All 29 returned with
both causes clear and the vector restored. This identifies the trap
under application handling, not the cause of every historical reset.

### Blocks and issue

The suffix gives inputs a,b; outputs count three successive increments.
`inner0/1` confirm the standalone b==0 predicate. For the precise
openers in `cases()` (halfwords in hex):

| Case | Openers | Counts |
|---|---|---|
| ifif | e830 4000, e831 0000 | `a==0, 1, 1` regardless of b |
| ifrep | e830 4000, 8200 | `3,1,1` if a=0, else `2,1,1` |
| repif | 8120, e831 0000 | `2,1,1` if b=0, else `0,1,1` |
| reprep | 8120, 8200 | `4,2,1` |

These are not ordinary structured nesting rules. The two ALU words
`1c00 8119` take `(11,0)` to `(22,1)`; `dc00 8119` gives `(22,0)`.
The separate `pairalu` vector check saw no exception. This does not
generalize to all slot-B operations.

### Mode and register controls

The GPR-save version succeeded. In words 0–6 and 8–14, generic
sr4, cnum, uspn, sspn, icfgn and icfgs read zero and icfg read
`043f0500` throughout. Word 7 was 5 for nop, 0..3 for `callns r0..r3`
(rets, reti, retx, rete respectively), 0 for rtss, 1 for rtns and 5
for gotoss 0. Target 4 (named GPR) was never selected. Zero displacement
cannot distinguish fall-through from a taken transfer. No evidence
here identifies a hidden privilege transition or the role of sr4.

### CPU1

[Worker](monitor/isa_peer.h) uses job 7 of the existing startup and
restoration harness. Words 2–3 report CNUM 0 and 1; CPU1 completed
128 consecutive WFE instructions without an explicit peer event.
No inference about event consumption follows. Words 4–5 count both-zero
observations in 1,000 SRAM store/load exchanges per variant: zero
with and without an intervening `csync` in each run. CPU0 publishes
the request first and CPU1 synchronizes on receipt, so this is not
a proof of ordering.

Words 6–8 encode complete (4), early completion (2), and observed
marker (1). CPU0 changes 1 to 0 before its `lockclr` after a
48,000-tick window unless CPU1 already completed. With CPU0 holding
the lock, CPU1's `lockset` waits (4); adding a CPU1 `lockclr` before
acquisition lets it finish early and see 1 (7). An initial CPU0 double
acquire disconnected without a result. Moving both acquisitions to
CPU1 allows CPU0 to observe the first acquisition and issue the release.
The second acquisition waits (4). Both independent recursive runs
returned `4,7,4`, command 2004 complete and no restoration errors.
Use balanced nonrecursive locking; hardware did not enforce ownership.
