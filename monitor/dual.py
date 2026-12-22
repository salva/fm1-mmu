"""One bounded CPU1 worker experiment. Requires the monitor and BSP entry."""
import argparse
import os
import tty

import lab
from build import HERE, OUT, experiment


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("job", type=int, choices=range(7))
    parser.add_argument("mode", type=lambda s: int(s, 0), choices=[1, 17, 33, 49])
    parser.add_argument("--acl", action="store_true")
    parser.add_argument("--reset", action="store_true", help="watchdog reboot before CPU1 startup")
    args = parser.parse_args()
    OUT.mkdir(exist_ok=True)
    src = OUT / "dual.c"
    src.write_text(f'#define JOB {args.job}\n#define MODE {args.mode}\n#include "cpu1.c"\n')
    image = experiment(src, cpu1=True)
    fd = None

    def connect():
        nonlocal fd
        port = lab.detect()
        if args.acl and not os.access(port, os.R_OK | os.W_OK):
            lab.grant(port)
        fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
        tty.setraw(fd)
        info = lab.exchange(fd, "?", "LAB1")
        if (len(info) != 9 or info[-1] or info[2] or info[3] != 0x003f0030
                or info[5] != 0x01000002):
            raise SystemExit(f"Unexpected monitor state: {info}")

    try:
        connect()
        if args.reset:
            try:
                lab.upload(fd, experiment(HERE / "watchdog.c"))
            except (OSError, RuntimeError) as error:
                if not isinstance(error, OSError) and not str(error).startswith("Disconnected"):
                    raise
                os.close(fd)
                fd = None
                lab.recover(lab.grant if args.acl else None)
                connect()
            else:
                raise SystemExit("Watchdog did not reset the device")
        words = lab.upload(fd, image)
        print(*(f"{w:08x}" for w in words))
        if args.job == 6:
            if words != [2] + [0]*7 + [384, 0, 0, 384, 0, 0x01000002, 0, 0]:
                raise SystemExit("Check bank trial, CON, END, attributes, CPU0/1 markers and restoration")
            print("Both cores matched all 384 table lookups")
            return
        if args.job == 5:
            if len(words) != 16 or words[0] != 2 or words[13:] != [0x01000002, 5, 6]:
                raise SystemExit("Incomplete CPU1 residency test or failed restoration")
            for i, stride in enumerate((1, 2, 8, 32, 64, 1)):
                load, store = words[1+2*i:3+2*i]
                print(f"stride={stride} rehit={int(i == 5)} "
                      f"loads={load & 0xffff:03x}/{load >> 16:03x} "
                      f"stores={store & 0xffff:03x}/{store >> 16:03x}")
            if words[1:13] != [0x1f0, 0x1fc0000]*5 + [0, 0]:
                raise SystemExit("CPU1 differs from CPU0 residency masks")
            return
        if (len(words) != 16 or words[0] != 2 or words[11:] !=
                [2 if args.job else 0, 0, 0x01000002, 0, 0]):
            raise SystemExit("Check worker completion, status and restoration")
        expected = {
            0: [0]*9,
            1: [0xaa, 0xc101, 0, 0xaa01, 0xc102, 0xbb01, 0xbb01, 0xc102, 0xc002],
            2: [0xaa, 0xc001, 0, 0xbb01, 0xaa01, 0xc102, 0xaa01, 0xc002, 0xc102],
            3: [0xaa, 0xc001, 0x1b00, 0xbb01, 0xaa01, 0xc102, 0xc102, 0xaa01, 0xc002],
            4: [0xaa, 0xc101, 0, 0xbb01, 0xaa01, 0xc102, 0xc102, 0xaa01, 0xc002],
        }
        if words[2:11] != expected[args.job] or (args.job == 3 and not args.mode & 32):
            raise SystemExit("Unexpected translation or table permission")
    except (OSError, RuntimeError) as error:
        print(error, flush=True)
        if fd is not None:
            os.close(fd)
        fd = None
        lab.recover(lab.grant if args.acl else None)
        raise SystemExit(1)
    finally:
        if fd is not None:
            os.close(fd)


if __name__ == "__main__":
    main()
