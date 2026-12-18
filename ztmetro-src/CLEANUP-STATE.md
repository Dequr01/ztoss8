# ztmetro.c Cleanup State

- **Branch**: `cleanup/ztmetro-split` (pre-cleanup snapshot on `wip-before-cleanup`)
- **Current Phase**: Phase 1 complete -> Phase 2 (SPLIT-PLAN)
- **Last Good Commit**: `f71e338` (Phase 0 baseline)

## Baseline (clean native build on S8 `zerone@192.168.100.99`)
- **Source**: `ztmetro-src/ztmetro.c` (23,689 lines, sha256 `b2881ea86b3eabf62802c0d7d0f0b762d1db6edcda6b2d12925fed092d5898b4`)
- **Build Command**: `make -C /tmp/ztmetro-src ztmetro`
- **Build Time**: `2m10.398s` real (`2m5.854s` user, `0m0.887s` sys)
- **Binary Size**: `2,222,192` bytes
- **Warnings (`-Wall`)**: `11` warnings recorded in `baseline-warnings.txt`
- **Defined Globals (`nm -g --defined-only`)**: `110` symbols recorded in `baseline-symbols.txt`
- **Headless Smoke Test (`--render`)**: `exit=0`, 22 PNGs (`android-compiling.png`, `authentication-retry.png`, `authentication.png`, `hyperscan-query.png`, `hyperscan.png`, `keyboard-terminal.png`, `keyboard-trackpad.png`, `keyboard.png`, `lock.png`, `nav.png`, `sensorhub_fail.png`, `shade.png`, `splash.png`, `status.png`, `tile-0.png`..`tile-7.png`)

## Modules Done
- (none yet)

## Modules Remaining
- To be populated in Phase 2 (`SPLIT-PLAN.md`)

## Failures
- (none)
