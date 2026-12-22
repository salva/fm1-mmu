"""Local Linux CDC client. Only run trusted pi32v2 experiments."""
import argparse
import os
from pathlib import Path
import select
import sys
import termios
import time
import tty
import zlib

from build import experiment


def detect():
    ports = []
    for port in Path("/sys/class/tty").glob("ttyACM*"):
        for parent in port.resolve().parents:
            product = parent / "product"
            if product.exists() and product.read_text().strip() == "MMU Lab FM-1":
                ports.append("/dev/" + port.name)
                break
    if len(ports) != 1:
        raise SystemExit(f"Expected one MMU Lab FM-1 serial port, got {ports}")
    return ports[0]


def exchange(fd, message, want):
    line = (message + "\n").encode()
    if os.write(fd, line) != len(line):
        raise RuntimeError("Short serial write")
    response = bytearray()
    deadline = time.monotonic() + 4
    while not response.endswith(b"\n"):
        if not select.select([fd], [], [], max(0, deadline - time.monotonic()))[0]:
            raise TimeoutError("No reply. Check panel and crash record; no automatic retry.")
        data = os.read(fd, 192)
        if not data or len(response) + len(data) > 192:
            raise RuntimeError("Disconnected or invalid response")
        response.extend(data)
    parts = response.decode("ascii").split()
    if not parts or parts[0] != want:
        raise RuntimeError(f"Expected {want}, received {response!r}")
    return [int(x, 16) for x in parts[1:]]


def upload(fd, image):
    exchange(fd, f"B{len(image):08x}{zlib.crc32(image):08x}", "READY")
    for start in range(0, len(image), 64):
        block = image[start:start+64]
        message = f"D{start:08x}{block.hex()}"
        if start + len(block) == len(image):
            return exchange(fd, message, "RESULT")
        if exchange(fd, message, "ACK") != [start + len(block)]:
            raise RuntimeError("Unexpected upload offset")


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("action", help="info, head, crash, or a trusted experiment.c")
    ap.add_argument("--port", help="override auto-detected serial port")
    args = ap.parse_args()
    image = experiment(Path(args.action).resolve()) if args.action.endswith(".c") else None
    if image is None and args.action not in ("info", "head", "crash"):
        ap.error("expected info, head, crash or a .c file")
    fd = os.open(args.port or detect(), os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    try:
        tty.setraw(fd)
        termios.tcflush(fd, termios.TCIOFLUSH)
        info = exchange(fd, "?", "LAB1")
        if len(info) != 9:
            raise RuntimeError("Unexpected monitor protocol")
        if image is not None:
            if info[-1]:
                raise RuntimeError("Monitor still starting; wait two seconds")
            words = upload(fd, image)
            print(" ".join(f"{word:08x}" for word in words))
            return
        if args.action == "info":
            names = "jedec boot_dbg dbg_msg dbg_en c0_con c1_con cache_con notes starting"
        elif args.action == "head":
            names = "head_crc32"
            info = exchange(fd, "H", "HEAD")
        else:
            names = "magic count pc dbg emu psr icfg sp"
            info = exchange(fd, "C", "CRASH")
        for name, value in zip(names.split(), info, strict=True):
            print(f"{name}={value:08x}")
    finally:
        os.close(fd)


if __name__ == "__main__":
    try:
        main()
    except (OSError, RuntimeError) as error:
        sys.exit(str(error))
