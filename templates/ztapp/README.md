# `templates/ztapp` — ztOS Metro App Template

Starter template for building token-driven ztOS apps on `ZrnMetroCore` (`core/zrnmetrocore.h`).

## Build
```bash
make -j$(nproc)
# Or against an out-of-tree core checkout:
make CORE_ROOT=/tmp/s8-split2 -j$(nproc)
```

## Headless Render
```bash
./ztapp --render /tmp/ztapp-out
# Produces /tmp/ztapp-out/home.png and /tmp/ztapp-out/about.png
```

## Frame Telemetry & Touch Replay
```bash
ZTAPP_PERF=1 ./ztapp --render /tmp/ztapp-out          # writes /tmp/ztapp-frames.csv
ZTAPP_PERF=1 ZTAPP_TRACE=../../tests/edge/rapid_taps.trace ./ztapp
```

## Lifecycle Hooks
- `on_init()` — allocate state, enable `ZTAPP_PERF=1` CSV logging if requested.
- `on_frame()` — logs frame time and sends `ready <app_id>` to `$XDG_RUNTIME_DIR/ztmetro.ctl` on the first frame.
- `on_touch()` — dispatches widget actions (`activate`).
- `on_suspend()` — flushes state/logs when navigating away.
- `on_destroy()` — closes resources on exit.
