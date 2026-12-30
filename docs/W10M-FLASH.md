# W10M Screen Flash / Flicker Investigation & Fix

## Summary

The flashing/flickering on UI updates came from the **single-buffered dumb-buffer fallback path** in `ztos-w10m-host`, NOT from `pocketnt` or `dwm.exe` crashes (`cr=0`, `dwmr=0`).

## Root Cause

- **Split KMS/Render SoC**: On the Galaxy S8 (`exynos8895`), `/dev/dri/card1` is `exynos-drm` (display KMS only) while `/dev/dri/card2` / `/dev/dri/renderD128` is `panfrost` (Mali-G71 render-only). Because `DrmDisplay::init_gles()` creates a GBM device on `card1` directly, it falls back to the dumb-buffer presenter.
- **Single Live Buffer Blanked on Every Frame**: In the original `ztmetro-src/w10m/host/drm_display.cpp` (`DrmDisplay::present_dumb()`), a single dumb buffer (`dumb_map_`) was bound as the live CRTC scanout buffer. On every dirty frame, `std::memset(dumb_map_, 0, dumb_size_)` cleared the **visible screen** to black before rewriting pixels row-by-row on the CPU.

## Fix Implemented

Updated `ztmetro-src/w10m/host/drm_display.hpp`, `drm_display.cpp`, and `main.cpp`:

1. **Double buffering (`dumb_[2]`)**: Allocate two full-panel dumb buffers and clear both to black once at init.
2. **One-time modeset (`SETCRTC`)**: Call `drmModeSetCrtc()` once during `init_dumb()` (`setcrtc=1`). Never call `SETCRTC` on normal frame presents.
3. **VBlank page flipping**: Present the back buffer via `drmModePageFlip(..., DRM_MODE_PAGE_FLIP_EVENT, &flip_done)` and wait for the vblank event via `poll()` + `drmHandleEvent()`. Falls back to `drmModeDirtyFB()` only if `drmModePageFlip()` fails with a non-`EBUSY` error.
4. **Bars drawn once**: Only `memset(0)` a buffer when `dumb_bars_dirty_[back]` is set (init or `set_display_mode()` change), never per frame.
5. **Row `memcpy` fast path**: When `vp.x == 0 && vp.w == src_w == panel_w` (true for both `stretch` and `letterbox` on `1440x2560 -> 1440x2960`), copy full scanlines via `std::memcpy()` instead of a per-pixel loop.
6. **DRM ioctl counters**: Track `setcrtc`, `pageflip`, `dirtyfb`, and `atomic` counts in `/var/lib/ztos-w10m/host-stats.txt`.

## Before vs After (Idle Start Screen, Post-OOBE)

| Metric | Before (`drm-dumb-cpu`) | After (`drm-dumb-2buf-vblank`) |
| --- | --- | --- |
| Scanout buffers | 1 (live `memset(0)` every frame) | 2 (back buffer + vblank swap) |
| `SETCRTC` count | unknown (not instrumented; 1 at init in code) | `1` (confirmed at boot & after 248 frames) |
| `PAGE_FLIP` count | `0` | `248` (1:1 with `presents=248`) |
| `DIRTYFB` count | every present | `0` |
| `ATOMIC` count | `0` | `0` |
| Idle `presents/s` (10 s) | `2.1` (`6814 -> 6835`) | `4.2` (`175 -> 217`, live tiles) |
| 10-frame idle check | 3 hashes (`75907225...`, `ec4fa103...`, `1e9e7fb4...`) | 0 black/flash frames (`mean_luma=27.2–28.4`) |
| `ztos-w10m-host` CPU | `48.1%–55.3%` | `6.5%` |

## Verdict

Live scanout blanking and host-side flicker are **fixed** (`drm-dumb-2buf-vblank`, `setcrtc=1`, `pageflip=presents`, `dirtyfb=0`, `0` black frames, host CPU down from `48.1%` to `6.5%`). Note that the 10-frame hashes still vary naturally when W10M live tiles animate on Start (e.g., Xbox/Money tiles flipping).
