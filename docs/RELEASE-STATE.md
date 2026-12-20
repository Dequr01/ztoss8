# ztOS S8 (`dreamlte`) Release State

- **Branch**: `release/verify` (branched from `main` `efcc547`)
- **Merged**: `cleanup/split-2` (`46fd65e`), `feature/smooth-base` (`f8b8eea`), `fix/s8-system` (`76cf558`) — all 3 passed `ztbuild` container gates (`7` warnings, `0` new, `22/22 PNGs AE=0`)
- **S8 Target**: `zerone@ztos` (Tailscale MagicDNS; IP never written to repo)
- **Rollbacks Preserved**: `/usr/local/bin/ztmetro.pre-smooth`, `/var/backups/ztos-fix/`
- **Current Phase**: Phase 0–5 complete; Phase 6 **blocked (SSH timeout after 3 retries)** — stop rule honored

## Phase Checklist
- [x] Phase 0: Inventory (`docs/RELEASE-INVENTORY.md`, `docs/RELEASE-FLAGS.md`) & S8 health check (`22G` free, `0` failed units)
- [x] Phase 2: Assemble `release/verify` (3 merges, all `ztbuild` gates `AE=0`, `test_widgets` pass)
- [x] Phase 1: Repo parity (`18/18 MATCH`), updated `restore-s8.sh` (`bash -n` ok), added `scripts/parity-check.sh`
- [x] Phase 3: Native S8 build (`22.3s`, `7` warnings, `2,962,152 B`), `22/22` PNG render, **`13/13` edge**, `docs/perf/release.md` (0 regressions)
- [x] Phase 4: Atomic deploy to `ztos` (`d2f25731c003c049`) with backup (`/var/backups/ztos-release/20261220-210801/`), dead-man passed & canceled, `bluez-utils 5.88-1` installed & verified
- [x] Phase 5: Human verification kit (`docs/HUMAN-VERIFY.md`, `scripts/verify-run.sh`, `scripts/rollback.sh`, `scripts/verify-report.sh`)
- [!] Phase 6: 10-minute post-deploy idle health snapshot blocked (`zerone@ztos` timed out after 3 SSH retries + `tailscale ping` timed out; recorded in `docs/perf/post-deploy.md`)
