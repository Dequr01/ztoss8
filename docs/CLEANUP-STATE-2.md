# ztmetro Second-Pass Split & Token Consolidation State

- **Branch**: `cleanup/split-2`
- **Current Phase**: PHASE 5 COMPLETE (Header Prune + Shared `FONT_*`/`TILT_*`)
- **Last Good Commit**: `e4a93c0` (dead macros removed; shared tokens commit pending)

## Host Baseline (`ztbuild` Arch Linux x86_64)
- **Build Command**: `make ztmetro` (in `/tmp/ztmetro-build` copy)
- **Warnings (`-Wall`)**: `7` (`zt_notifications.c:340`, `zt_status.c:1412,1439`, `background-apps.h:91,92,99`, `zt_rearrange.c:231`)
- **Binary Size**: `2,774,304` bytes
- **Defined Globals (`nm -g --defined-only`)**: `578` symbols (`docs/host-symbols.txt` has 1,026 lines)
- **`ztmetro_internal.h` Lines**: `1483`
- **Headless Render**: `22/22` PNGs in `docs/gallery/baseline-host/` (`AE=0` stability across two runs)

## Completed Steps
- [x] Phase 0: Workspace check, `cleanup/split-2` branch, deterministic 22-PNG baseline, contact sheet
- [x] Phase 1: Extract `zt_navbar` (`105` lines; `0` new warnings, `0` symbol diffs, `22/22` PNGs `AE=0`)
- [x] Phase 2: Extract `zt_lockscreen` (`420` lines; `0` new warnings, `+5` intended exports, `22/22` PNGs `AE=0`)
- [x] Phase 3: Extract `zt_shade` (`529` lines; `0` new warnings, `+3` intended exports, `22/22` PNGs `AE=0`)
- [x] Phase 4: Extract `zt_coverflow` (`259` lines; `0` new warnings, `0` symbol diffs, `22/22` PNGs `AE=0`)
- [x] Phase 5: Header prune (47 single-module items in 5 batches, 6 dead macros removed, unified `FONT_*`/`TILT_*` in `core/zrn_shared_tokens.h`; `ztmetro` + `settings/ztsettings` gates passed)

## Remaining Steps
- [ ] Phase 6: Token consolidation (`zt_tokens.h`, 1 module per commit, `TOKEN-DRIFT.md`)
- [ ] Phase 6: Token consolidation (`zt_tokens.h`, 1 module per commit, `TOKEN-DRIFT.md`)
- [ ] Phase 7: Docs sync (`MAP.md`, `COMPONENTS.md`, `AGENTS.md`, `PENDING-S8-VERIFY.md`)

## Failures / Skipped
- None
