# `feature/smooth-base` State

- **Branch**: `feature/smooth-base` (branched from `cleanup/split-2` `46fd65e`)
- **S8 Target**: `zerone@192.168.100.47` (`aarch64`, kernel `7.3.0-exynos8895`, `wlroots 0.20.2`, `ztos-ial 0.2.3`)
- **S8 Rollback Binary**: `/usr/local/bin/ztmetro.pre-smooth`
- **Current Phase**: PHASE 2 COMPLETE → Starting Phase 4 (Base Improvements, A/B on S8)

## Phase Checklist
- [x] Phase 0: Preflight (workspace `/home/defey/work/ztos-s8`, S8 connected via SSH key, restructure status reviewed)
- [x] Phase 1: Verify `cleanup/split-2` on S8 (`22/22` PNGs `AE=0` back-to-back, `0` new warnings, `+8` intended exports, `ctlpipe` healthy, `docs/HUMAN-TODO.md` written)
- [x] Phase 2: Measurement tools (`zt_perf.c/.h`, `touch_record.py`/`touch_replay.py`, `scripts/perf-report.sh`, `scripts/s8-bench.sh`, `docs/perf/baseline.md`)
- [x] Phase 3: Commit `docs/RESEARCH.md` (`214786e`)
- [ ] Phase 4: Base improvements (flag-gated, 5× ON vs 5× OFF A/B on S8)
- [ ] Phase 5: Edge-case harness (`tests/edge/`, 13 scenarios, fix failures)
- [ ] Phase 6: App-building base (`templates/ztapp/`, `scripts/dev.sh`, shared `core/zrnmetrocore` widgets, `docs/APP-GUIDE.md`, `AGENTS.md`)
