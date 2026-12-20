# Post-Deploy Health Snapshot (`docs/perf/post-deploy.md`)

- **Deploy timestamp**: `2026-12-20T21:08:02+05:00` (`tag=verify-20261220-0745bba`, `commit=6423421`)
- **Idle window start**: `2026-12-20T21:08:57+05:00` (`IDLE_START_EPOCH=1797782937`)
- **Phase 6 attempt time**: ~`2026-12-20T21:19–21:20+05:00` (~10–11 minutes post-deploy)
- **Status**: **Blocked — SSH over Tailscale timed out after 3 retries** (stop rule honored; no further retries)

## Observed Reachability
- `tailscale status` (local host): `ztos linux active; relay`
- `tailscale ping --c=2 --timeout=5s ztos`: `timed out` × 2 (`no reply`)
- `ssh zerone@ztos` (attempts 1–3, `ConnectTimeout=10/15/15`): `Connection timed out` on port 22
- Likely cause: **unknown** (consistent with phone sleeping/Wi-Fi power save, battery drain, or Tailscale relay drop after 10 min idle; not confirmed without physical access)
- Dead-man timers: already canceled (`inactive`) at end of Phase 4 after all checks `(a)–(d)` passed in fresh SSH

## Comparison vs Phase 0 Baseline

| Metric | Phase 0 Baseline | Phase 4 Immediate Post-Deploy | Phase 6 (10-min Idle) |
|---|---:|---:|---:|
| Kernel | `7.3.0-exynos8895` | `7.3.0-exynos8895` | unknown (SSH timeout) |
| Available RAM (`free -m`) | `1823 MiB` | unknown (not sampled in Phase 4) | unknown (SSH timeout) |
| Top 10 by RSS | — | — | unknown (SSH timeout) |
| `zrnperfd` status | active | PID `526`, `/run/zrnperfd.status` `419 B` (`21:08:14`) | unknown (SSH timeout) |
| Thermal zones | — | — | unknown (SSH timeout) |
| Battery state | — | — | unknown (SSH timeout) |
| `systemctl --failed` | `0 loaded units listed` | `0 loaded units listed` | unknown (SSH timeout) |
| `journalctl -b -p err` count | — | — | unknown (SSH timeout) |
| `ztmetro` & `ztmetro.ctl` | running | PID `31231`, `CTL_OK` (`d2f25731c003c049`) | unknown (SSH timeout) |
| `greetd` / `ztos-bt-addr` / `bluetooth` | `greetd` active, `ztos-bt-addr` active | all `active`; `/run/user/1001/ztos-bt` `on=1` | unknown (SSH timeout) |
| ALSA `Output` | `'Speaker'` | `'Speaker'` | unknown (SSH timeout) |
| `ztos-rollback*` timers | none | canceled (`inactive`) | canceled in Phase 4 |

## Re-run Once `ztos` Wakes
```bash
ssh zerone@ztos 'free -m; echo ---; ps -eo pid,rss,comm --sort=-rss | head -n 11; echo ---; cat /run/zrnperfd.status; echo ---; systemctl --failed --no-pager; echo ---; journalctl -b -p err --no-pager -q | wc -l'
```
