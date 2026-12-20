# Lumia-Style Single-Strip Lockscreen Spec (`docs/LOCKSCREEN-SPEC.md`)

## 1. Target Behavior
1. The lock page is **one strip** (`lock_y` in `[-height, 0]`). Dragging up moves the strip with the finger.
2. The PIN keypad (when a PIN is required) is **already underneath** and is **revealed** as the strip moves up, not slid over top.
3. Release before the threshold (`-height / 5`), or a slow drag back below threshold: strip springs/snaps smoothly back down to `0`.
4. Release past the threshold, or a fast upward flick (`vy < -ZT_LOCK_FLICK_VY`): strip snaps fully up (`lock_y = -height`, off the top of the screen) and the keypad is shown (or unlocks if no PIN is required).
5. While the keypad is shown (`KEYPAD`), the lock strip **must NOT slide back down**.
6. Correct PIN: unlock directly into the shell (`UNLOCKING -> unlocked`). Do **NOT** play any lock-page slide-down.
7. Wrong PIN: shake stays on the keypad; failure count and cooldown rules stay unchanged.
8. Cancel (hardware Back, `ctl back`, or downward swipe on keypad `> height / 6`) or keypad idle timeout: strip slides smoothly back down **once** (`-height -> 0`) and returns to `LOCKED_IDLE`.
9. Screen off during any state: wake into a consistent state — `LOCKED_IDLE`, **unless** a PIN is partially entered (`pc_typed[0] != '\0'`) in `KEYPAD`, in which case keep `KEYPAD` (`lock_y = -height`).

## 2. Current State Machine & Bugs (`file:function:line`)

```mermaid
stateDiagram-v2
    [*] --> Locked_Idle: "lock()"
    Locked_Idle --> Dragging: "touch_begin(ROLE_LOCK)"
    Dragging --> Keypad_Overlay: "py - py0 < -H/5 & pc_needed()"
    Dragging --> Unlocked: "py - py0 < -H/5 & !pc_needed()"
    Dragging --> Locked_Idle: "release < threshold"
    Keypad_Overlay --> Locked_Idle: "pc_pad_close()"
    Keypad_Overlay --> Unlocked: "pc_verdict(ok)"
```

| Bug | Location | Cause |
|---|---|---|
| Lock strip slides **back down** when keypad opens | `zt_passcode.c:pc_pad_open:L142` | Calls `animate(server, &server->lock_y, 0.0f, ZT_ANIM_PC_LOCK_MS, 0, false)` while animating `pc_slide` `0 -> 1` over top. |
| Keypad drawn **over** lock strip instead of underneath | `zt_render_frame.c:render_frame:L1033-1057` | Draws `lock_layer`, then calls `pc_render(server)` on top; hides clock/notes/media via `!server->pc_pad`. |
| Transparent upper half of keypad | `zt_passcode.c:draw_pc:L277-285` | Clears top half to `rgba(0,0,0,0)` assuming `lock_layer` stays at `lock_y = 0` behind it. |
| Close is an abrupt snap | `zt_passcode.c:pc_pad_close:L149-157` | `lock_y` was already `0`, so animating `lock_y -> 0` is a no-op and `pc_pad = false` pops away immediately. |
| Dual-writer race & no flick velocity | `zt_input.c:touch_update:L904`, `touch_end:L1314-1326` | Writes `server->lock_y = (float)(py - p->py0)` directly without `anim_stop()`; no `lock_drag_start_y`; no `vy` flick check. |
| Screen-on clobbers partial PIN keypad | `zt_notifications.c:screen_set:L705-722` | Unconditionally calls `lock(server)` on wake, resetting `lock_y = 0` and `pc_pad = false`. |
| Hardware Back ignored on keypad | `zt_input.c:server_new_input:L1807` | Returns early whenever `server->locked` without checking `KEYPAD` cancel. |
| `lock_open` always starts `lock_y` anim | `zt_retrofit.c:lock_open:L490` | Re-animates `lock_y` even when already at `-height` from `KEYPAD`. |

## 3. New Explicit State Machine

```mermaid
stateDiagram-v2
    [*] --> LOCKED_IDLE
    LOCKED_IDLE --> DRAGGING: "touch_down"
    DRAGGING --> SNAP_UP: "release past threshold OR upward flick"
    DRAGGING --> SNAP_DOWN: "release below threshold OR reverse OR cancel OR tap"
    SNAP_UP --> DRAGGING: "touch_down mid-snap (anim_stop)"
    SNAP_UP --> KEYPAD: "anim done & pc_needed()"
    SNAP_UP --> UNLOCKING: "anim done & !pc_needed()"
    KEYPAD --> KEYPAD: "digit / wrong PIN (shake) / rotate"
    KEYPAD --> UNLOCKING: "correct PIN (pc_verdict ok)"
    KEYPAD --> SNAP_DOWN: "back / swipe down / idle timeout"
    SNAP_DOWN --> DRAGGING: "touch_down mid-snap (anim_stop)"
    SNAP_DOWN --> LOCKED_IDLE: "anim done"
    UNLOCKING --> [*]: "locked=false, lock_y=-H"
    DRAGGING --> LOCKED_IDLE: "screen_off"
    SNAP_UP --> LOCKED_IDLE: "screen_off"
    SNAP_DOWN --> LOCKED_IDLE: "screen_off"
    KEYPAD --> KEYPAD: "screen_off with partial PIN"
    KEYPAD --> LOCKED_IDLE: "screen_off with empty PIN"
```

### Single-Owner Invariant
- `server->lock_state` (`enum zt_lock_state`) and `server->lock_y` are owned exclusively by helpers in `zt_lockscreen.c`:
  - `lock_state_name(enum zt_lock_state s)`
  - `lock_enter_idle(server)` — `anim_stop`, `lock_y = 0.0f`, `pc_pad = false`, `lock_state = LOCK_LOCKED_IDLE`
  - `lock_drag_begin(server, p, py)` — `anim_stop`, `lock_drag_start_y = lock_y`, `lock_state = LOCK_DRAGGING`, pre-draws opaque `pc_layer` if `pc_needed()`
  - `lock_drag_move(server, py)` — clamps `lock_drag_start_y + (py - py0)` to `[-height, 0.0f]`
  - `lock_drag_end(server, p, cancelled)` — evaluates threshold (`-height * ZT_LOCK_THRESHOLD_FRAC`) and flick velocity (`-ZT_LOCK_FLICK_VY`); starts `SNAP_UP` or `SNAP_DOWN`
  - `lock_enter_keypad(server)` — `anim_stop`, `lock_y = -height`, `pc_pad = true`, `lock_state = LOCK_KEYPAD`, starts keypad idle timer (`ZT_TIMER_PC_IDLE_MS`)
  - `lock_snap_down(server)` — clears `pc_pad`, wipes `pc_typed`, cancels in-flight verify, stops keypad timer, animates `lock_y -> 0.0f` (`ZT_ANIM_LOCK_SNAP_MS`), `lock_state = LOCK_SNAP_DOWN`
  - `lock_enter_unlocking(server)` — `lock_state = LOCK_UNLOCKING`, stops keypad timer, calls `lock_open(server)` (no slide-down; if already at `-height`, stays at `-height`)
  - `lock_anim_step(server)` — called from frame/animation completion path (`zt_render_frame.c` / `ztmetro.c`); promotes `SNAP_UP -> KEYPAD|UNLOCKING` and `SNAP_DOWN -> LOCKED_IDLE`
  - `lock_screen_off(server)` / `lock_screen_on(server)` — enforces screen-off consistency rule (partial PIN keeps `KEYPAD` at `lock_y = -height`; all else resets to `LOCKED_IDLE`).
- No other code path writes `server->lock_y` or starts an animation on `&server->lock_y`.
- **Render order**: When `pc_needed()` or in `LOCK_KEYPAD` / `LOCK_SNAP_UP` / `LOCK_SNAP_DOWN` (with `pc_required` / `pc_layer.tex`), render the **opaque** `pc_layer` **underneath** the lock strip at offset `0`. Draw `lock_layer` (plus status/clock/notes/media/plug) on top at `server->lock_y`. When `lock_y <= -height + 0.5f`, skip drawing the lock strip.
- **DotMatrix (`retro_on(server)`)**: Existing horizontal unlock box behavior preserved unchanged.
