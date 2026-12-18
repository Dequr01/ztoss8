# ztmetro Second-Pass Split & Token Consolidation State

- **Branch**: `cleanup/split-2`
- **Current Phase**: PHASE 3 COMPLETE (`zt_shade` extracted)
- **Last Good Commit**: `306e1e7` (`zt_lockscreen`; `zt_shade` commit pending)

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

## Remaining Steps
- [ ] Phase 4: Extract `zt_coverflow`
- [ ] Phase 3: Extract `zt_shade`
- [ ] Phase 4: Extract `zt_coverflow`
- [ ] Phase 5: Header prune (59 single-module items, 6 dead macros, unified `FONT_*`/`TILT_*`)
- [ ] Phase 6: Token consolidation (`zt_tokens.h`, 1 module per commit, `TOKEN-DRIFT.md`)
- [ ] Phase 7: Docs sync (`MAP.md`, `COMPONENTS.md`, `AGENTS.md`, `PENDING-S8-VERIFY.md`)

## Failures / Skipped
- None
