# CPU0 instruction edges on the FM-1

These are separate from HMEM. [Upstream gaps at 705af5e](https://github.com/jvitkauskas/pi32v2-isa/blob/705af5ee5dc074e281ef0bc6e16976b4c97a6d3e/docs/GAPS.md)
list the halfword placement of `ld.w.npc.r` and the saturation limits of
`madd.mul2.prhrhi`. The [probe](monitor/isa_edges.c) runs in direct SRAM
on the `b36014` FM-1 with MMU Lab 0.1.1. From `monitor/`:

```sh
python3 lab.py isa_edges.c
printf '#define SEPARATE_REGISTER\n#include "isa_edges.c"\n' > build/edge_separate.c
python3 lab.py build/edge_separate.c
```

Raw results (hex; default first):

```text
01c20094 01c200b6 11223344 11223344 55667788 55667788 7fffffff 80000000 80000000 7fffffff 00000068 0000005e ffffffff 0000006a 00000068 ffffffff
01c20098 01c200ba 10203040 10203040 50607080 50607080 7fffffff 80000000 80000000 7fffffff 00000068 0000005e ffffffff 0000006a 00000068 ffffffff
```

## Four-byte register-offset load

Words 0–1 are instruction addresses. Words 2–5 alternate aligned and
shifted results for each offset. The default load uses `r0` as both
offset and destination; the second uses `r2` as offset. The instruction
bytes are `60 e8 00 00` and `60 e8 00 02`, respectively.

At `0x01C200B6`, offset 16, PC + 2 selects the marker at `0x01C200C8`
(`11223344`); PC + 6 would select `0x01C200CC` (`55667788`). Offset
20 selects the second marker, not the third (`13572468`). Moving the
instruction to `0x01C200BA` and using offsets 12 and 16 gives the same
selection with different data. Both aligned controls use PC + 4.

Thus `ld.w.npc.r` uses `(PC + 4) & ~3` before adding the register.
The [upstream model](https://github.com/jvitkauskas/pi32v2-isa/blob/705af5ee5dc074e281ef0bc6e16976b4c97a6d3e/tools/hwtest/semantics/m2.py#L253-L270)
rounds up instead. Its six-byte immediate form is consistent with
rounding the instruction end **down** as well, using length 6 rather
than 4. The present probe covers only the four-byte form.

## Dual multiply-add

Words 6–15 are five `(r0, r1)` pairs. Each lane adds twice its
corresponding 16-bit half of `r2`. Signed inputs near opposite limits
clamp to `7FFFFFFF` and `80000000` in both lane orders. Starting at
100 instead gives 104 and 94. Unsigned overflow clamps to `FFFFFFFF`
in either lane while the other lane still gives 106 or 104. This
checks result saturation, not flag behavior or parallel issue.
