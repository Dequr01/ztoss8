# S8 (`dreamlte`) System Fix Log

## Phase 0 — Baseline (`docs/sysfix/baseline.txt`)
- Connected over Tailscale (`zerone@<tailscale-ip>`, machine name `ztos`), `SUDO_NOPASSWD=yes`.
- Kernel: `7.3.0-exynos8895 #10 SMP PREEMPT_DYNAMIC aarch64`.
- Failed units: `1` (`systemd-networkd-wait-online.service`, `2min 315ms` in `systemd-analyze blame`).
- Reboot-fallback readiness: `tailscaled=enabled`, `sshd=enabled`, `NetworkManager=enabled`, active Wi-Fi profile `AUTOCONNECT=yes`. (Note: Tailscale logs an `iptables nf_tables` table `filter` unsupported warning; `tailscaled` left untouched.)

## Phase 1 — `systemd-networkd-wait-online.service` (**FIXED**)
- **Cause**: `systemd-networkd` manages `usb0` (`10-zboot-usb.network`: `172.16.42.1/24`, `DHCPServer=yes`, `ConfigureWithoutCarrier=yes`) and `wlp1s0` (`20-wlan.network`). Under charge-only default (`10-default-charge.conf`), `usb0` stays `no-carrier`, causing `wait-online` to time out after `2min 315ms`.
- **Change**: Added `/etc/systemd/system/systemd-networkd-wait-online.service.d/10-any.conf` (`ExecStart=/usr/lib/systemd/systemd-networkd-wait-online --any --timeout=15`), kept `systemd-networkd` enabled, left `NetworkManager` Wi-Fi config and `10-default-charge.conf` untouched.
- **Dead-man / Rollback**: Armed `ztos-deadman-netwait.timer` (5 min) with `/var/backups/ztos-fix/restore-netwait.20261220-203856.sh` (removes drop-in, reloads systemd, restarts unit).
- **Verification**: Fresh SSH succeeded; `systemctl --failed` shows `0 loaded units listed`; `wait-online` is `active (exited)` (`43ms`); `networkctl list` still shows `usb0` `configured`; dead-man timer stopped cleanly.

## Phase 2 — `ztoscoru` (Report-Only)
- **Finding**: **(a) Correct to be off on S8.** `restore-s8.sh:118,152` intentionally disables `ztoscoru.service` as S9-only.
- **Modem stack**: `ztoscorenetworking.service` is `enabled` and `active (running)` (`/usr/local/sbin/ztoscorenetworkingd`); its `Wants=ztoscorenetworking-modem.service` keeps `cbd` `active (running)`. No changes made.

## Phase 3 — Bluetooth (**FIXED**)
- **Cause**: Firmware `brcm/BCM4347B0.hcd` (`sha256: 343fb252...`, byte-identical to `BCM.hcd` / `bcm4361B0_semco.hcd`, matching `HwPartInform` `semco_sem_r02j_e32_b0`) already loaded (`BCM4361B0 Great E32 ANT1 [Version: 0305.0405]`). However, `hci0` used Broadcom's default address, so kernel marked `MGMT_OP_READ_CONFIG_INFO` `missing=0x2` (`PUBLIC_ADDRESS`) and `bluetoothd` never exposed `/org/bluez/hci0`.
- **Change**: Installed `/usr/local/sbin/ztos-bt-set-addr` and `/etc/systemd/system/ztos-bt-addr.service` (`Before=bluetooth.service`, `WantedBy=multi-user.target`; repo copies in `device-scripts/`). Reads `/mnt/vendor/efs/bluetooth/bt_addr` read-only at runtime via `AF_BLUETOOTH`/`HCI_CHANNEL_CONTROL` `MGMT_OP_SET_PUBLIC_ADDRESS (0x0039)` with random-static fallback in `/var/lib/ztos/bt_addr`. Never prints or stores the address.
- **Dead-man / Rollback**: Armed `ztos-deadman-bt.timer` (5 min) with `/var/backups/ztos-fix/restore-bt.20261220-204041.sh`.
- **Verification**: Fresh SSH succeeded; `ztos-bt-set-addr: hci0 configured (source=efs, status=ok)`; `/org/bluez/hci0` present; `READ_INFO status=0 bd_addr=set powered=True`; 4 s D-Bus `StartDiscovery` found `2` devices (`StopDiscovery` ok); `bluetooth.service` stayed `active`; dead-man timer stopped cleanly. Note: `bluetoothctl` / `btmgmt` / `hciconfig` (`bluez-utils`) are not installed, so `/usr/local/bin/ztos-bt-state` cannot query `bluetoothctl` yet.

## Phase 4 — Charging / CPU Idle (Report-Only)
- **Unplugged (15%)**: `max170xx_battery`: `status=Discharging`, `3.625 V`, `-749 mA` (`avg -562 mA`), `28.8 °C`; `max77865-charger`: `online=0`, `status=Discharging`, `charge_type=N/A`, `0 V`, `input_current_limit=500 mA`, `constant_charge_current=500 mA`; `s2mm005-source`: `online=0`, `0 V`.
- **Plugged (17%)**: `max170xx_battery`: `status=Charging`, `3.829 V`, `+931 mA` (`avg +1142 mA`), `30.2 °C`; `max77865-charger`: `online=1`, `status=Charging`, `charge_type=Fast`, `5.000 V`, `input_current_limit=1500 mA`, `constant_charge_current=1724 mA`; `s2mm005-source`: `online=1`, `5.000 V`.
- **Meaning of "idle"**: On `max77865-charger`, `Not charging` / `charge_type=N/A` indicates no active charge current (either unplugged, input limit `0`, or top-off/full/thermal limit). No changes made.
- **CPU idle**: `psci_idle` / `menu`, `mem_sleep=[s2idle]` (no `deep` sleep in kernel; `freeze mem disk`). Active states: `cpu0` `WFI` (`96.7 s`) + `cpu-sleep-0` (`931.9 s`); `cpu4` `WFI` (`21.1 s`) + `cpu-sleep-1` (`1100.4 s`). `/var/lib/zrn-power/battery.log` absent.

## Phase 5 — Display Self-Refresh (Report-Only)
- **Live DRM state (`/sys/kernel/debug/dri/exynos-drm/state`)**: `exynos8895-decon` (`1440x2960@60`), `connector[40]: DSI-1`, `self_refresh_aware=0`, `self_refresh_active=0`, `PLANE:35:plane-0` (`XR24`), `dmesg`: `pixel format with alpha exposed but blend mode not setup. Please fix.`
- **Cross-check (`repos/dream2lte-mainline/ROADMAP.md:44`)**: Confirms missing plane blend-mode property and missing full power-up from off.
- **Conclusion**: Display self-refresh (PSR / frame-skip) is **not supported** by the current `exynos8895-decon` driver. Would require kernel work (command-mode/TE handling, DRM self-refresh helper hooks, plane blend-mode, and full panel power-up path). No kernel changes made.

## Phase 6 — Speaker (**FIXED** — Mixer Route)
- **Firmware**: All 9 ABOX blobs present in `/usr/lib/firmware/abox/` (`calliope_{dram,iva,sram}.bin`, `AP_AUDIO_SLSI.bin`, `APBargeIn_AUDIO_SLSI.bin`, `APBiBF_AUDIO_SLSI.bin`, `SoundBoosterParam.bin`, `dsm.bin`, `dsm_tune.bin`). `exynos8895-abox`: `Calliope firmware CSA0 running`; `max98506 2-0031: revision 0x80`; `madera spi2.0: CS47L93 silicon revision 1` (logs `Missing MCLK2, requires 32kHz clock`, needed for jack detect per `ROADMAP.md`).
- **Cause**: ALSA `Output` enum was set to `'Headphones'` instead of `'Speaker'`, and `/vendor/ztos/manifest.toml` omitted `"Output" = "Speaker"`.
- **Change**: Set `amixer -c 0 sset Output Speaker`, ran `alsactl -L store`, and added `"Output" = "Speaker"` under `[audio.mixer]` in `/vendor/ztos/manifest.toml` and `device-layer/vendor/ztos/manifest.toml`. (Kept `Speaker` volume gentle at `13/31` `[42%]`.)
- **Dead-man / Rollback**: Armed `ztos-deadman-audio.timer` (5 min) with `/var/backups/ztos-fix/restore-audio.20261220-204716.sh` (backups: `asound.state.20261220-204716`, `manifest.toml.20261220-204716`).
- **Verification**: Fresh SSH succeeded; `Output` reads `'Speaker'`; safe 1 s 440 Hz `-26 dB` (`amp=0.05`) tone via `paplay --device=ztos-eq` exited `0`, `pcm0p/sub0/status` `RUNNING` (`hw_ptr=10048`), `0` new `dmesg` lines; dead-man timer stopped cleanly. Physical audibility needs human ears (`notes/loudspeaker.md` warns volume `<30%` may be quiet; `ztos-eq` is `96%`, ALSA `Speaker` is `42%`).

## Phase 7 — Modem / Calls (Diagnose-Only — No Changes, No Test Calls)
- **Working**: `cbd` (`ztoscorenetworking-modem.service`) boots Shannon 355 (`OFFLINE -> BOOTING -> ONLINE`, `SBD: 8 channels`); `/mnt/vendor/efs/nv_data.bin` (`1048576` bytes) present; `/dev/umts_*` nodes created; `ztoscorenetworkingd` running.
- **State (`/run/ztoscorenetworking/status`, redacted)**: `sim=ready`, `operator=Telenor`, `registered=home`, `tech=4G`, `bars=2`, `csq=7`, `rssi_dbm=-99`, `ps_reg=home`, `eps_reg=home`, **`cs_reg=none`**, `data=0`, `data_on=0`, `call=idle`.
- **Where calls stop**:
  1. `ztoscorenetworkingd.c:759` runs `amixer -q -c0 cset name='Voice Call' Earpiece|Speaker|Off`, but `'Voice Call'` does **not exist** on S8 (`amixer: Unable to find simple control 'Voice Call',0`; S9 `snd-zrn-abox` only).
  2. `cs_reg=none`: modem is registered on LTE PS/EPS only, with no circuit-switched voice registration (and no VoLTE IMS stack).
  3. Missing call-audio blob `CP_AUDIO_SLSI_SWA.bin` (absent from `/usr/lib/firmware` and `/lib/firmware`); `ztoscorenetworkingd` logs `rfs: request 0x11 ... CP_AUDIO_SLSI_SWA.bin -> not served` and `rfs: request 0x02 ... -> not served` (no `reply-rfs` flag in `/etc/ztoscorenetworking/`).
- **Note**: `mmcli` is not installed (`ModemManager` not used; `ztoscorenetworkingd` talks directly to `/dev/umts_*`). No changes made; no test calls placed.

## Phase 8 — `ztfiles` Launch-Time Breakdown (`docs/perf/launch-breakdown.md`, No Fix)
- Measured 5 cold (`drop_caches`) and 5 warm launches via `ZMC_TRACE=1 ZTMETRO_PERFLOG=1` on isolated headless Mali-GLES2 S8 `ztmetro`.
- **Cold median**: `gpu ready=273.80 ms`, `configured=281.60 ms`, `page0_draw=224.00 ms`, `first frame=517.40 ms` (p95 `524.90 ms`).
- **Warm median**: `gpu ready=226.60 ms`, `configured=236.30 ms`, `page0_draw=175.00 ms`, `first frame=423.30 ms` (p95 `427.30 ms`).
- **Fixed cost (~95%)**: `zmg_init()` EGL/Panfrost context init (`core/zrnmetrocore.c:5567` → `core/zrnmetrogpu.c:89-101`, `226–274 ms`) + Pango/Cairo first-page render (`core/zrnmetrocore.c:2152`, `175–224 ms`) re-run on every fresh `vfork`+`exec` (`zt_windows.c:639-650`). No changes made.
