# Phase 1B: Touch Driver Approach (`stmfts9.c`)

- **Power-up & Reset:** Enable `tsp_io` (`LDO34`) and `tsp_avdd` (`LDO35`), sleep 20 ms, send `fts_systemreset` (`0xB6 0x00 0x28 0x80`).
- **Init:** Poll `READ_ONE_EVENT` (`0x85`) for `EVENTID_CONTROLLER_READY` (`0x10`), then enable sense (`0x93`) and interrupt (`0xB6 0x00 0x2C 0x01`).
- **Events:** 8-byte events via `0x85` (`READ_ONE_EVENT`) / `0x86` (`READ_ALL_EVENT`). `EVENTID_ENTER_POINTER` (`0x03`), `EVENTID_LEAVE_POINTER` (`0x04`), `EVENTID_MOTION_POINTER` (`0x05`).
- **Multitouch:** Standard `input_mt_slot` / `ABS_MT_POSITION_X` (0..1439) / `ABS_MT_POSITION_Y` (0..2959).
- **Firmware:** Chip keeps its own flash firmware (`fts9cd56_dream1.fw`); no runtime download needed (`UNVERIFIED` until tested).

**Decision:** **(b) Write a small new driver `stmfts9.c`** based on `stmfts.c` + `fts_ts.c`. It is ~250 lines, leaves `stmfts.c` (S8+) untouched, and avoids carrying 113 KB of Samsung 4.4 code.
