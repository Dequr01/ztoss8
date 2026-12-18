# `feature/smooth-base` Engineering Log

## Phase 1 — S8 Restructure Verification (`cleanup/split-2` vs `main`)
- Backed up live `/usr/local/bin/ztmetro` → `/usr/local/bin/ztmetro.pre-smooth` (`2.2M`).
- Native S8 build (`-DHAVE_ZTOS_IAL`, `wlroots 0.20.2`): `main` (`7` warnings, `2.7M`), `cleanup/split-2` (`7` `ztmetro` warnings + `20` pre-existing `ztsettings` warnings, `ztmetro` `2.8M`, `ztsettings` `1.3M`).
- Symbol diff `main` → `cleanup/split-2`: `0` removed, `+8` intended exports (`draw_data_arrow`, `draw_media_card`, `draw_signal`, `draw_wifi`, `draw_ztos_logo`, `note_glyph`, `note_is_ztos`, `status_row`).
- 22-PNG render (`ZTMETRO_SCALE=2`, `fixed_time_s8.so`): initial 90s-apart compare had `20/22` `AE=0`, `status.png` (`AE=16`, bbox `1x16+586+20`) and `shade.png` (`AE=171`, bbox `22x58+565+20`) solely in the live battery bar/percentage region. Back-to-back render confirmed **`22/22` `AE=0`**.
- Live `ctlpipe` checks (`state`, `clock`, `wallpaper_ink`, `applist`, `home`, `osk show`, `osk hide`): `5–10 ms` FIFO write, PID `411264` unchanged.
- Read-only memory audit: `zram0` = `1.5G` `zstd`, `page-cluster = 0`, `ztmetro` cgroup = `/user.slice/user-1001.slice/session-135.scope/zrn-shell`, `MemTotal = 3516 MiB`, `MemAvailable = 1993 MiB`, `/var/swapfile` = `2G` (prio 10).
- Created `docs/HUMAN-TODO.md` for interactive items.
