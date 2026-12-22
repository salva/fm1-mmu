"""Build one named SRAM experiment at a time; save stdout as JSONL."""
import json
import os
import sys
import tty

import lab
from build import OUT, experiment


def words(*values):
    return ".byte " + ", ".join(str(x) for v in values for x in v.to_bytes(2, 'little')) + "\n"


def put(i, reg):
    return f"[r7+{4*i}] = {reg}\n"


def sample(i, reg):
    return f"r6 = {reg}\n" + put(i, "r6")


def cases():
    for op in (0x1c00, 0xdc00):
        yield f"alu{op:x}", ("r0 = 11\nr1 = 0\n" + words(op) +
                              "r1 += 1\n" + put(0, "r0") + put(1, "r1"))
    for b in range(2):
        yield f"inner{b}", (f"r1 = {b}\nr2 = 0\n" + words(0xe831, 0) +
                            "r2 += 1\n" + put(0, "r2"))
    for bit in (0, 1):
        body = ""
        for i, flags in enumerate((0, 2, 13, 15)):
            body += f"r0 = 0\nr1 = 0\npsr = {flags}\ncc = {bit}\n"
            body += sample(i*3, 'psr')
            body += "ifcs goto 1f\nr0 = 1\n1:\nifcc goto 2f\nr1 = 1\n2:\n"
            body += put(i*3+1, 'r0') + put(i*3+2, 'r1')
        yield f"cc{bit}", body
    for c in (0, 4):
        body = "r0 = 0x11223344\nr1 = 0x55667788\npsr = 15\n"
        for i, op in enumerate((0xe8d8, 0xe8d9, 0xe958)):
            count = 3 if i == 1 else 2
            body += sample(i*5, 'sp') + words(op+c, 3 if i != 2 else 0x28)
            body += sample(i*5+1, 'sp') + sample(i*5+2, 'psr')
            body += sample(i*5+3, '[sp]') + sample(i*5+4, '[sp+4]')
            body += f"sp += {count*4}\n"
        yield f"push{c}", body
    for mode in (0, 1, 14, 15, 16, 31):
        body = "r4 = 0x10000000\nr5 = 0x08000000\n"
        body += (f"r0 = 0x13579bdf\nr1 = 0x12569ade\npsr = 15\n"
                 + words(0xe1ff, 0x400 | mode) + ".rept 32\nnop\n.endr\n")
        for i in range(8):
            body += ("r0 = 0x13579bdf\nr1 = 0x12569ade\npsr = 15\n"
                     + words(0xe1ff, 0x40f) + ".rept 32\nnop\n.endr\n")
            body += put(2*i, 'r0') + put(2*i+1, 'r1')
        yield f"copex{mode}", body
    for count in (0, 1, 2, 3, 31, 32, 33, 63, 64):
        body = f"r2 = {count}\nr0 = 0\nrep r2 {{\nr0 += 1\n}}\n"
        yield f"rep{count}", body + put(0, 'r0') + put(1, 'r2')
    for i, insn in enumerate(("nop", "callns r0", "callns r1", "callns r2",
                              "callns r3", "rtss", "rtns", "gotoss 0")):
        body = "[--sp] = {r11-r8}\nr8 = rets\nr9 = reti\nr10 = retx\nr11 = rete\n"
        for j, reg in enumerate(('rets', 'reti', 'retx', 'rete')):
            body += f"{reg} = target{j}\nr{j} = target4\n"
        body += "psr = 15\n" + banks(0) + insn + "\ngoto target5\n"
        for j in range(6):
            body += f"target{j}:\nr5 = {j}\ngoto joined\n"
        body += "joined:\n" + banks(8) + put(7, 'r5')
        body += "rets = r8\nreti = r9\nretx = r10\nrete = r11\ncsync\n{r11-r8} = [sp++]\n"
        yield f"mode{i}", body
    yield "special", banks(0) + sample(7, 'sp') + banks(8) + sample(15, 'sp')
    # Each increment is a single 16-bit word. No memory writes in the blocks.
    for a in range(2):
        for b in range(2):
            setup = f"r0 = {a}\nr1 = {b}\nr2 = 0\nr3 = 0\nr4 = 0\n"
            for name, code in (
                ("ifif", words(0xe830, 0x4000, 0xe831, 0) + "r2 += 1\nr3 += 1\n"),
                ("ifrep", words(0xe830, 0x4000, 0x8200) + "r2 += 1\nr3 += 1\n"),
                ("repif", words(0x8120, 0xe831, 0) + "r2 += 1\nr3 += 1\n"),
                ("reprep", words(0x8120, 0x8200) + "r2 += 1\nr3 += 1\n")):
                yield f"{name}{a}{b}", setup + code + "r4 += 1\n" + \
                    put(0, "r2") + put(1, "r3") + put(2, "r4")


def traps():
    yield "unaligned", "r0 = [r2+0]\n", "r2 += 1\n"
    yield "btbclr", words(0x23), ""
    yield "pairalu", words(0xdc00) + "r1 += 1\n", ""
    for op in (0xe970, 0xe9f0, 0xec70):
        for sign in (0, 1):
            yield f"mul{op:x}{sign}", words(op, sign << 12 | 0x320), ""
    for op in range(0xe538, 0xe53e):
        for cond in (4, 14):
            yield f"v{op:x}_{cond}", words(op, cond), ""
    for op in (0xff04, 0xff0e, 0xff24, 0xff2e, 0xff44, 0xff4e):
        yield f"b{op:x}", words(op, 0, 1), ""
    for op in (0xff44, 0xff45, 0xff46, 0xff47, 0xff4e):
        yield f"f{op:x}", words(op, 128, 1), ""


def trap_source(insn, setup):
    asm = (".text\n.balign 4\n.globl exercise\nexercise:\n[--sp] = {r5-r4}\n"
           "r4 = 0\nr5 = 0\n" + setup + "csync\n.globl site\nsite:\n" + insn +
           ".rept 32\nr4 += 1\n.endr\n.globl landing\nlanding:\n{r5-r4} = [sp++]\nrts\n")
    return f'__asm__({json.dumps(asm)});\n#include "isa_trap.h"\n'


def banks(base):
    # Generic SR reads, including the unnamed banks. Do not write them.
    return "".join(words(0xe064, 0x6000 | n << 8) + put(base+j, 'r6')
                   for j, n in enumerate((4, 6, 7, 8, 9, 10, 11)))


def compile_case(body):
    asm = (".text\n.balign 4\n.globl run_case\nrun_case:\n"
           "[--sp] = {r7-r4}\nr7 = r0\n" + body +
           "{r7-r4} = [sp++]\nrts\n")
    return '#include "probe.h"\nextern void run_case(unsigned *);\n' + \
        f'__asm__({json.dumps(asm)});\n' + '''
PROBE {
    for (unsigned i = 0; i < 16; ++i) out[i] = 0;
    __asm__ volatile ("cli" ::: "memory");
    run_case(out);
    __asm__ volatile ("csync\\n\\tsti" ::: "memory");
    return 16;
}
'''


def execute(name, source, dual=False, offline=False):
    OUT.mkdir(exist_ok=True)
    path = OUT / "case.c"
    path.write_text(source)
    image = experiment(path, cpu1=dual)
    if offline:
        return
    port = lab.detect()
    if not os.access(port, os.R_OK | os.W_OK):
        lab.grant(port)
    fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    try:
        tty.setraw(fd)
        info = lab.exchange(fd, "?", "LAB1")
        if len(info) != 9 or info[2:6] != [0, 0x003f0030, 0x01000000, 0x01000002] or info[-1]:
            raise SystemExit(info)
        if lab.exchange(fd, "H", "HEAD") != [0x24495288]:
            raise SystemExit("Unexpected boot CRC")
        result = lab.upload(fd, image)
        print(json.dumps([name, " ".join(f"{v:08x}" for v in result)]), flush=True)
        if len(result) != 16:
            raise SystemExit("Probe declined or incomplete")
    finally:
        os.close(fd)


if __name__ == '__main__':
    suite = {name: compile_case(body) for name, body in cases()}
    suite.update({name: trap_source(insn, setup) for name, insn, setup in traps()})
    for name in sys.argv[1:]:
        if name in ('peer', 'recursive'):
            last = 2004 if name == 'recursive' else 2003
            execute(name, f'#define JOB 7\n#define LAST_LOCK {last}\n#include "cpu1.c"\n',
                    dual=True, offline='--build' in sys.argv)
        elif name != '--build':
            execute(name, suite[name], offline='--build' in sys.argv)
