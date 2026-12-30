# Post-Reboot Check (S8 `ztos`)

Recorded after `sudo reboot` from first W10M boot test (2026-12-30).

| Check | Result |
| --- | --- |
| Uptime / Load | `up 4 min`, load `0.53, 0.57, 0.28` |
| Root filesystem `/` | `50G` total, `29G` used, `19G` free (`62%`) |
| `systemctl --failed` | `0` failed units |
| `systemd-analyze` | `876ms (kernel) + 11.837s (userspace) = 12.713s` (`graphical.target` at `11.823s`) |
| `bluetooth.service` critical-chain | `ztos-bt-addr.service @3.182s +3.507s` runs **before** `bluetooth.service +118ms` |
| `systemd-networkd-wait-online.service` | `8.116s` |
| `NetworkManager-wait-online.service` | `4.843s` |
| ALSA `Output` | `Speaker` |
| Tailscale | `BackendState: Running`, `SelfOnline: True` |
| Wi-Fi autoconnect (`wlp1s0`) | `connected` |
| `ztmetro` | Running (PID `648`), `/run/user/1001/ztmetro.ctl` present |

Closes pending reboot verification item.
