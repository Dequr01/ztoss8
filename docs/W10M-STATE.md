# W10M State (`shifting-to-w10m`)

- **Branch**: `shifting-to-w10m` (`main` untouched, nothing pushed)
- **Status**: **READY FOR HANDS** (W10M left running on S8; `w10m-deadman.timer` armed to auto-restore `greetd`/`ztmetro` at `17:24:52 PKT`)
- **Pristine Snapshot**: `/var/lib/ztos-w10m/drive.pristine` (`15G` free on `/` after test logs)
- **Reset Script**: `scripts/w10m-reset.sh`
- **Image**: `v0.7.6/windows.w10p` (`672,366,957` B, SHA-256 `699642fe3120616318868dd790d2729b856e0faeaf6e6513431a5ec1a80624f9`)
- **Display**:
  - `1440x2960` native W10M: **refused by W10M compositor** (`dwm.exe` exited `0xe0554958` `"UIX"` after 15 s)
  - `1440x2560` host modes tested (`letterbox`, `stretch`, `crop`): chose **`stretch`** as default in `device-scripts/ztos-w10m-session` (full `1440x2960` panel fill, zero clipping, exact touch mapping)
- **Touch**: Fixed `socket_client.cpp` to emit exact `rim.cpp:touch_line()` format (`T <ms> <count> [<id> <d|m|u|c> <x> <y>]...`) with multi-slot tracking & 8 ms coalescing. Self-test PASS on QEMU & S8. Physical touchscreen and injected taps both verified (`71 ms` latency on `Welcome`/`Date and time` `Next`).
- **OOBE**: Passed `Welcome` -> `Legal` -> `Date and time` -> `Choose settings` -> `Cortana` (`Not now`) -> `Apps` (final inbox app install). No Microsoft account credentials entered.
- **Open Blocking Bugs Found**:
  1. `pn::sys_NtAccessCheck(pn::Call&)` in `token.cpp` segfaults at `addr=0x988` during inbox app registration child processes (`Apps` step spins while retrying; `POCKETNT.SETUP` still pending).
  2. `/run/user/1001` is `0700` (`drwx------ zerone`), blocking sandboxed user `w10m` from reaching `pipewire-0` (`0666`).
