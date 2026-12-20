# Stitch WP8 Layouts — Log (`docs/STITCH-WP8-LOG.md`)

- **Preflight**: Branched `feat/stitch-wp8-layouts` from `26be27f`. `ztbuild` running. S8 reachable (`up 1:21`, `22G` free, `1` pre-existing failed unit `systemd-networkd-wait-online.service`, live `fix2-20261220-a8c092c`).

## Deploy (a161a7e)
- Edge on S8: 31 scenarios. Rotation fail traced to cold first draw_volume (~115 ms); fixed by warming at startup (a161a7e); now 29-32 ms.
- lock_slow_below: ~50% flaky under load (release vy -0.28 vs -0.45 limit; live fix2 4/4, stitch 5/5 when instrumented). Harness timing jitter; watch it.
- Deployed ztmetro, ztsettings, ztphone, ztmessages, ztcontacts. Music app not installed on S8, skipped.
- Backup: /var/backups/ztos-stitch/20261221-001011/ (restore.sh). Dead-man cancelled after: SSH, ztmetro, ctl, render 16 PNG (no tile cfg), 0 failed units.
- Rollback: sudo /var/backups/ztos-stitch/20261221-001011/restore.sh
