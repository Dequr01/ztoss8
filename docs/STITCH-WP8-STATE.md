# Stitch WP8 Layouts — State (`docs/STITCH-WP8-STATE.md`)

- **Branch**: `feat/stitch-wp8-layouts` (from `fix/lock-slider-modem` `26be27f`)
- **Base S8 release**: `tag=fix2-20261220-a8c092c` (`commit=a8c092c`)
- **Baseline S8 health**: `up 1:21`, `22G` free on `/` (`54%` used), `1` pre-existing failed unit (`systemd-networkd-wait-online.service`)
- **Host build container**: `ztbuild` (`Up 2 days`, always build in `/tmp` copy)
- **Theming**: Light/dark theme-aware (`shell_light`, `ZMC_THEME_LIGHT`, `accent`), DotMatrix preserved
- **Animations**: All existing state machines, gestures, physics, and animations preserved

## Progress
- [x] Step 0: Preflight & branch setup
- [ ] Step 1: Passcode Pad & Lock Screen (`01_lock_screen`, `02_passcode_pad`)
- [ ] Step 2: Action Center (`05_action_center`)
- [ ] Step 3: Volume & Ringer HUD (`06_volume_ringer`)
- [ ] Step 4: Start Screen, All Apps, Task Switcher & Hyperscan (`03`, `04`, `07`, `08`)
- [ ] Step 5: Shared `ZrnMetroCore` theme helpers
- [ ] Step 6: Settings & Settings — Theme (`09`, `10`)
- [ ] Step 7: Phone (`11`)
- [ ] Step 8: Messaging & Thread (`12`, `13`)
- [ ] Step 9: People Hub (`14`, `15`)
- [ ] Step 10: Music+Videos (`16`)
- [ ] Step 11: Host `ztbuild` verification & gallery inspection
- [ ] Step 12: Native S8 build, 31-test edge suite, bench & atomic deploy
- [ ] Step 13: Docs, tag & redaction audit
