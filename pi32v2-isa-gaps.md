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
