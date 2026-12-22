"""Vary CPU0 invalid access, placement, timing and register snapshots."""
import os
import tty
from collections import Counter

import lab
from build import OUT, experiment


def run(fd, store, **config):
    source = OUT / "state_case.c"
    source.write_text(f"#define STORE {store}\n" +
                      "".join(f"#define {k} {v}\n" for k, v in config.items()) +
                      '#include "fault_state.c"\n')
    w = lab.upload(fd, experiment(source))
    print(store, config, *(f"{v:08x}" for v in w), flush=True)
    if len(w) != 16:
        raise SystemExit("Check monitor state, counter enables, scratch data and restoration")
    if not config.get("VIEW"):
        if (w[0] != (0x200 if store else 0x80) or w[2] != w[1]+2 or
                w[11] != 0x12345678):
            raise SystemExit("Unexpected status, access width or frame contents")
    return w


def verify(fd):
    info = lab.exchange(fd, "?", "LAB1")
    if len(info) != 9 or info[2:6] != [0, 0x003f0030, 0x01000000, 0x01000002] or info[-1]:
        raise SystemExit(info)
    crash = lab.exchange(fd, "C", "CRASH")
    OUT.mkdir(exist_ok=True)
    for store in (0, 1):
        samples = []
        for page, offset in [(1640, 4), (1640, 124), (3072, 4), (6145, 68)]:
            samples.append(sum((run(fd, store, PAGE=page, OFFSET=offset, VIEW=v)
                                for v in range(3)), []))
        print("varying snapshot indices", [i for i, col in enumerate(zip(*samples))
                                           if len(set(col)) > 1])
        for pad in (1, 7, 17, 37):
            run(fd, store, PAD=pad)
        for barrier in (0, 1):
            trials = [run(fd, store, BARRIER=barrier, GAP=g)
                      for g in (0, 1, 2, 3, 4, 5, 6, 7, 8, 10, 12, 16, 32)]
            print("timing", store, barrier, Counter(w[3]-w[1] for w in trials))
        for bits in range(1, 8):
            run(fd, store, COUNTERS=bits)
    if lab.exchange(fd, "C", "CRASH") != crash:
        raise SystemExit("Crash record changed")


if __name__ == "__main__":
    port = os.open(lab.detect(), os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    try:
        tty.setraw(port)
        verify(port)
    finally:
        os.close(port)
