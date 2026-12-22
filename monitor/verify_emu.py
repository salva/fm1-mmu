"""Compare delayed CPU0 HMEM faults with extra EMU_CON requests."""
import os
import tty
from collections import Counter

import lab
from verify_fault_state import run
from build import OUT


def verify(fd):
    info = lab.exchange(fd, "?", "LAB1")
    if len(info) != 9 or info[2:6] != [0, 0x003f0030, 0x01000000, 0x01000002] or info[-1]:
        raise SystemExit(info)
    crash = lab.exchange(fd, "C", "CRASH")
    OUT.mkdir(exist_ok=True)
    for store in (0, 1):
        changed = 0
        timing = Counter()
        for mask in [0] + [1 << n for n in range(32) if not (1 << n) & 0xb]:
            w = run(fd, store, EMU_ADD=f"0x{mask:x}u")
            changed |= w[12] ^ w[13]
            timing[w[3]-w[1]] += 1
            if (w[12] != 0xb or w[13] != w[14] or w[15] or w[4:6] != [0, 0]
                    or w[8:11] != [0x76543210, 0x2345678a if store else 1, 0x76543210]):
                raise SystemExit("Changed exception state; inspect snapshot")
        print("store", store, "changed", hex(changed), "RETI deltas", timing)
    if lab.exchange(fd, "C", "CRASH") != crash:
        raise SystemExit("Crash record changed")


if __name__ == "__main__":
    port = os.open(lab.detect(), os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    try:
        tty.setraw(port)
        verify(port)
    finally:
        os.close(port)
