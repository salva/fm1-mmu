"""One WL82 mapping hypothesis per invocation. Never retry a failed load."""
import argparse
import os
import tty

import lab
from build import OUT, experiment


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    number = lambda x: int(x, 0)
    parser.add_argument("window", type=number, choices=[
        0x00400000, 0x01000000, 0x01800000, 0x01d00000, 0x01c48000])
    parser.add_argument("--flags", type=number, choices=[0, 0x1000, 0x2000, 0x4000, 0x8000], default=0x1000)
    parser.add_argument("--reverse", action="store_true")
    parser.add_argument("--seed", type=number, default=0x51c4ab90)
    parser.add_argument("--offset", type=number, choices=range(0, 256, 4), default=0)
    parser.add_argument("--last", type=int, choices=[0, 1], default=1)
    parser.add_argument("--off", action="store_true")
    parser.add_argument("--acl", action="store_true", help="restore local user access after USB reset")
    args = parser.parse_args()
    if not 0 <= args.seed <= 0xffffffff:
        parser.error("seed must fit in a word")
    OUT.mkdir(exist_ok=True)
    src = OUT / "trial.c"
    src.write_text(f"#define WINDOW {args.window:#x}u\n#define FLAGS {args.flags:#x}u\n"
                   f"#define OFFSET {args.offset}u\n#define LAST {args.last}u\n"
                   f"#define REVERSE {int(args.reverse)}\n#define SEED {args.seed:#x}u\n"
                   f"#define ENABLE {int(not args.off)}u\n#include \"window.c\"\n")
    image = experiment(src)
    port = lab.detect()
    if args.acl and not os.access(port, os.R_OK | os.W_OK):
        lab.grant(port)
    fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    try:
        tty.setraw(fd)
        info = lab.exchange(fd, "?", "LAB1")
        if len(info) != 9 or info[-1] or info[2] or info[5] != 0x01000002:
            raise SystemExit(f"Unexpected monitor state: {info}")
        before = lab.exchange(fd, "C", "CRASH")
        print("Previous crash count:", before[1] if before[0] == 0x43525348 else 0, flush=True)
        r = lab.upload(fd, image)
        print(" ".join(f"{word:08x}" for word in r))
        if len(r) != 14 or r[9] != 3 or any(r[6:9] + r[10:]):
            raise SystemExit("Incomplete trial, fault or failed restoration")
    except (OSError, RuntimeError) as error:
        print(error, flush=True)
        os.close(fd)
        fd = None
        lab.recover(lab.grant if args.acl else None)
        raise SystemExit(1)
    finally:
        if fd is not None:
            os.close(fd)


if __name__ == "__main__":
    main()
