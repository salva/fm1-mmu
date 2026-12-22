"""Compare CPU0 virtual and physical write limits. Expect exception resets."""
import argparse
import os
import tty
from contextlib import contextmanager

import lab
from build import OUT, experiment


@contextmanager
def port():
    fd = os.open(lab.detect(), os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    try:
        tty.setraw(fd)
        info = lab.exchange(fd, "?", "LAB1")
        if info[2:6] != [0, 0x003f0030, 0x01000000, 0x01000002] or info[-1]:
            raise RuntimeError(info)
        yield fd
    finally:
        os.close(fd)


def image(defines):
    source = OUT / "window_case.c"
    source.write_text(defines + '\n#include "range_window.c"\n')
    return experiment(source)


def trial(kind, target, inspect, acl):
    print(("whole", "virtual", "physical")[kind],
          ("previous", "middle", "next", "direct")[target], flush=True)
    probe = image(f"#define KIND {kind}\n#define TARGET {target}")
    with port() as fd:
        old = lab.exchange(fd, "C", "CRASH")
        try:
            data = lab.upload(fd, probe)
        except (RuntimeError, OSError) as exc:
            if isinstance(exc, RuntimeError) and not str(exc).startswith("Disconnected"):
                raise
        else:
            print("returned", *(f"{v:08x}" for v in data), flush=True)
            low = [0x01d00000, 0x01d80000, 0x01c52000][kind]
            high = low + (127 if kind else 0xfffff)
            if data != [low, high, 0x87, 0x55aa7711, 0x3377bb22, 0, 0]:
                raise RuntimeError("Unexpected register, data or restoration result")
            return
    lab.recover(lab.grant if acl else None)
    with port() as fd:
        crash = lab.exchange(fd, "C", "CRASH")
        if crash[:2] != [0x43525348, old[1]+1] or crash[3:5] != [0x2000, 0]:
            raise RuntimeError(crash)
        data = lab.upload(fd, inspect)
        print("retained", *(f"{v:08x}" for v in data), flush=True)
        if (len(data) != 4 or data[0] != 0xabcd0000 | kind << 8 | target
                or data[2:] != [0xfeed0001, 0x1234abcd]
                or data[1] not in (0x55aa7711, 0x3377bb22)):
            raise RuntimeError("Failed scratch or execution stage check")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--acl", action="store_true")
    args = parser.parse_args()
    OUT.mkdir(exist_ok=True)
    inspect = image("#define INSPECT 1")
    for kind in range(3):
        for target in (3, 0, 2, 1):
            trial(kind, target, inspect, args.acl)
