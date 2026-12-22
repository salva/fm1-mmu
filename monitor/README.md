# MMU Lab FM-1 — FM-1_472000101

[Research index](../README.md) · [MMU reference](../MMU.md) · [Lab guide](../experiments.md)

The monitor is a **persistent application** under the existing SPL. A normal
restart returns to the monitor. Each experiment is transient and runs once.
The synth is unavailable until G1 is reinstalled. USB-MIDI remains available
for the BSP firmware installer; experiments use the separate CDC serial port.

## Run from this directory

```sh
python3 lab.py info
python3 lab.py head
python3 lab.py hello.c
python3 lab.py crash
```

`lab.py` selects a single Linux ACM device by product name. If the port
requires `dialout`, grant your user access to that device after checking its
identity, e.g. `sudo setfacl -m "u:$USER:rw" /dev/ttyACM0`. A per-device ACL
expires on re-enumeration. No Python dependencies beyond the standard library.

## Writing an SRAM probe

The last upload block runs the experiment immediately without panel input.
`python3 lab.py hmem.c` reads the two HMEM words and `DBG_MSG`.
Native experiments share the monitor's privileges and stack.

Write a C file including `probe.h` with `PROBE { ... }`, fill up to 16
`uint32_t` words in `out`, and return their count. No libc or startup code.
The toolchain links `.entry` at `0x01c20000`, then code, constants and
initialized data. The remainder of the 128 KiB slot is zeroed before each
call, including BSS. Leave the low 16 KiB, boot workspace, monitor, guards,
timer, USB and flash alone. Return promptly (watchdog approximately 8 s).
Interrupts remain enabled. `0x01c40000..0x01c74000` is free scratch for
this build. A crash may leave a retained record (`magic=43525348`);
power loss can erase it. No previous program is launched automatically.

## Panel and serial protocol

Panel bar: cyan ready, blue receiving, yellow running or updating, green
returned, red error. The CDC client sends `?` for version/status, `H` for
the CRC32 of physical flash `[0,0x4000)`, `C` for crash details. `B` plus
eight hex digits each of length and CRC32 starts an upload. Each `D` line
has eight hex offset digits and up to 64 bytes in lowercase hex. The last
block triggers execution after size, ordering and CRC checks. No
host-selected entry address. A stale transfer expires after five seconds.

## Build and recovery on the lab host

The packaging and restoration paths below refer to the original lab
workspace. The companion checkout, reviewed OTA loader and private
backup are not part of this repository. For a standalone checkout set
`FM1_BSP` and `FM1_OTA` to the external BSP directory and loader file.

`python3 build.py` uses the toolchain and SDK from the [offline audit](../README.md#reproduce-the-offline-audit),
`repos/h1/base/bsp` at `078a38ea`, and the reviewed G1 `loader/ota.bin`.
Override `FM1_BSP`, `FM1_OTA`, `JIELI_TOOLCHAIN` and `AC79_SDK` as needed.
The BSP supplies the startup, IRQ, guard, panel, USB and OTA drivers.
The monitor's own flash driver accepts writes only to the OTA staging region
`[0xe0000,0xe5000)`. The separately staged BSP updater installs the app
in `[0x4000,0x93000)` and handles update records outside the boot head.

`python3 preflight.py ../../../backups/pre-mmu-monitor.zip ../../../backups/restore-pre-mmu.fwsc`
is specific to the verified lab backup. It checks both app headers, CRCs,
entry bytes and OTA loader, embeds the backed-up first 16 KiB in both
packages and checks the installer’s decoded package contents. Keep these
device-specific files private. No firmware or backups are committed.

### Restore the backed-up application

To restore the previous G1 application when the monitor is running, from
the **companion root**, use the regular BSP installer:

```sh
.venv/bin/python repos/h1/base/bsp/tools/fm1_install.py backups/restore-pre-mmu.fwsc --classic
```

This restores the exact backed-up app area, not an entire flash image.
The backup ZIP is not itself an installer package.

## Bench log, 2026-12-22

G1 `FM-1_471000200`, JEDEC `b36014`. The fast transfer stopped at 3%;
the loader still responded, and `--classic` completed the same package.
MIDI identity then returned `FM-1_472000100`. Boot-region CRC32 was
`24495288` before and after the install. CDC `info` reported boot/current
`DBG_MSG=0`, `DBG_EN=003f0030`, `C0_CON=01000000`, `C1_CON=01000002`,
`CACHE_CON=00004302`. The SRAM hello returned `464d3101 00000000 00000302`.
Cache bit 14 differed between samples; these readings do not establish an
MMU enable bit. Oversized, out-of-order and bad-CRC uploads were rejected;
the boot checksum still matched. HMEM was not read in that run.

### Monitor 0.1.1 — HMEM measurements

The classic update to `FM-1_472000101` completed and the boot checksum
remained `24495288`. With no note held, `hello.c`, `hmem.c`, `hmem.c`,
`hello.c` all returned. Both HMEM reads gave `CON=0 PAGE_END=0 DBG_MSG=0`.
These are live monitor readings, not hardware reset values.

`python3 limits.py` compiles and runs `page_end.c` with one bit set at a
time, then checks mixed patterns. The probe requires initial zero control,
limit and debug status. It writes only the limit register, reads it back,
restores it, then checks both HMEM registers and status. On this unit all
37 trials completed with zero control and no reported fault, and all
restorations read back zero. The measured mask was `00001fff`.

| PAGE_END written | Read back |
|---|---|
| `00000001` through `00001000` (single bits) | unchanged |
| `00002000` through `80000000` (single bits) | `00000000` |
| `00000fff` / `00001fff` | `00000fff` / `00001fff` |
| `00005555` / `0000aaaa` | `00001555` / `00000aaa` |
| `0000ffff` | `00001fff` |

This tests the limit field's readback, not whether accesses enforce it.
This limit-only series left `HMEM.CON` untouched. The [later mapping series](../mapping.md) enabled translation and checked actual addresses.
