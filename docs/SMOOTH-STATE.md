# `feature/smooth-base` State

- **Branch**: `feature/smooth-base` (branched from `cleanup/split-2` `46fd65e`)
- **S8 Target**: `zerone@192.168.100.47` (`aarch64`, kernel `7.3.0-exynos8895`, `wlroots 0.20.2`, `ztos-ial 0.2.3`)
- **S8 Rollback Binary**: `/usr/local/bin/ztmetro.pre-smooth`
- **Current Phase**: COMPLETE (deployed to S8 PID `627084`; all gates & final checks passed)

## Phase Checklist
- [x] Phase 0: Preflight (workspace `/home/defey/work/ztos-s8`, S8 connected via SSH key, restructure status reviewed)
- [x] Phase 1: Verify `cleanup/split-2` on S8 (`22/22` PNGs `AE=0` back-to-back, `0` new warnings, `+8` intended exports, `ctlpipe` healthy, `docs/HUMAN-TODO.md` written)
- [x] Phase 2: Measurement tools (`zt_perf.c/.h`, `touch_record.py`/`touch_replay.py`, `scripts/perf-report.sh`, `scripts/s8-bench.sh`, `docs/perf/baseline.md`)
- [x] Phase 3: Commit `docs/RESEARCH.md` (`214786e`)
- [x] Phase 4: Base improvements (STOPPED at 3/3 consecutive fails: `input_coalesce`, `instant_feedback`, `render_guard` all reverted)
- [x] Phase 5: Edge-case harness (`tests/edge/`, Fix 1 `93a0309`, final S8 run **`13/13 PASS`**)
- [x] Phase 6: App-building base (`templates/ztapp/`, `scripts/dev.sh` `4.03s`, `core/zrn_widgets.h` + 3 `AE=0` migrations, `docs/APP-GUIDE.md`, `ztmetro-src/AGENTS.md`)
