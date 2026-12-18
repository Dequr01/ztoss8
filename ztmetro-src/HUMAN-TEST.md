# ztmetro On-Device Human Test Checklist

Items below are verified compile-only (plus offline PNG snapshot regression where `--render` covers static draw paths) and require live interactive testing on S8 hardware.

## Touch Gestures & Start Grid (`zt_input`, `zt_applist`, `zt_rearrange`, `zt_tiles`, `zt_turn`)
- [ ] Vertical Start scroll inertia, overscroll resistance, and turnstile entry/exit (`scroll_step`, `turn_place`).
- [ ] Horizontal swipe between Start tiles and App List, edge-swipe back/close, and Swivel A–Z letter jump (`board_open`, `board_tap`).
- [ ] Long-press a Start tile to enter rearrange mode (`zt_rearrange`): drag reorder, resize S/M/W, unpin, and pin from App List.
- [ ] Double-tap / tap live tiles (including Power Management live battery tile) and confirm `hap()` haptics fire (`zt_haptics`).

## Hardware Keys, Nav Bar & Audio HUD (`zt_input`, `zt_notifications`, `zt_rearrange`)
- [ ] Volume Up/Down hardware keys show volume HUD and change output volume; audio output sink switch works in HUD.
- [ ] Power button short press locks/wakes display; long press opens power prompt/shutting-down feedback.
- [ ] Hardware/on-screen Back, Home, Search buttons trigger `nav_activate` and long-press `nav_hold` (search/switcher).
- [ ] Toast banners slide in/out and tap-to-open launches target app cleanly (`zt_notifications`).

## Lockscreen, Passcode & Haptics/Proximity (`zt_passcode`, `zt_status`, `zt_proximity`, `zt_wallpaper`)
- [ ] Lockscreen slide-up reveals passcode pad with smooth parallax when `zrn-passcoded` requires auth (`pc_needed`, `draw_pc`).
- [ ] Correct PIN unlocks immediately; incorrect PIN triggers shake animation and retry cooldown display.
- [ ] Quick Actions Action Center shade pull-down toggles Wi-Fi/BT/Flashlight/Brightness and updates live status icons (`zt_status`).
- [ ] During an active call (`call_update`), covering the proximity sensor blanks the screen and blocks accidental touches (`prox_touch_blocked`); uncovering restores it.
- [ ] L* brightness slider and idle screen dimming ramp smoothly without stalling UI (`zt_config`, `zt_proximity`).

## Switcher, Landscape, OSK & Window Lifecycle (`zt_switcher`, `zt_windows`, `zt_osk`, `zt_viewframe`, `zt_frost`)
- [ ] Long-press Back opens card switcher (`zt_switcher`); tap resumes app, swipe-up/close terminates or suspends cleanly.
- [ ] Rotate device 90°/270° and verify smooth orientation turn (`rot_step`), frosted glass bars (`zt_frost`), Cover-Flow & Icon Rail split divider drag (`cf_*`).
- [ ] Focus a text input in a Wayland app and verify `zt_osk` appears, commits characters, and tracks cursor/dismisses via `text-input-v3`.
- [ ] Verify `SIGHUP` `reload()` refreshes config/theme/wallpaper live and USB charger `uevent` updates battery/charging status immediately (`ztmetro.c`).
- [ ] Verify live control FIFO commands (`zt_ctlpipe`) respond without blocking compositor frames.
