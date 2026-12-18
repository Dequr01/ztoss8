#!/usr/bin/env python3
"""Generic Linux evdev multi-touch recorder for ztOS.

Auto-discovers the touchscreen device via /proc/bus/input/devices using
EV_ABS + ABS_MT_POSITION_X/Y capabilities, reads raw input_event structs,
and writes normalized coordinates with millisecond timestamps:
    t_ms,ev,slot,x,y
"""
import argparse
import ctypes
import fcntl
import os
import re
import struct
import sys
import time

EV_SYN = 0x00
EV_ABS = 0x03
SYN_REPORT = 0
ABS_MT_SLOT = 0x2f
ABS_MT_POSITION_X = 0x35
ABS_MT_POSITION_Y = 0x36
ABS_MT_TRACKING_ID = 0x39

EVENT_FMT = "llHHi"
EVENT_SIZE = struct.calcsize(EVENT_FMT)

# _IOR('E', 0x40 + axis, struct input_absinfo) where sizeof(struct input_absinfo) = 24
def _EVIOCGABS(axis: int) -> int:
    return (2 << 30) | (24 << 16) | (ord("E") << 8) | (0x40 + axis)


def find_touch_device() -> str:
    with open("/proc/bus/input/devices", "r", encoding="utf-8", errors="ignore") as f:
        text = f.read()
    for block in text.strip().split("\n\n"):
        if "EV=" not in block or "ABS=" not in block:
            continue
        handlers = re.search(r"Handlers=(.*)", block)
        if not handlers:
            continue
        ev = re.search(r"(event\d+)", handlers.group(1))
        if not ev:
            continue
        path = f"/dev/input/{ev.group(1)}"
        try:
            fd = os.open(path, os.O_RDONLY | os.O_NONBLOCK)
            try:
                buf = ctypes.create_string_buffer(24)
                fcntl.ioctl(fd, _EVIOCGABS(ABS_MT_POSITION_X), buf)
                _, min_x, max_x, _, _, _ = struct.unpack("iiiiii", buf.raw)
                fcntl.ioctl(fd, _EVIOCGABS(ABS_MT_POSITION_Y), buf)
                _, min_y, max_y, _, _, _ = struct.unpack("iiiiii", buf.raw)
                if max_x > min_x and max_y > min_y:
                    return path
            finally:
                os.close(fd)
        except OSError:
            continue
    raise RuntimeError("No ABS_MT touchscreen event device found")


def get_abs_range(fd: int, axis: int):
    buf = ctypes.create_string_buffer(24)
    fcntl.ioctl(fd, _EVIOCGABS(axis), buf)
    _, lo, hi, _, _, _ = struct.unpack("iiiiii", buf.raw)
    return lo, hi


def main() -> int:
    ap = argparse.ArgumentParser(description="Record evdev multitouch trace")
    ap.add_argument("output", help="Output .trace path")
    ap.add_argument("--device", default="", help="Explicit /dev/input/eventN")
    ap.add_argument("--duration", type=float, default=10.0, help="Seconds to record")
    args = ap.parse_args()

    dev = args.device or find_touch_device()
    fd = os.open(dev, os.O_RDONLY)
    min_x, max_x = get_abs_range(fd, ABS_MT_POSITION_X)
    min_y, max_y = get_abs_range(fd, ABS_MT_POSITION_Y)
    dx = max(1, max_x - min_x)
    dy = max(1, max_y - min_y)

    os.makedirs(os.path.dirname(os.path.abspath(args.output)), exist_ok=True)
    slots = {}
    cur_slot = 0
    t0 = None
    deadline = time.monotonic() + args.duration
    print(f"Recording {dev} ({max_x - min_x}x{max_y - min_y}) -> {args.output} for {args.duration}s", file=sys.stderr)

    with open(args.output, "w", encoding="utf-8") as out:
        out.write("# t_ms,ev,slot,x,y  (normalized 0..1)\n")
        dirty_slots = {}
        while time.monotonic() < deadline:
            try:
                raw = os.read(fd, EVENT_SIZE * 64)
            except OSError:
                break
            if not raw:
                break
            for off in range(0, len(raw) - (len(raw) % EVENT_SIZE), EVENT_SIZE):
                sec, usec, etype, code, val = struct.unpack_from(EVENT_FMT, raw, off)
                ts = sec * 1000.0 + usec / 1000.0
                if t0 is None:
                    t0 = ts
                t_rel = ts - t0
                if etype == EV_ABS:
                    if code == ABS_MT_SLOT:
                        cur_slot = val
                    elif code == ABS_MT_TRACKING_ID:
                        st = slots.setdefault(cur_slot, {"active": False, "x": 0.0, "y": 0.0})
                        if val == -1:
                            st["active"] = False
                            dirty_slots[cur_slot] = "up"
                        else:
                            st["active"] = True
                            dirty_slots[cur_slot] = "down"
                    elif code == ABS_MT_POSITION_X:
                        st = slots.setdefault(cur_slot, {"active": True, "x": 0.0, "y": 0.0})
                        st["x"] = max(0.0, min(1.0, (val - min_x) / dx))
                        dirty_slots.setdefault(cur_slot, "move")
                    elif code == ABS_MT_POSITION_Y:
                        st = slots.setdefault(cur_slot, {"active": True, "x": 0.0, "y": 0.0})
                        st["y"] = max(0.0, min(1.0, (val - min_y) / dy))
                        dirty_slots.setdefault(cur_slot, "move")
                elif etype == EV_SYN and code == SYN_REPORT:
                    for s, evname in dirty_slots.items():
                        st = slots.get(s, {"x": 0.0, "y": 0.0})
                        out.write(f"{t_rel:.2f},{evname},{s},{st['x']:.4f},{st['y']:.4f}\n")
                    dirty_slots.clear()
                    out.flush()
    os.close(fd)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
