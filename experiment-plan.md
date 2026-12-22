# Archive: original FM-1 MMU bench plan

[Research index](README.md) · [MMU reference](MMU.md) · [Lab guide](experiments.md)

**Historical proposal. For current procedures use the [lab guide](experiments.md).**

The operator subsequently requested a persistent application
after the SPL. The [installed monitor](monitor/README.md) supersedes the
volatile launch and return-to-G1 assumptions below. Only the uploaded
experiments are volatile. The protected flash head remains unchanged.

## Recovery boundary

No persistent writes during the experiment. Keep installed G1, user data,
the entire flash head `[0, 0x4000)` (including SPL and configuration), and
boot settings intact. No erase, program, status-register writes, OTP,
boot-mode persistence, installer or rescue-write operation. Do not rely on
a working application or automatic crash recovery to get out of a failed run.
The operator controls power. A USB disconnect is not proof of a power cycle
on a battery-powered unit.

Preflight identified `1209:0001`, manufacturer `G1`, product `G1 FM-1`,
ALSA `FM1`. That PID is generic. Reconfirm product and physical port after
each reconnect. Record firmware version and confirm normal MIDI before testing.
Check for an existing verified backup; if unavailable, use the installed
firmware's supported read-only backup and verify a second read of the boot
region. Keep dumps private and out of Git. Do not assume a stock rescue package
matches this unit.

## Stage gates

1. **Prove a volatile launch and return path first.** Review the BSP's
   `tools/fm1_rescue.py` RAM transfer and the vendor's supported RAM execution
   path. The rescue tool starts a flash utility, not our app. Establish the
   accepted image format, entry ABI, available SRAM, reserved USB buffers,
   stacks and watchdog before running anything. Use a minimal host transport
   limited to RAM transfer/start. If no verified volatile path is available,
   stop and report that; do not switch to a persistent install.
2. **Build a separate SRAM target.** The current `diagnostic/build/*/app.bin`
   requires XIP at `0x02000120`; do not send it to RAM. Give the RAM target
   its own startup, linker checks and stack. Reserve `[0x01c00000,0x01c04000)`
   and exclude the loader, handoff, vectors, retained state and boot workspace.
   Verify all load segments, zeroing ranges, stack, constants, interrupt paths
   and scratch space in the final ELF. Exclude flash drivers, OTA, filesystem,
   persistent logging, CPU1 startup and audio. First payload: display only a
   build ID and heartbeat. Ask for a cold restart and verify original G1 and
   MIDI return before proceeding. Check the boot-region hash again.
3. **Observe before changing controls.** Snapshot base registers first and
   HMEM second, before debug/IRQ setup clears evidence. Display raw hex and a
   run ID; photograph the screen or capture a bounded serial report. Record
   launch path (ROM/RAM is not G1 post-SPL), CPU, firmware hash, phase, raw
   values and restart result. Repeat from cold boot. `PAGE_END + 1` is a
   tentative count; `DBG_MSG & 0x3ca` identifies named fault bits only.
4. **Identify a candidate window and table independently.** Look for a WL82
   implementation or documented mapping, a live table consistent with known
   buffers, and evidence for bounds/enable semantics. Compare 128-byte,
   16-bit-entry predictions with alternatives. Do not scan unmapped addresses,
   transplant WL83 addresses, toggle unknown bits or overwrite low SRAM on
   the strength of the size match. If the ROM boot path never configures the
   unit, a zero snapshot is inconclusive.
5. **Controlled translation test, conditional on stage 4.** Only proceed if
   the translated domain excludes the running monitor, stack, vectors, display
   and any flash access, and the table and cache synchronization rules are
   known. Use two private aligned scratch pages A/B with different per-offset
   patterns and neighbour canaries. Keep both originals fixed. Observe one
   fixed virtual read address as its single mapping selects A → B → A. Log
   the phase *before* each change, compare offsets on both sides of the
   proposed page boundary, and verify physical originals and neighbours.
   Control for cache staleness and fixed aliases. Test writes only after the
   read result is repeatable, only to private SRAM. A distinct virtual window
   backed by SRAM does not imply arbitrary remapping of existing SRAM pointers.
6. **Characterize scope last.** Change one variable per run: page size,
   validity, read versus write, then sharing across cores or DMA only with
   independent containment. Defer intentional faults until a RAM-only handler
   can record status without retrying a faulting instruction. A fault proves
   neither translation nor resumability. No external-memory experiment on
   this unit without evidence that such memory is installed.

## Operator checkpoints

Each restart request will state the expected screen/USB identity, what to
record, the exact manual action, and when to stop. After a stall, unexpected
USB identity, inconsistent readback or bad canary: stop the host session,
record the last phase, request a normal cold restart and verify G1. Do not
automatically relaunch, retry a failed write or run a recovery installer.
Finish with G1 identity, normal MIDI, and a matching boot-region hash.
