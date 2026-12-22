"""Reproduce the CPU0 translation-cache results without intentional faults."""
import os
import tty

import lab
from build import OUT, experiment


def check(fd, probe, expected, **settings):
    source = OUT / "tlb_case.c"
    source.write_text("".join(f"#define {k} {v}\n" for k, v in settings.items())
                      + f'#include "{probe}.c"\n')
    result = lab.upload(fd, experiment(source))
    print(probe, settings, *(f"{v:x}" for v in result), flush=True)
    if result != expected:
        raise SystemExit(f"Unexpected result; expected {expected}")


def main():
    OUT.mkdir(exist_ok=True)
    fd = os.open(lab.detect(), os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    try:
        tty.setraw(fd)
        info = lab.exchange(fd, "?", "LAB1")
        if len(info) != 9 or info[-1] or info[2] or info[5] != 0x01000002:
            raise SystemExit(f"Unexpected monitor state: {info}")
        for enabled in (0, 1):
            check(fd, "control", [32, 0x30 | enabled] + [0]*7, ENABLED=enabled)
        for mode in (1, 17, 33, 49):
            check(fd, "control", [32, 0x31] + [0]*7, MODE=mode, HOLD=1)
        for mode in (0x11, 0x31):
            check(fd, "control", [32, mode, 0xffffffff, 0xffffffff] + [0]*5,
                  MODE=mode, LIVE=1)
            check(fd, "table_access", [0, mode, 64, 1, 0], MODE=mode, STORE=1)
        check(fd, "table_access", [1, 1, 64, 1, 0])
        check(fd, "table_access", [0, 1, 64, 1, 0], STORE=1, INDEX=65)
        baseline = [0x1f0, 0, 0, 0x1fc]
        for stride in (1, 2, 8, 32, 64):
            check(fd, "residency", baseline + [18, 0, 0, 0], STRIDE=stride)
        check(fd, "residency", [0]*4 + [18, 0, 0, 0], REHIT=1)
        for action in (1, 2, 3, 10, 11, 12, 13):
            masks = [0x1ff]*4 if action <= 11 else baseline
            check(fd, "residency", masks + [18, 0, 0, 0], MODE=17, ACTION=action)
        check(fd, "residency", [0x1ff]*4 + [18, 0, 0, 0], MODE=17, ACTION=11, SLOT=0)
        masks = [15, 30, 27, 30, 30, 30, 3, 6, 5, 6]
        for mode in (1, 17, 33, 49):
            check(fd, "policy", masks + [42, 0, 0, 0], MODE=mode)
        for step in (1, 3, 1024):
            check(fd, "policy", masks + [42, 0, 0, 0], STEP=step)
            check(fd, "policy", [0]*10 + [42, 0, 0, 0], STEP=step, FLUSH=1)
    finally:
        os.close(fd)


if __name__ == "__main__":
    main()
