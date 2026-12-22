# MMU Lab FM-1 — FM-1_472000100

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

For **any image other than the exact compiled `hello.c`**, hold a piano note
on the FM-1 through the transfer. Without a note the monitor discards the
request with `HOLD_NOTE`. For example, `python3 lab.py hmem.c` reads the
two undocumented HMEM words and `DBG_MSG`. These reads may fault or hang.
Only run reviewed, trusted code: the key is a physical interlock, not a
sandbox. Native experiments share the monitor's privileges and stack.

Write a C file including `probe.h` with `PROBE { ... }`, fill up to 16
`uint32_t` words in `out`, and return their count. No libc or startup code.
The toolchain links `.entry` at `0x01c20000`, then code, constants and
initialized data. The remainder of the 128 KiB slot is zeroed before each
call, including BSS. Leave the low 16 KiB, boot workspace, monitor, guards,
timer, USB and flash alone. Return promptly (watchdog approximately 8 s).
Interrupts remain enabled. `0x01c40000..0x01c74000` is free scratch for
this build. A crash may leave a retained record (`magic=43525348`);
power loss can erase it. No previous program is launched automatically.

Panel bar: cyan ready, blue receiving, yellow running or updating, green
returned, red error. The CDC client sends `?` for version/status, `H` for
the CRC32 of physical flash `[0,0x4000)`, `C` for crash details. `B` plus
eight hex digits each of length and CRC32 starts an upload. Each `D` line
has eight hex offset digits and up to 64 bytes in lowercase hex. The last
block triggers execution after size, ordering, CRC and key checks. No
host-selected entry address. A stale transfer expires after five seconds.

## Build and recovery on the lab host

`python3 build.py` uses the toolchain and SDK from the parent README,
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
the boot checksum still matched. HMEM has not been read in this run.
