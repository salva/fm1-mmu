"""Verify DCP translation retention, refresh and directional eviction."""
import os
import tty

import lab
from build import OUT
from verify_attributes import run


def check(fd, new_source, new_destination, **settings):
    value = 0xbb01 if new_source else 0xaa01
    expected = [0x8b, 0xaa00, 0, 0x8b, 0, 0, 0, 0]
    expected[4 + int(new_destination)] = value
    if run(fd, "dcp_repeat", **settings) != expected:
        raise SystemExit(f"Unexpected transfer; expected {expected}")


def main():
    OUT.mkdir(exist_ok=True)
    fd = os.open(lab.detect(), os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    try:
        tty.setraw(fd)
        info = lab.exchange(fd, "?", "LAB1")
        if len(info) != 9 or info[-1] or info[2] or info[5] != 0x01000002:
            raise SystemExit(f"Unexpected monitor state: {info}")
        for mode in (1, 17, 33, 49):
            for restart in (0, 1):
                for refresh in (0, 1):
                    check(fd, refresh, refresh, MODE=mode, RESTART=restart, REFRESH=refresh)
        for traffic in range(4):
            for n in (1, 2, 3, 4, 8, 16, 32):
                check(fd, traffic & 1 and n >= 4, traffic & 2 and n >= 2,
                      TRAFFIC=traffic, DISTANCE=n)
    finally:
        os.close(fd)


if __name__ == "__main__":
    main()
