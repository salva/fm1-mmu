"""Reproduce the CPU0 and DCP page attribute matrix on the lab monitor."""
import os
import tty

import lab
from build import OUT, experiment


def build(probe, settings):
    p = OUT / "attrs.c"
    p.write_text("".join(f"#define {k} {v}u\n" for k, v in settings.items())
                 + f'#include "{probe}.c"\n')
    return experiment(p)


def run(fd, probe, **settings):
    print(probe, settings, end=" ", flush=True)
    r = lab.upload(fd, build(probe, settings))
    print(*(f"{v:x}" for v in r), flush=True)
    return r


def cpu(fd, **settings):
    r = run(fd, "attributes", **settings)
    if r != [0x01000000, 0x003f0030, 0xb | settings.get("EMU", 0), 255, 255] + [0]*5:
        raise SystemExit("Unexpected control readback, PTE, data, status or restoration")


def copy(fd, **settings):
    r = run(fd, "dcp", **settings)
    markers = [0xbeef0000, 0xcafe0007] if settings.get("SPLIT") else [0xaced0000, 0xaced001f]
    if r[:3] != [8, 0, 0x8b] or r[4:] != markers + [0, 8, 0, 0]:
        raise SystemExit("Check DCP state and copied data")


def stale(fd, mode):
    baseline = build("dcp", dict(STALE=1, MODE=mode, PATH=0))
    for path in range(4):
        image = build("dcp", dict(STALE=1, MODE=mode, PATH=path))
        if baseline.count(b"\x00PCD") != 1 or image != baseline.replace(b"\x00PCD", bytes([path])+b"PCD"):
            raise SystemExit("Stale-path images differ outside the selector")
        r = lab.upload(fd, image)
        print("stale", mode, path, *(f"{v:x}" for v in r), flush=True)
        src = 0xcafe0000 if path & 1 else 0xaced0000
        old, new = (0xbeef0000, src) if path & 2 else (src, 0xdead0000)
        if r[:3] != [8, 0, 0x8b] or r[4:] != [
            old, old+31, 0, 8, 0, 0, 0xaced0000, new, 0xaced0000, 0x12345678, new, 0x98765432
        ]:
            raise SystemExit("Unexpected stale translation result")


def main():
    OUT.mkdir(exist_ok=True)
    fd = os.open(lab.detect(), os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    try:
        tty.setraw(fd)
        info = lab.exchange(fd, "?", "LAB1")
        if len(info) != 9 or info[-1] or info[2] or info[5] != 0x01000002:
            raise SystemExit(f"Unexpected monitor state: {info}")
        for i in range(4, 24):
            cpu(fd, CORE=1 << i)
        for value in (0x80, 0x200, 0x280):
            cpu(fd, DEBUG=value)
        for path in range(4):
            copy(fd, PATH=path)
        for mode in (1, 17, 33, 49):
            stale(fd, mode)
            for read in (0, 1):
                for limit in (703, 704, 705):
                    r = run(fd, "dcp_table", MODE=mode, READ_TABLE=read, LIMIT=limit)
                    value = 0x1b001b00 if not read and limit == 703 else 0x19001900
                    if r != [mode, limit, 0x8b, value, 0, 0]:
                        raise SystemExit("Unexpected active table access")
            for emu in (0, 4, 256, 260):
                cpu(fd, MODE=mode, EMU=emu)
            for attr in range(8):
                copy(fd, MODE=mode, PATH=3, SPLIT=1, ATTR=attr)
                r = run(fd, "policy", MODE=mode, ATTR=attr)
                if r != [15, 30, 27, 30, 30, 30, 3, 6, 5, 6, 42, 0, 0, 0]:
                    raise SystemExit("Changed replacement behavior or failed restoration")
    finally:
        os.close(fd)


if __name__ == "__main__":
    main()
