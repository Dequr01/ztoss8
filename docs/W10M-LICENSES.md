# W10M License Summary

Source: `ztmetro-src/w10m/LICENSE` and `ztmetro-src/w10m/THIRD-PARTY.md` (vendored from `WindySha/WinDroid`).

| Component | License | Allowed | Not Allowed |
| --- | --- | --- | --- |
| `ztmetro-src/w10m/kernel/` (PocketNT fork) | GPL-3.0 | Modify, build, run, redistribute with source & GPL-3.0 terms | Closed-source redistribution without corresponding source |
| `ztmetro-src/w10m/host/` (`ztos-w10m-host`) | GPL-3.0 (repo terms / links protocol from PocketNT) | Modify, build, run, redistribute with source | Proprietary relicensing |
| `kernel/third_party/dynarmic` | 0BSD | Use, modify, redistribute freely | — |
| `.../externals/boost` | BSL-1.0 | Use, modify, redistribute with notice | — |
| `.../externals/fmt`, `mcl`, `oaknut`, `robin-map` | MIT | Use, modify, redistribute with copyright notice | — |
| `pack-ref/zlib` | zlib | Use, modify, redistribute with notice | Misrepresenting origin |
| `windows.w10p` (Microsoft W10M build 10.0.15254 ARM64) | Proprietary Microsoft software | Personal study/testing on own device from WinDroid GitHub Releases | Committing to git, redistributing, hosting elsewhere, or shipping in product builds |

## Operational Rules
- `*.w10p` is listed in `.gitignore` and stored outside the repo (`/home/defey/.cache/ztos-w10m/` on PC, `/var/lib/ztos-w10m/` on S8).
- Never commit unpacked Windows binaries, registry hives, or `.w10p` packs to git.
