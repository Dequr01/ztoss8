# Building a New ztOS App in 10 Steps (`docs/APP-GUIDE.md`)

Build consistent, smooth, token-driven Metro apps on `ZrnMetroCore` without duplicating shell code.

1. **Copy the template**: `cp -r templates/ztapp ztmetro-src/<yourapp>` and rename `APP_ID`, `.title`, `.caps`, and `Makefile` target.
2. **Use design tokens only**: Import `core/zrnmetrocore.h` and size/space/type everything with `ZMC_MARGIN`, `ZMC_SPACE_*`, `ZMC_ROW_H`, `ZMC_TYPE_*`, and `ZMC_ANIM_*`. Avoid hardcoded UI literals.
3. **Reuse shared widgets**: Prefer `zmc_header`, `zmc_section`, `zmc_hero`, `zmc_switch`, `zmc_entry`, `zmc_button`, `zmc_divider`, and the pure-Cairo helpers in `core/zrn_widgets.h` (`zmc_media_controls_draw`, `zmc_app_badge_draw`, `zmc_searchbox_draw`).
4. **Wire lifecycle hooks**: Keep state setup in `on_init()`, frame telemetry + first-frame `ready` notification in `on_frame()`, actions in `on_touch()`, flushing in `on_suspend()`, and cleanup in `on_destroy()`.
5. **Signal instant first frame**: On the first rendered frame, write `ready <app_id>\n` to `$XDG_RUNTIME_DIR/ztmetro.ctl` so `ztmetro` logs TTFD cleanly and ends any launch transition.
6. **Keep `--render <dir>` working**: Render every page headlessly to PNG via `zmc_render_png()` so UI diffs can be checked with `compare -metric AE` without touching the live phone screen.
7. **Instrument frame times (opt-in)**: Keep `ZTAPP_PERF=1` (off by default) emitting CSV `seq,page,dur_ms` rows so regressions show up immediately.
8. **Support touch trace replay**: Honor `ZTAPP_TRACE=<file>` to replay recorded `t_ms,ev,slot,x,y` gestures deterministically.
9. **Iterate with `scripts/dev.sh`**: Run `./scripts/dev.sh <app>` for incremental sync, S8 native build, headless screenshot render, and frame stats in seconds.
10. **Verify before committing**: Build natively on the S8 with 0 new warnings, compare `--render` PNGs (`AE=0` for behavior-preserving changes), and run `tests/edge/run_edge.sh` if the change touches shell integration.
