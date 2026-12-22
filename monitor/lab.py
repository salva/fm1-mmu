"""Local Linux CDC client. Only run trusted pi32v2 experiments."""
import argparse
import os
from pathlib import Path
import select
import subprocess
import sys
import termios
import time
import tty
import zlib

from build import experiment


def ports_for_lab():
    ports = []
    for port in Path("/sys/class/tty").glob("ttyACM*"):
        for parent in port.resolve().parents:
            product = parent / "product"
            if product.exists() and product.read_text().strip() == "MMU Lab FM-1":
                ports.append("/dev/" + port.name)
                break
    return ports


def detect():
    ports = ports_for_lab()
    if len(ports) != 1:
        raise SystemExit(f"Expected one MMU Lab FM-1 serial port, got {ports}")
    return ports[0]


def grant(port):
    if ports_for_lab() != [port] or not Path(port).is_char_device():
        raise FileNotFoundError("Serial device changed")
    subprocess.run(["sudo", "-n", "setfacl", "-m", f"u:{os.getuid()}:rw", port], check=True)


def recover(on_port=None):
    """Reconnect after a reset, never replay the interrupted experiment."""
    deadline = time.monotonic() + 22
    last = "no lab port"
    while time.monotonic() < deadline:
        ports = ports_for_lab()
        if len(ports) > 1:
            raise RuntimeError(f"Ambiguous lab ports: {ports}")
        if ports:
            try:
                if on_port and not os.access(ports[0], os.R_OK | os.W_OK):
                    on_port(ports[0])
                fd = os.open(ports[0], os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
                try:
                    tty.setraw(fd)
                    termios.tcflush(fd, termios.TCIOFLUSH)
                    info = exchange(fd, "?", "LAB1")
                    if len(info) == 9 and not info[-1]:
                        crash = exchange(fd, "C", "CRASH")
                        print("Monitor ready. DBG_MSG=%08x" % info[2])
                        if len(crash) == 8 and crash[0] == 0x43525348:
                            print("Last retained crash: count=%d pc=%08x dbg=%08x "
                                  "emu=%08x psr=%08x icfg=%08x sp=%08x" % tuple(crash[1:]))
                        else:
                            print("No valid retained crash record")
                        return
                    last = "monitor starting"
                finally:
                    os.close(fd)
            except PermissionError:
                raise
            except (OSError, RuntimeError, termios.error) as error:
                last = str(error)
        time.sleep(0.25)
    raise RuntimeError(f"Monitor did not return: {last}")


def exchange(fd, message, want, timeout=4):
    line = (message + "\n").encode()
    if os.write(fd, line) != len(line):
        raise RuntimeError("Short serial write")
    response = bytearray()
    deadline = time.monotonic() + timeout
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
            return exchange(fd, message, "RESULT", timeout=15)
        if exchange(fd, message, "ACK") != [start + len(block)]:
            raise RuntimeError("Unexpected upload offset")


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("action", help="info, head, crash, recover, or a trusted experiment.c")
    ap.add_argument("--port", help="override auto-detected serial port")
    ap.add_argument("--acl", action="store_true", help="renew user access to a re-enumerated lab port")
    args = ap.parse_args()
    if args.acl and args.port:
        ap.error("--acl only works with auto-detection")
    access = grant if args.acl else None
    if args.action == "recover":
        return recover(access)
    image = experiment(Path(args.action).resolve()) if args.action.endswith(".c") else None
    if image is None and args.action not in ("info", "head", "crash"):
        ap.error("expected info, head, crash or a .c file")
    port = args.port or detect()
    if access and not os.access(port, os.R_OK | os.W_OK):
        access(port)
    fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    try:
        tty.setraw(fd)
        termios.tcflush(fd, termios.TCIOFLUSH)
        info = exchange(fd, "?", "LAB1")
        if len(info) != 9:
            raise RuntimeError("Unexpected monitor protocol")
        if image is not None:
            if info[-1]:
                raise RuntimeError("Monitor still starting; wait two seconds")
            try:
                words = upload(fd, image)
            except (OSError, RuntimeError) as error:
                if isinstance(error, OSError) or str(error).startswith("Disconnected"):
                    os.close(fd)
                    fd = None
                    print(f"Experiment interrupted: {error}", file=sys.stderr)
                    recover(access)
                    raise SystemExit(1)
                raise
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
        if fd is not None:
            os.close(fd)


if __name__ == "__main__":
    try:
        main()
    except (OSError, RuntimeError) as error:
        sys.exit(str(error))
