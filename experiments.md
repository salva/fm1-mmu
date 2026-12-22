# Reproducing the FM-1 measurements

[Research index](README.md) · [MMU reference](MMU.md) · [Monitor setup and recovery](monitor/README.md)

These are independent experiments for `FM-1_472000101`. The monitor is
the installed application. Its probes run from SRAM. **Do not run the
probes inside G1**: its linked sections occupy the table area. For an
offline investigation, use the [ELF audit](README.md#reproduce-the-offline-audit).

## Before a run

Run commands from `repos/fm1-mmu/monitor/` on the Linux lab host. Use
one client at a time. Check `python3 lab.py info`, `python3 lab.py head`,
`python3 lab.py crash` and `python3 lab.py hmem.c`. On this instrument:

| Check | Expected idle observation |
|---|---|
| Identity and protected flash | JEDEC `00b36014`, head CRC32 `24495288` |
| CPU and debug controls | `C0_CON=01000000`, `C1_CON=01000002`, `DBG_EN=003F0030` |
| HMEM probe | `00000000 00000000 00000000` (control, limit, status) |
| Crash log | Record the count for comparison; the last entry may predate this run. |

If these differ, check the [monitor log](monitor/README.md#bench-log-2026-12-22)
and device identity before interpreting results. Repeat the checks at
the end. No test requires changing the bootloader.

## How a remap probe works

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
   [table store](coherence.md#how-to-refresh-both-paths) before any virtual access. Both passed all nine
   targeted stores with the same boundary and neighbor checks.
5. Synchronize, clear `CON`, synchronize, restore the limit, synchronize
   and re-enable interrupts. Check both direct physical destinations,
   neighbors and status. Restore the saved data and table and verify them.

## CPU0 and DCP

Start with `verify_map.py` for the shortest demonstration of a real
remap. Run individual commands as needed. [Mapping evidence](mapping.md)
and [cache traces](coherence.md) explain the markers and controls.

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

## Faults and controls

Each row is a separate command in `monitor/`. The exception tests below
install temporary handlers where needed and should return without reset.

| Command | What to compare |
|---|---|
| `python3 limits.py` | [37 limit readbacks](monitor/README.md#monitor-011--hmem-measurements) |
| `python3 lab.py range_modes.c` | [192 cases with CPU0 ranges enabled, disabled and restored](mapping.md#do-write-ranges-mask-page-permissions) |
| `python3 verify_fault_state.py` | [98 saved-state and timing trials](faults.md#what-survives-a-delayed-exception) |
| `python3 verify_emu.py` | [60 single-bit and baseline trials](exception-sources.md#which-emu_con-requests-survived-on-wl82) |
| `python3 verify_watch.py` | [26 ETM direction, address and data controls](exception-sources.md#hardware-results) |
| `python3 verify_pager.py` | [Four retry controls and three pager runs](faults.md#a-working-one-frame-pager) |

## CPU1 and watchdog restarts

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

## Deliberate fault resets

`python3 range_window.py --acl` compares [12 direct and virtual stores](mapping.md#can-a-write-range-cover-virtual-pages).
Eight cases triggered resets on the reference unit. Recovery does not
replay a failed upload. See [retained records](bench.md#recovery) for
distinguishing a new exception from a watchdog restart.

To reproduce a single fetch trial from `monitor/`, select `ATTR` 0–7
and `PAD` 0 or 1. Expect a disconnect, nonzero exit and automatic
reconnection; compare the retained count against the previous record.

```sh
python3 lab.py crash
printf '#define ATTR 7\n#define PAD 1\n#include "fetch.c"\n' > build/x.c
python3 lab.py --acl build/x.c
```
