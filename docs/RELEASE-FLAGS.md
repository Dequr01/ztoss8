# ztOS Release Feature & Debug Flags (`docs/RELEASE-FLAGS.md`)

All experimental, diagnostic, and visual-change flags **default OFF** on `release/verify`.

| Flag | Default | Status | Purpose | How to Toggle |
|---|---|---|---|---|
| `perf_log` | `off` (`false`) | Shipped (opt-in telemetry) | Ring-buffer frame, input-latency, and launch TTID/TTFD CSV logging to `/run/ztmetro/` | `~/.config/ztmetro/config`: `perf_log = on`, env `ZTMETRO_PERF=1`, or ctl `perf on` / `perf off` |
| `input_coalesce` | N/A | **Reverted & removed** | Phase 4 candidate (vsync touch coalescing); regressed `p95` (`+0.39 ms`) | Removed from codebase |
| `instant_feedback` | N/A | **Reverted & removed** | Phase 4 candidate (skip press delay); regressed `p95` (`+0.20 ms`) and dropped frames | Removed from codebase |
| `render_guard` | N/A | **Reverted & removed** | Phase 4 candidate (skip occluded list prep / motion frost); regressed `p95` (`+0.57 ms`) | Removed from codebase |
| `demo_tiles` | `off` (`false`) | Shipped (dev/demo) | Replaces Start tiles with demo layout | `~/.config/ztmetro/config`: `demo_tiles = on` |
| `slow_motion` | `off` (`false`) | Shipped (dev/debug) | Slows shell animations 5× for visual inspection | `~/.config/ztmetro/config`: `slow_motion = on` |
| `show_touches` | `off` (`false`) | Shipped (dev/debug) | Draws touch indicator dots on screen | `~/.config/ztmetro/config`: `show_touches = on` |
| `frost` (`frost_off`) | `1` (`frost_off = false`) | Shipped (user config) | Set `frost = 0` to disable bar frosted glass blur | `~/.config/ztmetro/config`: `frost = 0` (live on `SIGHUP`) |
| `ZMC_TRACE` | unset (off) | Shipped (`ZrnMetroCore` env) | Prints app startup milestone timings to stderr | `ZMC_TRACE=1 <app>` |
| `ZTMETRO_PERFLOG` | unset (off) | Shipped (`ZrnMetroCore` env) | Prints per-page draw timings to stderr | `ZTMETRO_PERFLOG=1 <app>` |
| `ZTAPP_PERF` | unset (off) | Shipped (`templates/ztapp`) | Writes CSV frame times to `/tmp/ztapp-frames.csv` | `ZTAPP_PERF=1 ./ztapp` |
