# Similar-Error Sweep & Journal Audit (`docs/SWEEP.md`)

## 1. Codebase Bug-Class Audit (`ztmetro-src/`)

| Location (`file:line`) | Class | Risk | Status |
|---|---|---|---|
| `zt_input.c:981` (`server->shade_h`) | Class 1: Dual-writer animated position (missing `anim_stop` before drag write) | Medium (touch during shade snap race) | **Fixed** (`anim_stop` added in Phase 4) |
| `zt_input.c:823` (`server->drop`), `L819` (`server->switch_x`) | Class 1: Dual-writer animated position (missing `anim_stop` before drag write) | Medium (switcher drag mid-snap race) | **Fixed** (`anim_stop` added in Phase 4) |
| `zt_input.c:866,878,881` (`server->cf_drop`, `server->cf_x`) | Class 1: Dual-writer animated position (missing `anim_stop` before drag write) | Medium (Cover-Flow drag mid-snap race) | **Fixed** (`anim_stop` added in Phase 4) |
| `zt_input.c:904` / `zt_passcode.c:142` (`server->lock_y`) | Class 1: Dual-writer animated position + keypad slide-down bug | High (lockscreen broken) | **Fixed** (Phase 1 single-owner state machine) |
| `zt_input.c:1044` (`server->page`), `L927` (`server->note_swipe_x`) | Class 1: Checked | Low | Already protected (`snap()` / `anim_stop()`) |
| `settings/ztsettings.c:4368` (`ACT_MEDIA_VOL_STEP`) | Class 2: Process spawn (`pactl`) in slider drag | High (`fork=20, execvp=10` per drag) | **Fixed** (Phase 2b coalesced `libpulse.so.0` worker) |
| `zt_config.c:484` (`backlight_set`) | Class 2: Synchronous `ztmetro.brightness` temp file write+rename on compositor thread | High (`open_bri=10`, `p95=12.44 ms`) | **Fixed** (Phase 2c moved to `bl_thread`, cached `bl_sysfs_writable`) |
| `zt_config.c:302-322` (`bl_thread`, `BL_CTL`) | Class 2: `brightnessctl` fork/exec on worker thread | Medium (`root:root` sysfs prevents direct write) | Reported (runs off compositor thread; no root udev change made) |
| `sound/ztsound.c:90-102` (`send_line`) | Class 2: Checked | Low | Already non-blocking `SOCK_DGRAM` `MSG_DONTWAIT` |
| `core/zrnmetrocore.c:4095-4151` (`slider_set` / `draw_slider_live`) | Class 3: Uncoalesced `present()` + quantized thumb | High (discrete jumps + redundant updates) | **Fixed** (Phase 2a continuous `slider_live_frac`, 1/frame coalescing, SHM slider damage rect) |
| `zt_input.c:515,1310,1335` (`draw_shade`) | Class 3: Full shade redraw on tap/media toggle | Low (event-only, not touch-move) | Reported (not in drag hot path) |
| `modemd/ztoscorenetworkingd.c:1402` | Log mismatch: logs `WCDMA/GSM (0x03)` while sending `0x0b` | Low (misleading diagnosis) | **Fixed** (Phase 4) |

## 2. Redacted S8 Journal Warnings (`journalctl -b -p warning..alert`, filtered)
Total matching warning lines: **`9`**.

| Count | Message (redacted) | Disposition |
|---:|---|---|
| 1 | `ztos-sensorhub.service: Failed with result 'exit-code'.` | Reported (transient/historical; not in `systemctl --failed`) |
| 1 | `systemd-networkd-wait-online.service: Failed with result 'exit-code'.` | Reported (pre-existing post-reboot baseline; untouched) |
| 2 | `Process <pid> (ztsettings) of user 1001 dumped core.` *(+ 4 backtrace lines)* | From Phase 2 `LD_PRELOAD` `/tmp/syscall_trace.so` baseline probe (`29144`/`29167`); `0` crashes in normal or post-fix runs |
| 1 | `Detected unsafe path transition / (owned by alarm) -> /run (owned by root) during canonicalization of run/ztoscorenetworking.` | Reported (pre-existing GSI rootfs ownership; untouched) |

*(Note: `ztoscorenetworkingd` logs `Voice Call` and `CP_AUDIO_SLSI_SWA.bin` messages at info/stderr level; see `docs/modem/VOICE-DIAGNOSIS.md`.)*
