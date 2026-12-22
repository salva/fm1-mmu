# CPU0 HMEM bench results — 2026-12-22

[Research index](README.md) · [MMU reference](MMU.md) · [Lab guide](experiments.md)

**Initial CPU0 log.** For later CPU1, DCP and handler results see [coherence](coherence.md) and [fault recovery](faults.md).

One G1 FM-1, JEDEC `b36014`, [monitor](monitor/README.md) `FM-1_472000101`.
Only volatile experiments in this session. No bootloader or application
update. Before and after: boot-region CRC32 `24495288`.

## Mapping that worked

For aligned internal SRAM `p` and virtual page `i`:

```
uint16_t entry = 0x1000 | ((p - 0x01c00000) >> 7);
entry address  = 0x01c00000 + 2*i
virtual byte   = 0x01d00000 + 128*i + offset   (0 <= offset < 128)
```

`HMEM.PAGE_END` (`0x01ee0304`) is the inclusive highest page index.
Set the limit before setting `HMEM.CON` (`0x01ee0300`) to 1. See
[remap.c](monitor/remap.c) for ordering and restoration. **Do not assume
rewriting an entry and cycling CON invalidates previous mappings.**
Bit 12 is required in the formats tested. See the [subsequent attribute
tests](mapping.md#do-entries-carry-read-only-or-execute-permissions) for bits
13–15 in combination with bit 12.

| Test | Observation |
|---|---|
| [pulse](monitor/pulse.c) | `CON` 0 → 1 → 0, limit and debug status stayed zero |
| `0x00400000`, `0x01000000`, `0x01800000` with candidate entries | `DBG_MSG=0x10`, invalid bus read |
| `0x01d00000`, `CON=0` | `0x00100000`, CPU0 invalid read |
| Same address, `CON=1`, frame `0x900` with flags 0, `0x2000`, `0x4000`, or `0x8000` | `0x80`, CPU0 MMU read fault |
| `0x1900`, `0x1b00` | Markers from `0x01c48000`, `0x01c58000` respectively; direct SRAM address stayed fixed |
| Limit 0 | Offset 124 succeeded; 128 faulted (`0x00100000`) |
| Limit 1 | Offset 128 returned the second entry's marker |

`python3 verify_map.py` in `monitor/` passed at page pairs 0/1, 4095/4096,
8190/8191. This covers the start, the 512 KiB boundary and last two pages
of a 1 MiB virtual range, not 1 MiB of physical storage. Backings were
`0x01c4a180` and `0x01c61e80`, reversed in round 2. Each pair returned:

```
offset 0   +124      +128
ac000100   ac00011f  bd000100
bd000200   bd00021f  ac000200
ac000300   ac00031f  bd000300
```

Each round also wrote a marker through offset 52 after validating reads.
All nine writes reached the expected physical locations. Other words and
adjacent canaries matched. The test restored the original scratch words,
table entries and zero controls; fault status was clear. This demonstrates
CPU0 **data** translation, not instruction fetch, DMA, CPU1 or process isolation.

## Stale translations

[window.c](monitor/window.c) changed table entries between pulses; the
first mapping persisted even between USB runs. A new pattern at the old
backing appeared immediately, suggesting stale translation, not stale data.
[evict.c](monitor/evict.c) reads the target before and after touching
`DISTANCE` other virtual pages spaced `STRIDE` pages apart. In the tested
sequence, three reads were insufficient; four refreshed the target with
strides 1, 2 and 4. One read at stride 4 or 8 did not. With four reads:

```
before     after
a0001234   a0001234
a0001235   b0005679
b000567a   a0001236
```

Writes behaved independently. With four intervening reads and zero or one
intervening write, round 2 read B but wrote `cc000051` into A instead;
B retained `bd00020d`. With 2, 3 or 4 writes to separate virtual aliases
of a scratch word, all rounds passed. `remap.c` defaults to four. These
are observed eviction thresholds, not a proof of associativity, a documented
flush operation or a concurrency guarantee. Use fresh pages where possible.

## Recovery

Nine fault resets returned to the monitor without operator intervention.
The monitor's existing fault handler resets the chip and preserves a crash
record. A separate [bounded 12-second stall](monitor/watchdog.c) disconnected
USB and returned ready in 14.8 s including host recovery. The retained count
stayed at 8 across that reset, as expected for watchdog rather than exception.
The subsequent missing-valid-bit test incremented it to 9.

`python3 lab.py recover --acl` reconnects and prints the **last** retained
record. `lab.py --acl file.c` and `trial.py ... --acl` attempt this after
a disconnect. `--acl` uses noninteractive `sudo setfacl` only if needed on
the single detected monitor port; omit for users with `dialout` access.
The interrupted command still exits nonzero and is never replayed. A reset
can leave data in reserved SRAM; successful verification restores the words
it found, not necessarily their original power-on values. A hard lock that
also stops the watchdog may still require power cycling.
