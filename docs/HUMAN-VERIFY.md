# Human Verification Checklist (`docs/HUMAN-VERIFY.md`)

Hands-on verification for Galaxy S8 (`dreamlte`) running `fix/lock-slider-modem` (`fix2`).
Run interactively over SSH with: `./scripts/verify-run.sh`

## Start Screen & Navigation
- [ ] **Start scroll & inertia** | Swipe Start vertically up and down | Smooth 60 Hz glide, clean overscroll bounce, no stuck offset | Pass / Fail / Notes
- [ ] **Tile tap & launch feel** | Open `ztfiles`, `ztsettings`, `ztpower` | Opens cleanly; expect ~540–650 ms (known fixed cost: EGL init + first page draw) | Pass / Fail / Notes
- [ ] **Start ↔ App List swipe** | Swipe horizontally Start ↔ App List, open A–Z Swivel board | Smooth transition, letters legible, tap jumps cleanly | Pass / Fail / Notes
- [ ] **Tile rearrange & haptics** | Long-press tile, drag, resize S/M/W, unpin, re-pin from App List | Tactile haptic buzz works, layout saves across reopen | Pass / Fail / Notes
- [ ] **Nav bar & hardware keys** | Tap & hold Back, Home, Search | Back exits app, Home returns to Start, Search opens Hyperscan | Pass / Fail / Notes

## Lockscreen, Passcode & Action Center (Fix2 Single-Strip)
- [ ] **Lockscreen slow drag** | Drag the lock strip slowly past ~20% screen height and release | Single strip moves smoothly with finger, reveals opaque keypad underneath, snaps fully up off top, never slides back down | Pass / Fail / Notes
- [ ] **Lockscreen upward flick** | Perform a quick short upward flick | Strip snaps fully off top to reveal the keypad | Pass / Fail / Notes
- [ ] **Lockscreen release early / reverse** | Drag slightly up (<20%) and release, or drag past 20% then slowly back down | Strip springs/snaps smoothly back down to `LOCKED_IDLE` | Pass / Fail / Notes
- [ ] **Lockscreen cancel from keypad** | Open keypad, press Back or swipe down on keypad | Strip slides smoothly back down once to `LOCKED_IDLE` | Pass / Fail / Notes
- [ ] **Lockscreen wrong PIN** | Enter an incorrect PIN | Dots shake on keypad, failure message/cooldown works, stays on keypad | Pass / Fail / Notes
- [ ] **Lockscreen correct PIN** | Enter the real PIN | Goes directly into shell with NO lock-page slide-down | Pass / Fail / Notes
- [ ] **Lockscreen screen off mid-drag & partial PIN** | Press power mid-drag; also press power on keypad with 1 digit typed | Mid-drag wakes in `LOCKED_IDLE`; partial PIN wakes back on `KEYPAD` | Pass / Fail / Notes
- [ ] **Action Center toggles** | Pull down shade; toggle Wi-Fi, Bluetooth, Flashlight, brightness | Toggles respond immediately; L* brightness ramps smoothly | Pass / Fail / Notes
- [ ] **Proximity blanking** | During an active check or call state, cover proximity sensor | Screen blanks while covered and wakes when uncovered | Pass / Fail / Notes

## Settings Sliders (Fix2)
- [ ] **Volume slider (Media + Apps)** | Play audio and perform slow drag, fast drag, and drag with pause | Thumb tracks finger smoothly with no jumps; audible volume follows thumb continuously; no stutter | Pass / Fail / Notes
- [ ] **Brightness slider** | Perform slow drag, fast drag, and drag with pause | Thumb tracks finger smoothly; brightness changes cleanly; no stutter | Pass / Fail / Notes
- [ ] **Slider release exactness** | Release volume and brightness at several points, leave & reopen page | Saved/applied percentage matches the exact released value | Pass / Fail / Notes

## HW Test App — Radios Tab (Fix2)
- [ ] **Voice (CS) vs Data (PS/EPS) lines** | Open `ztos-hw-test` → `Radios` tab | Shows separate `Voice (CS):`, `Data (PS/EPS):`, `Tech:`, and `Pref mode:` lines (never ambiguous `reg=home`) | Pass / Fail / Notes

## Audio, Speaker & Media
- [ ] **Speaker audibility & volume** | Play sound via `ztMusic` at normal volume (ALSA `Speaker` is 42%; very quiet levels may be inaudible) | Clear loudspeaker output with no pops/clipping | Pass / Fail / Notes
- [ ] **Headphones switch** | Plug/unplug wired headphones (if available) or toggle output | Switches cleanly back and forth between Speaker and Headphones | Pass / Fail / Notes
- [ ] **Volume HUD** | Press physical Volume Up/Down | Volume HUD slides smoothly and changes level | Pass / Fail / Notes
- [ ] **Media cards** | Play in `ztMusic`, check Action Center & Lockscreen media card | Title/artist and Prev/Play-Pause/Next buttons render and work | Pass / Fail / Notes

## Bluetooth, Wi-Fi & Tailscale
- [ ] **Bluetooth pairing & A2DP** | Pair a real BT device, stream audio over A2DP | Connects cleanly and plays audio | Pass / Fail / Notes
- [ ] **Bluetooth reconnect** | Toggle BT off and back on | Reconnects reliably without `bluetoothd` crash | Pass / Fail / Notes
- [ ] **Wi-Fi & Tailscale persistence** | Use phone for 10+ minutes | Wi-Fi stays connected and `ssh zerone@ztos` stays reachable | Pass / Fail / Notes

## Display, Rotation, OSK & Theme
- [ ] **Screen timeout setting** | Set a short timeout in Settings, wait idle | Screen turns off cleanly and wakes on power button | Pass / Fail / Notes
- [ ] **Physical rotation & Cover-Flow** | Rotate phone 90°/270°, open task switcher Cover-Flow, drag split divider | Smooth turn, frosted bars render cleanly, divider drags smoothly | Pass / Fail / Notes
- [ ] **OSK typing in live app** | Open a text field in a Wayland app and type with `zt_osk` | Keys responsive, cursor tracks, dismisses cleanly | Pass / Fail / Notes
- [ ] **DotMatrix theme** | Switch style to DotMatrix and back to Metro | Home, lock, status, and nav render cleanly in both styles | Pass / Fail / Notes

## USB & Charging
- [ ] **USB charge-only default** | Plug/unplug charger and USB data cable | Battery icon updates; defaults to charge-only (`10-default-charge.conf`) | Pass / Fail / Notes

## Ghost Touch Log (record any false touches)
| Time | Charging? (Y/N) | Just woken? (Y/N) | Screen location | Notes |
|---|---|---|---|---|
| | | | | |
| | | | | |

## Pending Reboot Verification (DO NOT reboot until ready)
- [ ] **Boot ordering (`ztos-bt-addr`)** | After next reboot, check `systemctl status ztos-bt-addr bluetooth` | `ztos-bt-addr` ran before `bluetooth`; `/org/bluez/hci0` present | Pass / Fail / Notes
- [ ] **Zero failed units & faster boot** | After next reboot, run `systemctl --failed` and `systemd-analyze blame \| head -n 5` | `0` failed units; `networkd-wait-online` no longer stalls 2 min | Pass / Fail / Notes
- [ ] **Speaker persists across boot** | After next reboot, run `amixer -c 0 sget Output` | Shows `'Speaker'` | Pass / Fail / Notes
