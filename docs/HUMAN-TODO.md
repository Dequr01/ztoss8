# Human Hands-On Test Checklist (`docs/HUMAN-TODO.md`)

Items from `ztmetro-src/HUMAN-TEST.md` and `docs/PENDING-S8-VERIFY.md` that cannot be fully validated over headless `--render` or automated `ctlpipe` traces and need live eyes/hands on the Galaxy S8.

## Already Verified Automatically on S8
- Native `aarch64` build (`ztmetro` with `-DHAVE_ZTOS_IAL` + `settings/ztsettings`), `7` warnings (`0` new vs `main`), `0` removed symbols, `+8` intended exports.
- `22/22` headless PNGs (`docs/gallery/baseline-s8/`): `main` vs `cleanup/split-2` back-to-back **`AE=0`** on all 22 screens (initial 90s-apart `status.png`/`shade.png` diffs were live battery % change at `x=565..587, y=20..78`).
- Live `/run/user/1001/ztmetro.ctl` commands (`state`, `clock`, `wallpaper_ink`, `applist`, `home`, `osk show`, `osk hide`): all returned in `5–10 ms` with unchanged `ztmetro` PID.

## Requires Human Hands on S8
- [ ] Start grid vertical inertia, overscroll feel, and turnstile entry/exit visual smoothness.
- [ ] Horizontal swipe Start ↔ App List, edge-swipe back/close, and Swivel A–Z board readability/feel.
- [ ] Long-press tile rearrange mode (`drag`, resize S/M/W, unpin, pin from App List) and tactile haptic feel (`hap()`).
- [ ] Physical Volume Up/Down keys + audio output sink switching sound verification.
- [ ] Physical Power button short-press lock/wake and long-press prompt.
- [ ] On-screen/hardware Back, Home, Search tap & long-press (`nav_hold`).
- [ ] Passcode pad unlock with real PIN (not touched by automation) and wrong-PIN shake visual.
- [ ] Action Center pull-down toggles: real Wi-Fi, Bluetooth, Flashlight LED, and L* brightness visual ramp.
- [ ] Active phone call proximity blanking at the ear (no accidental cheek touches).
- [ ] Physical 90°/270° rotation feel (`rot_step`), frosted bars, Cover-Flow & Icon Rail split divider drag.
- [ ] Typing in a real Wayland app via `zt_osk` (`text-input-v3` cursor tracking & dismissal).
- [ ] DotMatrix (`ztRetrofit`) visual appearance across home, lock, status, and nav.
- [ ] USB charger plug/unplug battery icon update (leaving `10-default-charge.conf` untouched).
- [ ] Review `feature/smooth-base` before merging to `main` (all 3 Phase 4 behavior/visible flags — `input_coalesce`, `instant_feedback`, `render_guard` — were reverted after failing A/B `p95` gates; only opt-in telemetry `perf_log` remains, default OFF).
