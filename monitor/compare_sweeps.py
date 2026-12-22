"""Compare compact and instrumented HMEM sweeps in alternating order."""
import hashlib
import os
import tty

import lab
from build import OUT, experiment


def main():
    OUT.mkdir(exist_ok=True)
    images = []
    for mode in (0, 1):
        source = OUT / f"sweep{mode}.c"
        source.write_text(f'#define DETAILS {mode}\n#include "sweep.c"\n')
        image = experiment(source)
        images.append(image)
        print(mode, len(image), hashlib.sha256(image).hexdigest())
    fd = os.open(lab.detect(), os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    try:
        tty.setraw(fd)
        info = lab.exchange(fd, "?", "LAB1")
        if len(info) != 9 or info[-1] or info[2] or info[5] != 0x01000002:
            raise SystemExit(f"Unexpected monitor state: {info}")
        failures = [0, 0]
        for i in range(8):
            for mode, image in enumerate(images):
                r = lab.upload(fd, image)
                print(i+1, mode, *(f"{v:08x}" for v in r), flush=True)
                if len(r) != (13 if mode else 7) or r[0] != 524288 or any(r[3:7]):
                    raise SystemExit("Incomplete sweep, fault or restoration error")
                failures[mode] += int(r[1] != 0)
        print("Runs with mismatches:", failures)
        if any(failures):
            raise SystemExit(1)
    finally:
        os.close(fd)


if __name__ == "__main__":
    main()
