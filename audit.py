"""Check the WL82 SDK layout against actual FM-1 ELF files, offline."""

import argparse
import os
from pathlib import Path
import re
import subprocess


def register_check(sdk, clang):
    header = sdk / "include_lib/driver/cpu/wl82/asm/csfr.h"
    # csfr.h undefines its own helper before JL_HMEM_BASE is expanded.
    helper = next(line for line in header.read_text().splitlines()
                  if line.startswith("#define map_adr("))
    source = f'#include "csfr.h"\n{helper}\n'
    registers = {
        "JL_HMEM->CON": 0x01EE0300,
        "JL_HMEM->PAGE_END": 0x01EE0304,
        "corex2(0)->CACHE_CON": 0x01EEE008,
        "corex2(0)->DBG_MSG": 0x01EEE244,
        "corex2(0)->DBG_EN": 0x01EEE340,
        "corex2(0)->PRP_MMU_ERR_WID": 0x01EEE378,
        "corex2(0)->PRP_MMU_ERR_RID": 0x01EEE37C,
    }
    for expr, addr in registers.items():
        block, field = expr.split("->")
        base = "JL_HMEM_BASE" if block == "JL_HMEM" else "corex2_sfr_base"
        offset = f"__builtin_offsetof(__typeof__(*{block}), {field})"
        source += f'_Static_assert({base} + {offset} == {addr}, "{expr}");\n'
    subprocess.run([clang, "-target", "pi32v2", "-I", header.parent,
                    "-std=gnu11", "-fsyntax-only", "-x", "c", "-"],
                   input=source, text=True, check=True)
    for name, addr in registers.items():
        print(f"{addr:#010x}  {name}")


def reservations(cpu):
    for mode in ("sfc", "sdram"):
        script = (cpu / f"sdk_ld_{mode}.c").read_text()
        size = re.search(r"#if defined CONFIG_MMU_ENABLE\s+TLB_SIZE\s*="
                         r"\s*\((0[xX]\w+)\s*\*\s*(\d+)\);\s*#else\s*"
                         r"TLB_SIZE\s*=\s*0;\s*#endif", script)
        ram = re.search(r"ram0\(rwx\)\s*:\s*ORIGIN\s*=\s*(0[xX]\w+)"
                        r"\s*\+\s*TLB_SIZE\s*,", script)
        if not size or not ram:
            raise ValueError(f"Unrecognized {mode} linker layout; inspect manually")
        start = int(ram[1], 16)
        yield mode, start, start + int(size[1], 16) * int(size[2])


def sections(elf):
    listing = subprocess.check_output(["readelf", "-SW", elf], text=True)
    for line in listing.splitlines():
        row = re.match(r"\s*\[\s*\d+\]\s+(\S+)\s+\S+\s+(\w+)\s+\w+"
                       r"\s+(\w+)\s+\w+\s+(\S+)", line)
        if row and "A" in row[4]:
            start = int(row[2], 16)
            yield row[1], start, start + int(row[3], 16)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("elf", type=Path, nargs="+")
    args = parser.parse_args()
    sdk = Path(os.environ["AC79_SDK"])
    clang = Path(os.environ["JIELI_TOOLCHAIN"]) / "pi32v2/bin/clang"
    register_check(sdk, clang)
    cpu = sdk / "cpu/wl82"
    debug = (cpu / "debug.c").read_text()
    table = debug.split("debug_msg[32] = {", 1)[1].split("};", 1)[0]
    names = re.findall(r'"([^"]+)"', table)
    if len(names) != 32:
        raise ValueError("Unexpected debug message layout")
    mask = 0
    for bit, name in enumerate(names):
        if "_mmu_" in name:
            print(f"DBG_MSG[{bit}]  {name}")
            mask |= 1 << bit
    print(f"MMU status mask: {mask:#010x}")
    windows = list(reservations(cpu))
    for elf in args.elf:
        rows = list(sections(elf))
        if not rows:
            raise ValueError(f"No allocated sections found in {elf}")
        print(elf)
        for mode, low, high in windows:
            print(f"  {mode} hypothetical TLB [{low:#010x}, {high:#010x})")
            total = 0
            for name, start, end in rows:
                overlap = min(high, end) - max(low, start)
                if overlap > 0:
                    total += overlap
                    print(f"    {name}: {overlap} bytes")
            print(f"    sum of section overlaps: {total} bytes")


if __name__ == "__main__":
    main()
