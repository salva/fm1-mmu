"""Build the FM-1 lab monitor or a freestanding pi32v2 experiment."""
import hashlib
import os
from pathlib import Path
import re
import subprocess
import sys

HERE = Path(__file__).resolve().parent
OUT = HERE / "build"
BASE = Path("/home/salva/g/ml/tmp/g1-mm7I4yrQ")
TC = Path(os.environ.get("JIELI_TOOLCHAIN", BASE / "jieli-linux-toolchains-20260730.1"))
BSP = Path(os.environ.get("FM1_BSP", HERE.parents[1] / "h1/base/bsp"))
SDK = Path(os.environ.get("AC79_SDK", BASE / "sdk"))
OTA = Path(os.environ.get("FM1_OTA", HERE.parents[3] / "g1/app/build/loader/ota.bin"))


def compile_obj(source, name):
    dest = OUT / (name + ".o")
    subprocess.run([TC / "pi32v2/bin/clang", "-target", "pi32v2", "-Os",
                    "-fno-builtin", "-Wall", "-Wno-unused-function",
                    "-I", BSP / "chip", "-I", BSP / "boards/fm1",
                    "-I", HERE, "-I", OUT, "-c", source, "-o", dest], check=True)
    return dest


def link(name, script, objects, entry, address):
    elf = OUT / (name + ".elf")
    subprocess.run([TC / "pi32v2/bin/ld", "-T", script, "-e", entry, *objects, "-o", elf], check=True)
    listing = subprocess.check_output([TC / "common/bin/objdump", "-h", "-t", elf], text=True)
    (OUT / (name + ".map")).write_text(listing)
    symbols = {m[2]: int(m[1], 16) for m in re.finditer(r"^([0-9a-f]+) .*\s(\S+)$", listing, re.M)}
    if symbols.get(entry) != address:
        raise ValueError(f"{entry} must start at {address:#x}")
    return elf, symbols


def section(elf, name):
    dest = elf.with_suffix(name + ".bin")
    subprocess.run([TC / "common/bin/objcopy", "-O", "binary", "-j", name, elf, dest], check=True)
    return dest.read_bytes()


def experiment(source):
    OUT.mkdir(exist_ok=True)
    elf, _ = link("test", HERE / "probe.ld", [compile_obj(source, "test")], "probe", 0x01c20000)
    data = section(elf, ".probe")
    if not 4 <= len(data) <= 131072:
        raise ValueError("invalid experiment size")
    return data


def monitor():
    hello = experiment(HERE / "hello.c")
    (OUT / "hello.h").write_text("static const unsigned char hello[] = {" +
                                ",".join(map(str, hello)) + "};\n")
    hw = BSP / "examples/hwtest"
    script = (hw / "app.ld").read_text()
    old = "ORIGIN = 0x01C00000, LENGTH = 0x6000"
    if script.count(old) != 1:
        raise ValueError("unexpected BSP linker layout")
    # Keep the low 16 KiB free, and leave the crt0 status block at 0x1c07f00.
    ld = OUT / "monitor.ld"
    ld.write_text(script.replace(old, "ORIGIN = 0x01C04000, LENGTH = 0x3f00"))
    objs = [compile_obj(BSP / "chip" / (s + ".S"), s) for s in ("crt0", "fm1_vec", "fm1_isr")]
    objs.append(compile_obj(HERE / "monitor.c", "monitor"))
    elf, sym = link("monitor", ld, objs, "_start", 0x02000120)
    app = bytearray(section(elf, ".text"))
    for key, name in (("_rt_load", ".ram_text"), ("_data_load", ".data")):
        part = section(elf, name)
        if not part:
            continue
        at = sym[key] - sym["_start"]
        if not len(app) <= at <= 0x8dfbc - len(part):
            raise ValueError("invalid segment placement")
        app.extend(bytes([255]) * (at - len(app)))
        app.extend(part)
    if sym["_bss_end"] > 0x01c20000 or sym["_rt_start"] != 0x01c04000:
        raise ValueError("SRAM layout overlap")
    (OUT / "monitor.bin").write_bytes(app)
    sys.path.insert(0, str(BSP / "tools"))
    import fm1pkg
    fm1pkg.SDK = SDK
    ota = OTA.read_bytes()
    if hashlib.sha256(ota).hexdigest() != "4314438cd9cbdeed3f2565a5baaedada6060728f03f1b653acb62ba855eacfb5":
        raise ValueError("expected the reviewed G1 OTA loader")
    flash = fm1pkg.flash_image(bytes(app), fm1pkg.KEY)
    if len(flash) != 0x93000:
        raise ValueError("unexpected flash region")
    package = fm1pkg.ufw(flash, ota, "FM-1_472000100")
    (OUT / "monitor.fwsc").write_bytes(package)
    print(f"app {len(app)} bytes, package SHA256 {hashlib.sha256(package).hexdigest()}")


if __name__ == "__main__":
    monitor()
