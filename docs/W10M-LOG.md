# W10M First-Boot Log

## 2026-12-30 — Phase 0: Preflight
- Connected to S8 via Tailscale host `ztos`.
- Uptime: `48 min`, load `0.70, 0.47, 0.40`, `/` free `22G` (`54%`), RAM `2.2Gi` available / `3.4Gi` total, swap `3.5Gi` free.
- Baseline failed units: `ztos-update-check.service`.
- Running shell: `/usr/local/bin/ztmetro` (PID `632`, `zerone` UID `1001`, ctl `/run/user/1001/ztmetro.ctl`).
- Device groups: `/dev/dri/card1,card2` (`video 660`), `/dev/dri/renderD128` (`render 666`), `/dev/input/event0` (`input 660`), `/dev/video0` (`video 660`).

## 2026-12-30 — Phase 1: Image Match & License
- Vendored WinDroid `THIRD-PARTY.md`: PocketNT commit `757a4b8bf4e1`, WinDroid `main` (`0.7.10-beta2`).
- `v0.7.9/update.json` specifies `"imageTag": "v0.7.6"`.
- Downloaded `https://github.com/WindySha/WinDroid/releases/download/v0.7.6/windows.w10p` (672,366,957 bytes) to `/home/defey/.cache/ztos-w10m/windows.w10p`.
- Verified SHA-256 on PC: `699642fe3120616318868dd790d2729b856e0faeaf6e6513431a5ec1a80624f9` (exact match).
- Added `*.w10p` to `.gitignore`; wrote `docs/W10M-LICENSES.md`.

## 2026-12-30 — Phase 2: Prepare S8
- Created system user `w10m` (`uid=961`, groups: `audio,input,render,video`, no sudo, `/usr/sbin/nologin`).
- Installed `/usr/local/bin/{pocketnt,pntsetup,ztos-w10m-host,ztos-w10m-session,w10m-pack}` and hardened `/etc/systemd/system/ztos-w10m.service`.
- `ldd`: `pocketnt` static (`not a dynamic executable`); `pntsetup`, `ztos-w10m-host`, `w10m-pack` all libs resolved.
- `sudo -u w10m /usr/local/bin/ztos-w10m-host --self-test` → `PASS`.
- Built `w10m-pack` natively on S8 (`cargo build --release --locked`, with `crates/w10m-image/src/regf.rs` from upstream).
- Rsynced `windows.w10p` to `/var/lib/ztos-w10m/windows.w10p` (10.5 MB/s) and verified matching SHA-256 on S8.
- Unpacked with `w10m-pack unpack`: 7,650 files, 2,611,233,045 bytes (`2.5G`), 63 blocks, 5 threads, `106.3 s`; `/` free `19G`.
- Copied `overlay/` onto `/var/lib/ztos-w10m/drive/c/` and `chown -R w10m:w10m /var/lib/ztos-w10m`.
- Started `w10m-inhibit.service` (`systemd-inhibit --what=sleep:idle`).

## 2026-12-30 — Phase 3: First Boot (Dead-Man Protected)
- Backup created at `/var/backups/ztos-w10m/20261230-163548/` with verified `restore.sh`.
- Armed `w10m-deadman.timer` (15 min) before stopping `greetd`.
- Stopped `greetd`, started `ztos-w10m.service` (as `w10m`, `StandardInput=null`).
- Host initialized cleanly on first try:
  - `[w10m-drm] selected /dev/dri/card1 (1440x2960, conn=40, crtc=38)`
  - `[w10m-drm] using dumb-buffer CPU presenter (split/fallback)`
  - `[w10m-portal] listening on http://0.0.0.0:8080`
  - `[w10m-input] haptics device: /dev/input/event1`
  - `[w10m-cam] discovered 2 V4L2 capture device(s)`
  - `[w10m-ipc] daemon bridge listening on http://127.0.0.1:47100`
- Boot telemetry (10 s interval, stopped at t=180 s on user reboot request):
  - `t=10s`: procs=8, load=3.36, mem=1137/3516MB (avail 2378MB), big=54.0°C, lit=55.0°C, gpu=56.0°C, batt=49% (+1084mA), presents=1
  - `t=20s`: procs=19, load=3.99, mem=1468/3516MB (avail 2048MB), big=56.9°C, lit=57.9°C, gpu=57.0°C, batt=49% (+985mA), presents=1 (`win32kbase.sys` loaded)
  - `t=60s`: procs=22, load=4.88, mem=1777/3516MB (avail 1739MB), big=54.0°C, lit=54.0°C, gpu=55.0°C, batt=49% (+1018mA), presents=1 (screenshot saved)
  - `t=100s`: procs=22, load=5.16, mem=1992/3516MB (avail 1523MB), big=56.0°C, lit=56.9°C, gpu=57.0°C, batt=50% (+989mA), presents=16
  - `t=120s`: procs=22, load=4.06, mem=1997/3516MB (avail 1518MB), big=53.1°C, lit=54.0°C, gpu=55.0°C, batt=50% (+1022mA), presents=36
  - `t=150s`: procs=22, load=2.80, mem=2003/3516MB (avail 1512MB), big=51.1°C, lit=52.1°C, gpu=53.0°C, batt=50% (+946mA), presents=56
  - `t=180s`: procs=22, load=1.74, mem=2014/3516MB (avail 1502MB), big=52.1°C, lit=53.1°C, gpu=53.0°C, batt=50% (+943mA), presents=77 (reached 86 before reboot)
- Visual screenshot (`1440x2560` RGB) confirmed unmodified W10M 10.0.15254 OOBE `Welcome` screen (`English (United States)`, `Emergency call`, `Next`, Back/Start/Search nav bar, status bar icons).
- Stopped `w10m-deadman.timer` and `w10m-inhibit.service`, confirmed `ztos-w10m.service` is `disabled`, and ran `sudo reboot` per user request.
- Root cause of non-working touch: `socket_client.cpp:send_touch()` sent `T <id> <x> <y> <action>`, whereas `rim.cpp:touch_line()` expects `T <ms> <count> <id> <d|m|u|c> <x> <y>`.

## 2026-12-30 — Phase 0 (Post-Reboot), Phase 1 (Pristine), Phase 2 (Touch), Phase 3 (Display), Phase 4 (OOBE)
- **Post-reboot check**: saved to `docs/perf/post-reboot.md` (0 failed units, `systemd-analyze` 12.713 s, `ztos-bt-addr` before `bluetooth.service`, `ALSA Output = Speaker`, Tailscale online, `wlp1s0` connected, `ztmetro` PID 648 + `/run/user/1001/ztmetro.ctl`).
- **Pristine snapshot**: `/var/lib/ztos-w10m/drive.pristine` created via `cp -a --reflink=auto` (16G free after snapshot; 15G free during test). Added `scripts/w10m-reset.sh`.
- **Touch protocol spec (`kernel/src/win32k/rim.cpp:touch_line()`)**:
  - Line format: `T <ms> <count> [<id> <d|m|u|c> <x> <y>]...`
  - `ms`: monotonic millisecond timestamp (unsigned 64-bit).
  - `count`: number of fingers listed (`0..10`, `kFingers`); any previously active finger omitted from the list is automatically lifted.
  - `id`: contact slot ID (0..9).
  - `state`: `'d'` down, `'m'` move, `'u'` up, `'c'` cancel (sets `cancelled = true` on `Moment`).
  - `x, y`: W10M surface coordinates, clamped to `0..screen_w()-1` × `0..screen_h()-1`.
  - Ring capacity: `64` moments (`Screen::kRing`). Host coalesces motion to `>=8 ms` (`<=125 Hz`).
- **Touch fix & tests**:
  - Implemented `format_touch_frame()` / `send_touch_frame()` in `socket_client.cpp` and multi-slot `flush_touch()` in `input_bridge.cpp`.
  - Expanded `--self-test` covers single touch, two fingers, cancel, and `map_touch_for_mode()` (corners, center, bars) for `letterbox`, `stretch`, and `crop`. PASS on both `qemu-aarch64-static` and S8 (`sudo -u w10m`).
  - Injected tap on `Date and time` `Next` (`1080, 2270`): `changed=1`, `latency_ms=71`, SHA-256 `a9d333c8...` -> `a6fc6b62...`.
  - Physical user touch confirmed working (user tapped through `Legal`, `Date and time`, and toggled `Choose settings` privacy switches).
- **Display mode results** (35-min `w10m-deadman.timer` armed first):
  - `POCKETNT_SCREEN_SIZE=1440x2960`: W10M compositor `dwm.exe` exited with `0xe0554958` (`"UIX"`) after 15 s — **refused**.
  - `1440x2560` + `letterbox`: crisp 16:9, 200 px black bars top/bottom, exact touch (bars ignored).
  - `1440x2560` + `stretch`: fills full `1440x2960` edge-to-edge cleanly, zero clipping, subtle 1.15× vertical stretch, exact touch. **Selected as default.**
  - `1440x2560` + `crop`: clips left & right edges (`"Date and time"` -> `"ate and time"`), unusable.
  - Panel screenshots saved in conversation scratch directory (not committed).
- **OOBE steps**:
  - `Welcome` -> `Legal` -> `Date and time` -> `Choose settings` (`tap 1080 2250`, `changed=1`, `latency_ms=934`) -> `Cortana` (`Not now`, `tap 180 1910`, `changed=1`, `latency_ms=741`) -> `Apps` (inbox app install spinning).
  - No credentials entered; no account-mandatory blocker hit yet.
  - Found crash in inbox-app-install child processes: `pn::sys_NtAccessCheck(pn::Call&)` (`token.cpp`) segfault at `addr=0x988` (`0xc0000005`).
- **Quick checks & metrics** (during `Apps` step, `stretch` mode):
  - `presents=4085`, `procs=23`, `load=12.36 11.32 6.44`, `mem=2087/3516MB (avail 1429MB)`, `big=56.9°C`, `lit=57.9°C`, `gpu=57.0°C`, `batt=61%`, `curr=+804 mA`.
  - Power key inject: `powered=0` then `powered=1` (verified in journal & `host-stats.txt`).
  - Volume key inject (`175 1/0`): injected cleanly; HUD not visible on `Apps` screen (may be suppressed during OOBE).
  - Swipe FPS (`Apps` screen): `delta_presents=0 fps=0.0` (Start screen not yet reached).
  - PipeWire audio: `/run/user/1001` is `0700 zerone`, blocking `w10m` from reaching `pipewire-0` (`0666`).
  - Wi-Fi: `wlp1s0:wifi:connected` matches Wi-Fi icon shown in W10M status bar.
  - Rotation: `unknown`.
- **Service left running** with `w10m-deadman.timer` active (`17:24:52 PKT`).
- **READY FOR HANDS**

## 2026-12-30 — NtAccessCheck Fix, Provisioning to Start, Flicker Fix, Audio Socket & Mali-G71 GPU
- **Phase 0 (Pre-fix Crash & Flicker Counts)**:
  - `60` identical `NtAccessCheck` crashes in `11.79 min` (`5.09/min`, `addr=0x988 pc=0x4e0ff4 lr=0x553018`).
  - `dwm` restarts: `1` (`0.08/min`, `0xe0464645`).
  - `presents/s` average: `8.10` (`5725 / 707 s`), mismatching crash rate (`0.085/s`).
- **Phase 1 & 2 (Root Cause & Fix)**:
  - `svchost.exe` DNS lookup triggered static glibc `dlopen("libnss_*.so.2")` + `libc.so.6` outside `install_seccomp()` snapshot; host `svc #0` calls trapped into `on_sigsys()` and misrouted as Windows syscall #0 (`NtAccessCheck`).
  - Root-cause fix committed in `2360425` (`ztmetro-src/w10m/kernel/src/trap.cpp:on_sigsys()`).
  - Defensive guards + `--self-test` committed in `0b96039` (`token.cpp`, `host/main.cpp`).
- **Phase 3 (Provisioning Complete & `drive.after-oobe`)**:
  - Post-fix boot started `17:16:35 PKT`; user confirmed Start screen at `17:29:55 PKT` (`~13m 20s`), visually verified in `start-screen.png` & `post-oobe-boot.png`.
  - `cr=0`, `dwmr=0`, `35` `pocketnt` procs, `mem=2869/3516MB`, `load=22.47 15.39 10.01`, `tz0/1/6=57.9/57.9/57.0°C`, `batt=80%`, `curr=+792 mA`.
  - Snapshot `/var/lib/ztos-w10m/drive.after-oobe` created (`3.4G`, `11G` free after snapshot). Updated `scripts/w10m-reset.sh` with `--after-oobe`.
- **Phase 4 (Flicker Fix & Verification)**:
  - Root cause: `drm_display.cpp:present_dumb()` called `std::memset(dumb_map_, 0, dumb_size_)` on a single live scanout buffer on every dirty frame (`card1` `exynos-drm` / `card2` `panfrost` split).
  - Implemented double-buffered `dumb_[2]`, one-time `SETCRTC`, `drmModePageFlip` on vblank, bars drawn once, row `std::memcpy` fast path, and DRM ioctl counters (`setcrtc`, `pageflip`, `dirtyfb`, `atomic`).
  - Deployed (`self-test PASS`); `backend=drm-dumb-2buf-vblank`, `setcrtc=1`, `pageflip=248` (`dirtyfb=0`, `atomic=0`), 10-frame idle `panelshot` `mean_luma=27.2–28.4` (`0` black frames), host CPU `48.1%` → `6.5%`. Wrote `docs/W10M-FLASH.md`.
- **Phase 5 (Dedicated PipeWire Socket for `w10m`)**:
  - Created `/run/ztos-w10m` (`2750 zerone:w10m`) and `/home/zerone/.config/pipewire/pipewire.conf` exposing `/run/ztos-w10m/pipewire-0` (`mode = 0660`, `660 zerone:w10m`).
  - Verified `/run/user/1001` untouched (`700 zerone:zerone`, no ACL).
  - `pw-cli info 0` PASS and 0.5 s 440 Hz `pw-play` PASS as user `w10m`.
  - Updated `device-scripts/ztos-w10m-session` (`PIPEWIRE_RUNTIME_DIR=/run/ztos-w10m`) and `device-scripts/ztos-w10m.service` (`ReadWritePaths=... -/run/ztos-w10m`).
  - Note: `/etc/tmpfiles.d/ztos-w10m.conf` was not applied via `systemd-tmpfiles` due to `/` ownership warning (`alarm` vs `root`); directory created directly (`2750 zerone:w10m`).
- **GPU Acceleration (Mali-G71 MC20)**:
  - Installed `mesa 1:26.3.3-1`, `vulkan-panfrost 1:26.3.3-1`, `vulkan-headers 1:1.4.370.0-1` (`10G` free on `/`).
  - Enabled `pntgpu` on Linux (`CMakeLists.txt`, `<cmath>` + `<csignal>` in `driver/gpu/server.cpp`, `tools/s8-cross.sh`).
  - `pntgpu --probe` PASS (`ok`) with `PAN_I_WANT_A_BROKEN_VULKAN_DRIVER=1` + `POCKETNT_GPU_LACKS=ok` (`Mali-G71 MC20`, Vulkan `1.3.363`, zero-copy `VK_KHR_external_memory_fd`).
  - Exported `POCKETNT_GPU=apps` in `device-scripts/ztos-w10m-session` → confirmed `dwm.exe (64-bit) drawn by GPU Mali-G71 MC20` and `[start] drawn by GPU Mali-G71 MC20` (`3` `pntgpu` processes).
  - Metrics on GPU session (Settings → Display open, live scroll): `cr=0`, `dwmr=0`, `setcrtc=1`, `pageflip=296`, `dirtyfb=0`, `atomic=0`, swipe FPS `0.0` → **`17.2 fps`**, `load=5.40 9.72 11.60`, `mem=2598/3516MB`, `tz0/1/6=53.1/53.1/53.0°C`, `batt=89%`, `curr=+704 mA`.
  - Active dead-man timer: `w10m-deadman4.timer` (`18:21:15 PKT`).

## 2026-12-30 — Native Hardware Integration, Async VBlank Flip, Brightness, Display ID, RIL Bridge & Lock Screen
- **Found root cause of `dirtyfb=5545` spike regression**: `Dec 30 17:53:30 [w10m-drm] drmModePageFlip failed (errno=22), falling back to dirtyfb` (`EINVAL` during DPMS off permanently disabled page flipping).
- **Async vblank + dirty-row partial copy + frame-time stats** (`drm_display.hpp`, `drm_display.cpp`, `main.cpp`):
  - Non-blocking `flip_pending_` + `handle_drm_event()`, treats `EBUSY`/`EINVAL`/`EACCES` as transient, union of current + previous dirty rows keeps both dumb buffers coherent without copying 17 MB on small updates.
  - Verified after DPMS power cycle: `setcrtc=1`, `pageflip=184`, `dirtyfb=0`, `atomic=0`, `ft_p50=11.2 ms`, `ft_p95=28.6 ms`, `ft_p99=32.4 ms`, `ft_max=35.0 ms` (`3` swipes: `7.3`, `9.6`, `7.1 fps`).
- **Brightness end-to-end** (`device-scripts/99-dreamlte-backlight.rules`, `Y <pct>` in `protocol.hpp`/`socket_client.cpp`/`phone.cpp`/`nt/power.cpp`/`main.cpp`):
  - Backlight sysfs permissions set to `0664 root:video`.
  - Verified via `inject.fifo`: `30% → 875/2916`, `80% → 2333/2916`, `50% → 1458/2916`.
- **Internal display & S8 identity** (`win32k/dxgk.cpp`, `registry.cpp`):
  - `GET_TARGET_NAME` reports `edidIdsValid=1`, Samsung ID `0x4C2D`/`0x0950`, `"Internal AMOLED Display"`, `"SAM_0950_G950_00000000_00000000_0"`.
  - `DeviceTargetingInfo` updated to `Samsung` / `Galaxy S8 (ztOS)` / `SM-G950F` / `dreamlte` / `Exynos 8895`.
- **RIL bridge** (`phone_bridge.{hpp,cpp}`, `phone.{hpp,cpp}`, `nt/ril.cpp`):
  - In-memory-only `I <sim> <reg> <rssi> <op_hex> <imei_hex>` bridge (IMEI never logged).
  - Did **not** start `ztoscorenetworking-modem.service` because `/usr/local/sbin/ztoscorenetworking-modem` mounts `EFS` inside `/run/android/mnt/vendor/efs`.
- **Lock screen on power button** (`D <0|1>` → `power_display_state()` updating `kDisplayState`, `kMonitorOn`, `kSessionDisplay`):
  - Verified visually (`lock-before.png` Start → power off 3 s → power on 3 s → `lock-after.png` `LockApp.exe` lock screen, drawn by GPU Mali-G71 MC20).
  - `cr=0`, `dwmr=0`, `setcrtc=1`, `pageflip=145`, `dirtyfb=0`, `atomic=0`, `ft_p50=18.7 ms`, `ft_p95=31.3 ms`, `ft_p99=37.8 ms`.
- **PIN setup diagnosis**:
  - `pocketnt` has no `\Device\TPM` or `Microsoft Platform Crypto Provider` / `NgcCtnrSvc` hardware keystore backing (`nt/ksec.cpp` only registers `Microsoft Software Key Storage Provider`), causing W10M Sign-in options PIN setup to fail with `"something went wrong"`.
- **Active dead-man timer**: `w10m-deadman5.timer` (`18:50:58 PKT`).
