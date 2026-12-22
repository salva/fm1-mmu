# AC79 / WL82: what older public SDKs actually expose

[Research index](README.md) · [MMU reference](MMU.md) · [Lab guide](experiments.md)

The three older snapshots below have the same MMU-related linker reservations
and fault reporting as local v1.2.1. **None yielded a usable WL82 translation
implementation**: no enable sequence, mapping API, table builder or TLB refill
routine surfaced. There is no evidence in this sample that v1.2.1 removed a
previously public driver. This does not establish what the silicon or ROM can do.

## Revisions checked

Links point to the inspected `cpu/wl82/sdk_ld_sfc.c` at each commit. Line
numbers are the `CONFIG_MMU_ENABLE` tests in that file and its sibling
`sdk_ld_sdram.c`, then the first MMU fault label in `debug.c`.

| Source | Commit | SFC / SDRAM / debug lines |
|---|---|---|
| GitHub mirror, `release/AC79NN_SDK_V1.0.3`, initial import 2022-02-23 (branch snapshot, not a tag) | [2f7775a8](https://github.com/jeffreywugz/fw-AC79_AIoT_SDK/blob/2f7775a826f32da017736a029a5dfc5bcc9b132a/cpu/wl82/sdk_ld_sfc.c#L12-L31) | 12 / 12 / 21 |
| Jieli Gitee `AC79NN_SDK_V1.0.2.1` | [b2286275](https://gitee.com/Jieli-Tech/fw-AC79_AIoT_SDK/blob/b2286275c76946ac9bcf3703048e53600e0c3d2d/cpu/wl82/sdk_ld_sfc.c#L12) | 12 / 11 / 21 |
| Jieli Gitee `AC79NN_SDK_V1.1.10_2023-12-11` | [64948846](https://gitee.com/Jieli-Tech/fw-AC79_AIoT_SDK/blob/64948846360e4eaa5986e7009affc14f513a3c49/cpu/wl82/sdk_ld_sfc.c#L16) | 16 / 12 / 28 |
| Local `/home/salva/g/ml/tmp/g1-mm7I4yrQ/sdk` HEAD = Gitee `AC79NN_SDK_V1.2.1_2023-12-13` | [d179b448](https://gitee.com/Jieli-Tech/fw-AC79_AIoT_SDK/blob/d179b4484759423312073f5fbb232501aa491047/cpu/wl82/sdk_ld_sfc.c#L16) | 16 / 12 / 34 |

## Evidence and limits

- **Placement.** Defining `CONFIG_MMU_ENABLE` reserves `0x1000 * 2` (8 KiB)
  for SFC or `0x2000 * 2` (16 KiB) for [SDRAM](https://github.com/jeffreywugz/fw-AC79_AIoT_SDK/blob/2f7775a826f32da017736a029a5dfc5bcc9b132a/cpu/wl82/sdk_ld_sdram.c#L12-L31)
  by moving `ram0` above `0x01c00000` and shrinking its length. Otherwise
  `TLB_SIZE` is zero. Only the two linker templates test the macro in the
  searched files. Defining it even as `0` selects the reservation. Neither
  the multiplier nor the size documents a page size or a per-core layout.
  Jieli's [v1.0.3 example build](https://doc.zh-jieli.com/AC79/zh-cn/release_v1.0.3/getting_started/project_download/download.html)
  lists `.ram0_data` at `01c00000`, consistent with no reservation in that build.
- **Hardware references.** The [mirror README:41](https://github.com/jeffreywugz/fw-AC79_AIoT_SDK/blob/2f7775a826f32da017736a029a5dfc5bcc9b132a/README.md#L41)
  and local README:41 advertise MMU functionality. `debug.c` names core 0/1
  read/write exceptions and peripheral faults. `include_lib/driver/cpu/wl82/asm/csfr.h:186–187`
  exposes read-only `PRP_MMU_ERR_WID/RID` (Git blob `d077099b65` in all four).
  These identify errors, not how to program translations.
- **Software hooks.** `include_lib/system/os/os_cpu.h:26` sets `OS_CPU_MMU`
  to 0 (blob `9c51e2b7c0` throughout). The [USB upgrade hook](https://github.com/jeffreywugz/fw-AC79_AIoT_SDK/blob/2f7775a826f32da017736a029a5dfc5bcc9b132a/apps/common/usb/device/msd_upgrade.c#L20-L32)
  defines `hw_mmu_disable()` with a weak, empty body (blob `bc345a1a5b`
  throughout). In v1.1.10 and v1.2.1, `apps/common/config/new_cfg_tool.c:180,187`
  declares and calls it before USB update; that caller adds no implementation.
- **Binary check.** The `ar` symbol indexes of `cpu/wl82/liba/{cpu,system}.a`
  contain no exported name matching `mmu` or `tlb` case-insensitively in any
  snapshot. The `cpu.a` Git blob prefixes in table order are `181a2f993f`,
  `4e7e2e8408`, `da239b5737`, `2354a33e4c`. This check cannot exclude internal,
  inlined or differently named operations.

For reproduction, use the peeled commits above ([vendor tags](https://gitee.com/Jieli-Tech/fw-AC79_AIoT_SDK/tags)).
The source search was `git grep -inE '(^|[^a-z])(mmu|tlb)' HEAD -- '*.c' '*.h' '*.S' '*.ld' '*Makefile' ':!**/wl80/**'`.
WL80 is a separate target in the old trees. This was a static comparison only.
