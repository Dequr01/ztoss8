# Phase 1F: Touch Debug (`0xff` Investigation)

## 1–4. Live Checks on S8

| Check | Result | What It Means |
|---|---|---|
| 1. Unbind `stmfts9` | `echo 1-0048 > /sys/bus/i2c/drivers/stmfts9/unbind` succeeded; `stmfts9` removed from `/proc/interrupts` | Interrupt storm stopped. |
| 2. Power (`regulator_summary`) | `tsp_io` enabled (`1850mV`, use=1), `tsp_avdd` enabled (`3300mV`, use=1) | Power rails are up and at correct voltages. |
| 3. GPIO `gpa1` | `gpa1 0` is not claimed when unbound (`gpiochip28` only shows `gpio-5` and `gpio-7`) | `gpa1 0` is free when unbound. |
| 4. Combined `I2C_RDWR` (`w1@0x48 0x85 r8`) | `ffffffffffffffff` (5x before reset, `ok` on `0xB6 0x00 0x28 0x80`, `ffffffffffffffff` 5x after `sleep 0.1`) | Even with combined repeated-START `I2C_RDWR`, `0x48` returns `0xff`s. |

---

## 5. Samsung `fts_ts.c` Behavior

- **`fts_read_reg`:** Uses one combined `i2c_transfer` with 2 messages (write reg, read data).
- **Wait after `fts_systemreset`:** `fts_systemreset(info, 10)` sleeps 10 ms, then calls `fts_wait_for_ready(info)` which polls `READ_ONE_EVENT` (`0x85`) for `EVENTID_CONTROLLER_READY` (`0x10`).
- **Dummy byte / extra command:** No dummy byte before `READ_ONE_EVENT` (`0x85`).
- **Wait for `0x10`:** Yes, `fts_wait_for_ready()` waits for `EVENTID_CONTROLLER_READY` (`0x10`) before enabling sense.

---

## 6. Differences Between `stmfts9.c` and Samsung `fts_ts.c`

| Item | `stmfts9.c` | Samsung `fts_ts.c` |
|---|---|---|
| I2C Address | `0x48` | `0x49` in `exynos8895-dreamlte_common.dtsi` (but `0x48` ACKs on live S8) |
| Reset | `0xB6 0x00 0x28 0x80` + 20 ms | `0xB6 0x00 0x28 0x80` + `fts_wait_for_ready()` |
| Sense / IRQ | `0x93` + `0xB6 0x00 0x2C 0x01` | `0x93` + `0xB6 0x00 0x2C 0x01` + `fts_fw_init()` |
| Pinmux | `hsi2c23_bus` only | `attn_irq` / `attn_input` pinctrl states + `stm,tsp-icid_gpio = <&gpe6 5 0>` |
