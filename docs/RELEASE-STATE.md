# ztOS S8 (`dreamlte`) Release State

- **Branch**: `release/verify` (branched from `main` `efcc547`)
- **Merged**: `cleanup/split-2` (`46fd65e`), `feature/smooth-base` (`f8b8eea`), `fix/s8-system` (`76cf558`) — all 3 passed `ztbuild` container gates (`7` warnings, `0` new, `22/22 PNGs AE=0`)
- **S8 Target**: `zerone@ztos` (Tailscale MagicDNS; IP never written to repo)
- **Rollbacks Preserved**: `/usr/local/bin/ztmetro.pre-smooth`, `/var/backups/ztos-fix/`
- **Current Phase**: Phase 0 & 2 complete → Phase 1 (Repo parity & `restore-s8.sh`)

## Phase Checklist
- [x] Phase 0: Inventory (`docs/RELEASE-INVENTORY.md`, `docs/RELEASE-FLAGS.md`) & S8 health check (`22G` free, `0` failed units)
- [x] Phase 2: Assemble `release/verify` (3 merges, all `ztbuild` gates `AE=0`, `test_widgets` pass)
- [x] Phase 1: Repo parity (`18/18 MATCH`), updated `restore-s8.sh` (`bash -n` ok), added `scripts/parity-check.sh`
- [x] Phase 3: Native S8 build (`22.3s`, `7` warnings, `2,962,152 B`), `22/22` PNG render, **`13/13` edge**, `docs/perf/release.md` (0 regressions)
- [ ] Phase 4: Atomic deploy to `ztos` with backup + 6-min dead-man switch + optional `bluez-utils` check
- [ ] Phase 5: Human verification kit (`docs/HUMAN-VERIFY.md`, `scripts/verify-run.sh`, `scripts/rollback.sh`, `scripts/verify-report.sh`)
- [ ] Phase 6: 10-minute post-deploy idle health snapshot (`docs/perf/post-deploy.md`) & final report
