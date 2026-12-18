# Phase 1H: Touch Accuracy Report (`dreamlte`)

## 1. ABS Ranges & Panel Mode
- **`/dev/input/event1` (`s6sy761`):** `ABS_MT_POSITION_X: min=0 max=1439`, `ABS_MT_POSITION_Y: min=0 max=2959`
- **DRM mode (`DSI-1`):** `1440x2960`
- **DT (`touchscreen@48`):** `touchscreen-size-x = <1440>;`, `touchscreen-size-y = <2960>;` (no `swapped-x-y` or `inverted-x/y`)

---

## 2. Raw Tap Table

| Target | Expected Raw (if 1440x2960) | Measured Raw (`s6sy761` 12-bit) | Spread |
|---|---|---|---|
| Top-Left | ~0, 0 | `x=181..313, y=70..128` | ~132 x 58 |
| Top-Right | ~1439, 0 | `x=3787..3984, y=37..134` | ~197 x 97 |
| Bottom-Left | ~0, 2959 | `x=281..355, y=3967..4002` | ~74 x 35 |
| Bottom-Right | ~1439, 2959 | `x=3734..4095, y=4002..4095` | ~361 x 93 |

---

## 3. Diagnosis

| Symptom | Evidence | Cause | Fix |
|---|---|---|---|
| Touch clamped/inaccurate | Raw X/Y spans `0..4095` x `0..4095`, while `ABS_MT_POSITION_X/Y` max is `1439 x 2959` | `exynos8895-dreamlte.dts` sets `touchscreen-size-x = <1440>` and `touchscreen-size-y = <2960>` instead of `4096 x 4096` | Set `touchscreen-size-x = <4096>;` and `touchscreen-size-y = <4096>;` in `exynos8895-dreamlte.dts` |

**ONE Fix:** Update `touchscreen@48` in `exynos8895-dreamlte.dts` to `touchscreen-size-x = <4096>;` and `touchscreen-size-y = <4096>;`.
