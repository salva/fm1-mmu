"""Verify WL82 ETM address, direction, data and invalid-page behavior."""
import os
import tty

import lab
from build import OUT, experiment


def verify(fd):
    info = lab.exchange(fd, "?", "LAB1")
    if len(info) != 9 or info[2:6] != [0, 0x003f0030, 0x01000000, 0x01000002] or info[-1]:
        raise SystemExit(info)
    crash = lab.exchange(fd, "C", "CRASH")
    OUT.mkdir(exist_ok=True)
    src = OUT / "wp_case.c"

    def check(store, access, match, **options):
        settings = dict(STORE=store, ACCESS=access, **options)
        src.write_text("".join(f"#define {k} {v}\n" for k, v in settings.items())
                       + '#include "watch.c"\n')
        w = lab.upload(fd, experiment(src))
        print(settings, *(f"{v:08x}" for v in w), flush=True)
        con = 1 | (options.get("MODE", 2+store) << 9) | (options.get("OUTSIDE", 0) << 8)
        dbg = (0x200 if store else 0x80) if access == 2 else 0
        low = 0x01d33400 if access and not options.get("PHYSICAL") else 0x01c52000
        low += options.get("MISS", 0)*128
        value = 0x23456789 if store else (0 if access == 2 else 0x12345678)
        frame = 0x23456789 if store and access != 2 else 0x12345678
        if (len(w) != 16 or w[0] != con or not w[1] & 0x100 or
                w[4:7] != [int(bool(match or dbg)), dbg, 0x100 if match else 0] or
                w[9] != w[2] or (w[4] and w[8] != w[2]) or
                w[11:] != [low, low+127, value, frame, 0]):
            raise SystemExit("Unexpected ETM snapshot or restoration error")

    for store in (0, 1):
        check(store, 0, True)
        for access in (1, 2):
            check(store, access, True)
            check(store, access, False, PHYSICAL=1)
        for mode in (2, 3, 4):
            check(store, 1, mode in (2+store, 4), MODE=mode, OFFSET=124, PAD=17)
        check(store, 1, False, MODE=4, OFFSET=124, PAD=17, MISS=1)
        for outside in (0, 1):
            for exclude in (0, 1):
                check(store, 1, outside == exclude, MODE=4, SEED=1,
                      OUTSIDE=outside, EXCLUDE=exclude)
    if lab.exchange(fd, "C", "CRASH") != crash:
        raise SystemExit("Crash record changed")


if __name__ == "__main__":
    port = os.open(lab.detect(), os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    try:
        tty.setraw(port)
        verify(port)
    finally:
        os.close(port)
