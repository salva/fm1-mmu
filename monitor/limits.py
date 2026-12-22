"""Repeat the WL82 PAGE_END characterization and check every restoration."""
import os
import tty
import lab
from build import OUT, experiment


def main():
    fd = os.open(lab.detect(), os.O_NOCTTY | os.O_RDWR)
    try:
        tty.setraw(fd)
        info = lab.exchange(fd, "?", "LAB1")
        if len(info) != 9 or info[-1] or info[2]:
            raise SystemExit(f"Monitor not idle: {info}")
        OUT.mkdir(exist_ok=True)
        source = OUT / "limit.c"
        mask = 0
        for n in [1 << i for i in range(32)] + [0xfff, 0x1fff, 0x5555, 0xaaaa, 0xffff]:
            source.write_text(f'#define LIMIT {n}u\n#include "page_end.c"\n')
            r = lab.upload(fd, experiment(source))
            print(" ".join(f"{word:08x}" for word in r), flush=True)
            if len(r) != 9 or any(r[:3] + r[5:]) or r[3] != n:
                raise SystemExit("Unexpected control, status or restoration; stopped")
            if n & (n - 1) == 0:
                if r[4] not in (0, n):
                    raise SystemExit("Unexpected bit coupling")
                mask |= r[4]
            elif r[4] != n & mask:
                raise SystemExit("Pattern inconsistent with individual bits")
        print(f"PAGE_END readback mask: {mask:08x}")
    finally:
        os.close(fd)


if __name__ == "__main__":
    main()
