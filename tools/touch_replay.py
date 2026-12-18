#!/usr/bin/env python3
"""Replay normalized multitouch traces via ztmetro.ctl or /dev/uinput.

Trace format:
    t_ms,ev,slot,x,y
where ev is one of: down, move, up (plus optional comment lines starting with '#')
and x,y are normalized 0..1 coordinates.
"""
import argparse
import fcntl
import os
import struct
import sys
import time

EV_SYN = 0x00
EV_KEY = 0x01
EV_ABS = 0x03
SYN_REPORT = 0
BTN_TOUCH = 0x14a
ABS_MT_SLOT = 0x2f
ABS_MT_POSITION_X = 0x35
ABS_MT_POSITION_Y = 0x36
ABS_MT_TRACKING_ID = 0x39
ABS_MT_TOUCH_MAJOR = 0x30

UI_SET_EVBIT = 0x40045564
UI_SET_KEYBIT = 0x40045565
UI_SET_ABSBIT = 0x40045567
UI_DEV_CREATE = 0x5501
UI_DEV_DESTROY = 0x5502

EVENT_FMT = "llHHi"


def load_trace(path: str):
    events = []
    with open(path, "r", encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if not line or line.startswith("#"):
                continue
            parts = [p.strip() for p in line.split(",")]
            if len(parts) < 5:
                continue
            events.append((
                float(parts[0]),
                parts[1],
                int(parts[2]),
                float(parts[3]),
                float(parts[4]),
            ))
    return events


def replay_ctl(events, ctl_path: str, width: float, height: float, speed: float, fast: bool):
    if not os.path.exists(ctl_path):
        raise FileNotFoundError(f"Control pipe not found: {ctl_path}")
    t_start = time.monotonic()
    first_ts = events[0][0] if events else 0.0
    with open(ctl_path, "w", encoding="utf-8", buffering=1) as ctl:
        for ts, ev, slot, nx, ny in events:
            if not fast:
                target = t_start + ((ts - first_ts) / 1000.0) / max(0.01, speed)
                delay = target - time.monotonic()
                if delay > 0:
                    time.sleep(delay)
            px = nx * width
            py = ny * height
            if ev == "down":
                ctl.write(f"down {slot} {px:.1f} {py:.1f}\n")
            elif ev == "move":
                ctl.write(f"move {slot} {px:.1f} {py:.1f}\n")
            elif ev == "up":
                ctl.write(f"up {slot}\n")
            elif ev == "palm":
                ctl.write(f"down {slot} {px:.1f} {py:.1f}\n")
                ctl.write(f"up {slot}\n")


def _emit(fd: int, etype: int, code: int, val: int):
    now = time.time()
    sec = int(now)
    usec = int((now - sec) * 1_000_000)
    os.write(fd, struct.pack(EVENT_FMT, sec, usec, etype, code, val))


def replay_uinput(events, speed: float, fast: bool):
    fd = os.open("/dev/uinput", os.O_WRONLY | os.O_NONBLOCK)
    try:
        fcntl.ioctl(fd, UI_SET_EVBIT, EV_SYN)
        fcntl.ioctl(fd, UI_SET_EVBIT, EV_KEY)
        fcntl.ioctl(fd, UI_SET_KEYBIT, BTN_TOUCH)
        fcntl.ioctl(fd, UI_SET_EVBIT, EV_ABS)
        for ax in (ABS_MT_SLOT, ABS_MT_TRACKING_ID, ABS_MT_POSITION_X, ABS_MT_POSITION_Y, ABS_MT_TOUCH_MAJOR):
            fcntl.ioctl(fd, UI_SET_ABSBIT, ax)

        name = b"ztos-touch-replay".ljust(80, b"\x00")
        header = struct.pack("80sHHHHI", name, 0x03, 0x1d6b, 0x0001, 1, 0)
        absmax = [0] * 64
        absmin = [0] * 64
        absfuzz = [0] * 64
        absflat = [0] * 64
        absmax[ABS_MT_SLOT] = 9
        absmax[ABS_MT_TRACKING_ID] = 65535
        absmax[ABS_MT_POSITION_X] = 4095
        absmax[ABS_MT_POSITION_Y] = 4095
        absmax[ABS_MT_TOUCH_MAJOR] = 255
        dev_struct = header + struct.pack("64i", *absmax) + struct.pack("64i", *absmin) + struct.pack("64i", *absfuzz) + struct.pack("64i", *absflat)
        os.write(fd, dev_struct)
        fcntl.ioctl(fd, UI_DEV_CREATE)
        time.sleep(0.15)

        t_start = time.monotonic()
        first_ts = events[0][0] if events else 0.0
        active = set()
        next_tid = 1
        tids = {}

        for ts, ev, slot, nx, ny in events:
            if not fast:
                target = t_start + ((ts - first_ts) / 1000.0) / max(0.01, speed)
                delay = target - time.monotonic()
                if delay > 0:
                    time.sleep(delay)
            ax = int(max(0.0, min(1.0, nx)) * 4095)
            ay = int(max(0.0, min(1.0, ny)) * 4095)
            _emit(fd, EV_ABS, ABS_MT_SLOT, slot)
            if ev == "down":
                tids[slot] = next_tid
                next_tid += 1
                _emit(fd, EV_ABS, ABS_MT_TRACKING_ID, tids[slot])
                _emit(fd, EV_ABS, ABS_MT_POSITION_X, ax)
                _emit(fd, EV_ABS, ABS_MT_POSITION_Y, ay)
                _emit(fd, EV_ABS, ABS_MT_TOUCH_MAJOR, 12)
                if not active:
                    _emit(fd, EV_KEY, BTN_TOUCH, 1)
                active.add(slot)
            elif ev == "move":
                _emit(fd, EV_ABS, ABS_MT_POSITION_X, ax)
                _emit(fd, EV_ABS, ABS_MT_POSITION_Y, ay)
            elif ev == "up":
                _emit(fd, EV_ABS, ABS_MT_TRACKING_ID, -1)
                active.discard(slot)
                if not active:
                    _emit(fd, EV_KEY, BTN_TOUCH, 0)
            _emit(fd, EV_SYN, SYN_REPORT, 0)
        time.sleep(0.05)
        fcntl.ioctl(fd, UI_DEV_DESTROY)
    finally:
        os.close(fd)


def main() -> int:
    ap = argparse.ArgumentParser(description="Replay multitouch trace")
    ap.add_argument("trace", help="Input .trace file")
    ap.add_argument("--mode", choices=["ctl", "uinput"], default="ctl")
    ap.add_argument("--ctl", default=os.path.join(os.environ.get("XDG_RUNTIME_DIR", "/run/user/1001"), "ztmetro.ctl"))
    ap.add_argument("--width", type=float, default=360.0, help="Logical width in points (ctl mode)")
    ap.add_argument("--height", type=float, default=740.0, help="Logical height in points (ctl mode)")
    ap.add_argument("--speed", type=float, default=1.0)
    ap.add_argument("--fast", action="store_true", help="Replay without inter-event sleeps")
    args = ap.parse_args()

    events = load_trace(args.trace)
    if not events:
        print(f"No events in {args.trace}", file=sys.stderr)
        return 1
    if args.mode == "ctl":
        replay_ctl(events, args.ctl, args.width, args.height, args.speed, args.fast)
    else:
        replay_uinput(events, args.speed, args.fast)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
