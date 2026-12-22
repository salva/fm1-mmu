"""Verify CPU0 fault return, retry and repeated eviction without a reset."""
import os
import tty

import lab
from build import HERE, OUT, experiment


def check(fd):
    info = lab.exchange(fd, "?", "LAB1")
    if len(info) != 9 or info[2:6] != [0, 0x003f0030, 0x01000000, 0x01000002] or info[-1]:
        raise SystemExit(f"Unexpected monitor state: {info}")
    crash = lab.exchange(fd, "C", "CRASH")
    OUT.mkdir(exist_ok=True)
    src = OUT / "retry_case.c"
    for store in (0, 1):
        for retry in (0, 1):
            src.write_text(f'#define STORE {store}\n#define RETRY {retry}\n#include "retry.c"\n')
            w = lab.upload(fd, experiment(src))
            print(store, retry, *(f"{v:08x}" for v in w), flush=True)
            before, after = 0x12345678, 0x76543210
            physical = after if store and retry else before
            result = after if store else before if retry else 0
            if (len(w) != 16 or w[:2] != [1, 0x200 if store else 0x80]
                    or not w[4] <= w[2] < w[4]+512
                    or w[5:] != [0x01d33404, after, after if store else 0, before,
                                 result, physical, physical, 0x1a40, 0, 0, 0]):
                raise SystemExit("Unexpected fault frame or side effect")
    image = experiment(HERE / "pager.c")
    for i in range(3):
        words = lab.upload(fd, image)
        print("pager", i, words, flush=True)
        if words != [6, 2, 2, 4, 0, 0, 0, 0]:
            raise SystemExit("Unexpected paging counters or data/restore error")
    if lab.exchange(fd, "C", "CRASH") != crash:
        raise SystemExit("Crash record changed")


if __name__ == "__main__":
    port = os.open(lab.detect(), os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    try:
        tty.setraw(port)
        check(port)
    finally:
        os.close(port)
