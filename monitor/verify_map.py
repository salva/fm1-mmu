"""Verify CPU0 read/write remapping and the boot checksum on the lab unit."""
import os
import tty
import lab
from build import OUT, experiment


def main():
    port = lab.detect()
    fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    try:
        tty.setraw(fd)
        info = lab.exchange(fd, "?", "LAB1")
        if len(info) != 9 or info[-1] or info[2] or info[5] != 0x01000002:
            raise SystemExit(f"Unexpected monitor state: {info}")
        head = lab.exchange(fd, "H", "HEAD")
        if head != [0x24495288]:
            raise SystemExit("Unexpected boot CRC")
        OUT.mkdir(exist_ok=True)
        source = OUT / "pair.c"
        for flush, first in ((f, p) for f in (0, 1) for p in (0, 4095, 8190)):
            source.write_text(f'#define FIRST {first}\n#define TABLE_FLUSH {flush}\n#include "remap.c"\n')
            words = lab.upload(fd, experiment(source))
            print(f"flush={flush} pages {first}/{first+1}:", *(f"{w:08x}" for w in words), flush=True)
            expected = []
            for i in range(3):
                a, b = 0xac000100 + i*256, 0xbd000100 + i*256
                first_word, second_word = (b, a) if i == 1 else (a, b)
                expected.extend([first_word, first_word+31, second_word])
            if words != expected + [3, 0, 0, 0, 0, 0xcc000052, 0xbd00030d]:
                raise SystemExit("Mapping, store, canary or restoration mismatch")
        if lab.exchange(fd, "H", "HEAD") != head:
            raise SystemExit("Boot CRC changed")
        print(f"All pairs passed, boot CRC32 {head[0]:08x}")
    finally:
        os.close(fd)


if __name__ == "__main__":
    main()
