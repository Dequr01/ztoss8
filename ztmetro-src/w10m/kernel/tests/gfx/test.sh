#!/usr/bin/env bash
# test.sh m4|quota|torn|chain: the graphics tests of ../run.sh, which sets SERIAL, DIR, WINROOT, VM and OUT. What they print
# is the same each time; numbers that differ go to the notes (stderr).
# In all of them dwm.exe runs without the phone's shell. m4host.dll, in place of mDWM.dll, shows a picture, green at the
# top and grey at the bottom, and starts m4client.exe. That second process puts a blue rectangle of 400x300 on top
# through dcomp.dll, at 200,300, and moves it to 800,1800 after six seconds; while C:\t\m4anim.txt says "flood", it
# commits without ever waiting instead.
set -uo pipefail
on_device() { adb -s "$SERIAL" shell "$@" < /dev/null; }
APIS="api-ms-win-composition-redirection-l1-1-0=m4host.dll;api-ms-win-composition-windowmanager-l1-1-0=m4host.dll"
on_device "[ -f $DIR/$WINROOT/Windows/System32/m4host.dll ]" || { echo "skipped: no m4host.dll in System32 (tests/build.sh push)"; exit; }
on_device "[ -f $DIR/$WINROOT/Windows/System32/win32kbase.sys ]" || { echo "skipped: no win32kbase.sys in System32"; exit; }

# begin SECONDS [NAME=VALUE...]: starts dwm.exe, under a cmd.exe that stays when dwm.exe ends, as wininit.exe does on
# the phone. So "[exit N]" in $OUT/gfx.txt is the session's.
begin() {
    on_device "rm -f $DIR/screen.bmp $DIR/k.log"
    local n=$1; shift
    VARS="POCKETNT_SCREEN_SIZE=1440x2560 POCKETNT_APISET='$APIS' $*" SECONDS_MAX=$n "$VM" run --system cmd.exe /c 'dwm.exe & sleep 60' < /dev/null > "$OUT/gfx.txt" 2>&1 &
}
finish() { wait; on_device "grep -h 'crash\\]' $DIR/k.log" | head -3; }
until_log() {  # TEXT [HALF SECONDS]
    local i; for i in $(seq "${2:-60}"); do on_device "grep -q '$1' $DIR/k.log 2> /dev/null" && return 0; sleep 0.5; done; return 1
}
client() { on_device "grep -m1 'debug\\] m4client:' $DIR/k.log" | sed 's/^<\([0-9]*\)>.*/\1/'; }
# dwm.exe is the process that loads the driver, the first one of a session.
manager() { on_device "grep -m1 'dcomp\\] win32kbase.sys at' $DIR/k.log" | sed 's/^<\([0-9]*\)>.*/\1/'; }
alive() { [ -n "$1" ] && on_device "[ \"\$(readlink /proc/$1/exe)\" = $DIR/pocketnt ]"; }
stop() {  # ends the run: only programs of this directory
    on_device "for d in /proc/[0-9]*; do [ \"\$(readlink \$d/exe 2>/dev/null)\" = $DIR/pocketnt ] && kill -9 \${d#/proc/}; done" 2> /dev/null
}
rectangle() {  # NAME X Y: whether the blue pixels are exactly the rectangle there, with dwm's picture beside it
    rm -f "$OUT/$1.bmp"
    adb -s "$SERIAL" pull "$DIR/screen.bmp" "$OUT/$1.bmp" > /dev/null 2>&1 || { echo "$1: there is no picture"; return; }
    python3 -I - "$OUT/$1.bmp" "$2" "$3" <<'PICTURE'
import struct, sys
d = open(sys.argv[1], 'rb').read(); x0, y0 = int(sys.argv[2]), int(sys.argv[3])
at, = struct.unpack_from('<I', d, 10); w, h = struct.unpack_from('<ii', d, 18); b = struct.unpack_from('<H', d, 28)[0] // 8
up = h > 0; h = abs(h)
row = lambda y: at + ((h - 1 - y) if up else y) * w * b
found = [(x, y) for y in range(h) for x in range(w) if d[row(y) + x * b: row(y) + x * b + 3] == b'\xff\0\0']
box = (min(p[0] for p in found), min(p[1] for p in found), max(p[0] for p in found), max(p[1] for p in found)) if found else None
right = box == (x0, y0, x0 + 399, y0 + 299) and len(found) == 400 * 300
beside = d[row(y0) + (x0 - 1) * b + 1] > 100 and d[row(y0 + 300) + (x0 + 400) * b + 1] > 100
print('the rectangle is at %d,%d' % (x0, y0) if right else 'asked for %d,%d; blue: %d pixels in %s' % (x0, y0, len(found), box))
if not beside: print('beside it is not the picture of dwm.exe')
PICTURE
}

m4() {
    begin 30
    until_log 'm4client: the shared target is handle' && sleep 2 && rectangle m4a 200 300
    local c d; c=$(client); d=$(manager)
    until_log 'm4client: the rectangle is at 800,1800' && sleep 2 && rectangle m4b 800 1800
    alive "$c" && echo "the client runs"
    alive "$d" && echo "dwm.exe runs"
    stop; finish
}

# The limit of a process in the driver's memory (32 MB, src/dcomp/state.hpp). While dwm.exe stands still, what the client
# commits stays there: its commits have to wait rather than fill the session. Then both go on as before. A slow machine
# needs more than 13 s for the 190,000 commits up to the limit, so dwm.exe stands still until the kernel says it is reached.
quota() {
    on_device "echo flood > $DIR/$WINROOT/t/m4anim.txt"
    begin 100 POCKETNT_FLIPSTATS=1
    until_log 'm4client: flood:' || echo "the client does not commit"
    sleep 4
    local c d i a b; c=$(client); d=$(manager)
    ticks() { on_device "cat /proc/$c/stat 2> /dev/null" | awk '{print $14 + $15}'; }
    # Stopped with a lock of the driver, dwm.exe would hold the client up: again, until the client goes on beside it.
    for i in 1 2 3 4 5 6 7 8 9 10; do
        on_device "kill -STOP $d"; a=$(ticks); sleep 1; b=$(ticks)
        [ $((b - a)) -gt 30 ] && break
        on_device "kill -CONT $d"; sleep 0.3
    done
    until_log 'has not taken: its commits wait' 100; sleep 2; on_device "kill -CONT $d"; sleep 10
    alive "$c" && echo "the client runs"
    alive "$d" && echo "dwm.exe runs"
    stop; finish
    on_device "rm -f $DIR/$WINROOT/t/m4anim.txt"
    local log; log=$(on_device "cat $DIR/k.log")
    echo "$log" | grep -q 'waited [0-9]*\.[0-9] s for the window manager' && echo "its commits waited"
    echo "$log" | grep 'm4client: flood: [0-9]' | tail -2 | grep -q 'flood: [1-9][0-9][0-9][0-9][0-9]* commits, 0 failed' && echo "then they went on"
    echo "$log" | grep -E 'flood: [0-9]* commits, [1-9]|QUOTA|: no more' | head -3
    echo "$log" | grep 'm4client: flood: [0-9]' | tail -1 | sed 's/.*flood: //' >&2
}

# A process of the graphics dies, as Android may kill any at any moment: the client or dwm.exe inside the driver, where
# what they share may be left half changed (POCKETNT_DIE_IN, src/dcomp/memory.cpp), or dwm.exe outside of it. The
# session has to end so that the app starts Windows again (exit status 4), saying why once, and the next one is whole.
torn() {
    local how die d
    for how in client manager outside; do
        echo "--- $how"
        case $how in
            client) die=POCKETNT_DIE_IN=NtDCompositionCommitChannel:20000; on_device "echo flood > $DIR/$WINROOT/t/m4anim.txt" ;;
            manager) die=POCKETNT_DIE_IN=NtDCompositionProcessChannelBatchBuffer:1 ;;
            outside) die= ;;
        esac
        begin 40 $die
        if [ $how = outside ]; then
            until_log 'm4client: the shared target is handle'; sleep 1
            d=$(manager); alive "$d" && on_device "kill -9 $d"
        fi
        finish
        on_device "rm -f $DIR/$WINROOT/t/m4anim.txt"
        grep -o 'exit [0-9]*' "$OUT/gfx.txt"
        on_device "grep -h 'START AGAIN' $DIR/k.log" | tr -d '\r' | sed -E 's/^<[0-9]+> ([0-9.]+ )?//; s/process [0-9]+/process */g'
        on_device "ls -l /proc/[0-9]*/exe 2> /dev/null" | grep -q "$DIR/pocketnt" && echo "processes stayed behind"
    done
    echo "--- the next one"
    begin 20
    until_log 'm4client: the shared target is handle' && sleep 2 && rectangle torn 200 300
    stop; finish
}

# The buffers of a swap chain (gpu.c), drawn by WARP and by the GPU's driver, in a 64-bit and a 32-bit program.
chain() {
    local program who
    for program in gpu gpu32; do
        for who in 0 $program.exe; do
            on_device "rm -f $DIR/k.log"
            echo "--- $program.exe, the GPU is for: $who"
            VARS="POCKETNT_SCREEN_SIZE=1440x2560 POCKETNT_APISET='$APIS' POCKETNT_GPU=$who POCKETNT_GPU_LACKS=ok" SECONDS_MAX=30 \
                "$VM" run --system cmd.exe /c "start /b dwm.exe & sleep 3 & C:\\t\\$program.exe chain & echo done" < /dev/null > "$OUT/gfx.txt" 2>&1 &
            for _ in $(seq 60); do grep -q '^done' "$OUT/gfx.txt" && break; sleep 0.5; done
            stop; wait
            grep -E 'drawn by|a frame|^[a-z ]*: [0-9a-f]{8}$' "$OUT/gfx.txt"
        done
    done
}
"$1"
