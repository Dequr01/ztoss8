# ztOS S8 (`dreamlte`) Fix2 State (`docs/FIX2-STATE.md`)

- **Branch**: `fix/lock-slider-modem` (branched from `release/verify` `32332da`)
- **Transport**: `lan` (USB `172.16.42.1` did not answer SSH; IPs never written to repo)
- **Live Deployed Release**: `tag=verify-20261220-0745bba`, `commit=6423421`, `ztmetro` `d2f25731c003c049`
- **Baseline Failed Units**: `1` (`systemd-networkd-wait-online.service`, post-reboot pre-existing)
- **Current Phase**: Phase 0 complete → Phase 1 (Lockscreen Lumia-style single strip)

## Phase Checklist
- [x] Phase 0: Preflight, branch `fix/lock-slider-modem`, host & S8 baseline checks
- [ ] Phase 1: Lockscreen spec (`docs/LOCKSCREEN-SPEC.md`), single-strip state machine, 11 edge tests, `docs/gallery/lock-states/`
- [ ] Phase 2: Slider jitter reproduction, measurement (`docs/perf/slider-jitter.md`), raw-finger continuous thumb + coalesced `libpulse` worker
- [ ] Phase 3: Modem voice registration diagnosis (`docs/modem/VOICE-DIAGNOSIS.md`) + `ztos-hw-test` Radios tab fix
- [ ] Phase 4: Similar-error sweep (`docs/SWEEP.md`), drag-control edge tests, journal warning sweep
- [ ] Phase 5: `ztbuild` gates, native S8 build/bench, atomic deploy with 6-min dead-man switch, `docs/HUMAN-VERIFY.md`, tag `fix2-<date>-<shorthash>`
