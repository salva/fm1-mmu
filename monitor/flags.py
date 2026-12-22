"""Run individual WL82 attribute cases. Stop on any reset or mismatch."""
import argparse
import os
import tty

import lab
from build import OUT, experiment


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=["read", "write"])
    parser.add_argument("attributes", type=int, nargs="+", choices=range(8))
    parser.add_argument("--group", type=int, default=0, choices=range(8))
    parser.add_argument("--acl", action="store_true")
    args = parser.parse_args()
    port = lab.detect()
    if args.acl and not os.access(port, os.R_OK | os.W_OK):
        lab.grant(port)
    fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    try:
        tty.setraw(fd)
        info = lab.exchange(fd, "?", "LAB1")
        if len(info) != 9 or info[-1] or info[2] or info[5] != 0x01000002:
            raise SystemExit(f"Unexpected monitor state: {info}")
        OUT.mkdir(exist_ok=True)
        source = OUT / "attribute.c"
        store = int(args.mode == "write")
        for attr in args.attributes:
            source.write_text(f'#define ATTR {attr}\n#define STORE {store}\n'
                              f'#define GROUP {args.group}\n#include "flags.c"\n')
            image = experiment(source)
            page = 512 + 32*args.group + 8*store + attr
            pte = 0x1a20 | (attr << 13)
            tag = 0x76100000 + page*64
            expected = tag ^ 0xffffffff if store else tag+11
            print(f"{args.mode} page={page} entry={pte:04x}", end=" ", flush=True)
            r = lab.upload(fd, image)
            print(*(f"{v:08x}" for v in r), flush=True)
            if r != [page, pte, pte, 0, store, expected, expected, 0, 0, 0, 0, 0]:
                raise SystemExit("Unexpected result; inspect before continuing")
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
