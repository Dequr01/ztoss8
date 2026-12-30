#!/usr/bin/env bash
# The regression test: runs the guest tests and the start of the phone in the VM, and compares what they print with
# tests/expected. About a minute. Needs a built kernel (scripts/build.sh) and drive C: on the device (vm.sh root).
# A test that finds something missing that it needs prints "skipped: why"; it counts as neither passed nor failed.
#   run.sh [NAME...]        all tests, or those named
#   run.sh --accept [NAME...]   writes down what they print as expected; look at it before
# BUILD and DIR as for vm.sh: another build of the kernel, and a directory on the device of one's own.
# boot has to come first: com starts services in the same registry, and the start after it is no first one any more.
# The registry is that of the image while the tests run: what programs have changed in it is put back afterwards.
set -uo pipefail
export PATH="$HOME/Library/Android/sdk/platform-tools:$PATH"
HERE="$(cd "$(dirname "$0")" && pwd)"
export SERIAL="${SERIAL:-127.0.0.1:6520}" DIR="${DIR:-/data/local/tmp/kernel}" WINROOT="${WINROOT:-core}"
VM="$HERE/../scripts/vm.sh" WANT="$HERE/expected"
OUT="$HERE/../../work/build/tests/$(basename "$DIR")/out"  # one for each directory on the device, as for build.sh
accept=0
[ "${1:-}" = --accept ] && accept=1 && shift
names=("$@")
[ $# -gt 0 ] || names=(boot app forward trap poplist keyed stack view wait port promise views remote window refresh messages queue touch readers buttons sinks fingers net socks stranger wfp phone nlm wifi devquery devices devrace camera consent sound console security acting rights programs loglimit outside trace disk cpu crypt saved position path setting token hive keys regnotify oplock states quirk protect jit transaction link names apps full journal index regrace cells job budget com critical ends leave killed dwm shared m4 quota torn gpu chain cmd32 saved32 io32 trap32 fault32 code32 cache32 threads32 port32 promise32 views32 window32 net32 socks32 crypt32 float32 vector32 crc32 sweep forward32 camera32 tls https https32 arch)
journal="$DIR/$WINROOT/Windows/System32/config/POCKETNT.JOURNAL"
mkdir -p "$OUT" "$WANT"

# What differs from run to run: accounts' random numbers, ids, sizes, times.
plain() {
    tr -d '\r' | sed -E 's/S-1-5-21(-[0-9]+)+/S-1-5-21-*/g; s/[0-9]+ ms/* ms/g'
}
run() { SECONDS_MAX="${1}" "$VM" run -v "${@:2}" < /dev/null 2>&1; }
on_device() { adb -s "$SERIAL" shell "$@" < /dev/null; }

has_rights() {
    on_device "getfattr -n user.nt.rights $DIR/$WINROOT 2>/dev/null | grep -q user.nt.rights && [ -f $DIR/security.bin ]" && return
    echo "skipped: no security.bin, or a drive that was started without it before: make a new one (vm.sh root)"
    return 1
}
# What the log's limits have left of the list of loglimit.exe.
limits() {
    "$VM" log | awk '/^<[0-9]+> \[files\] .*loglimit.txt/ {++lines; bytes += length($0) + 1; if (full) ++after}
        /\[log\] THE LOG IS NOT/ {++full} /\[log\] THE LIST OF/ {++ended}
        END {print (bytes < 900000 ? lines " refused" : bytes < 1010000 ? "1 MB of refusals" : bytes " BYTES OF REFUSALS") (full ? ", all after the log was full: " (after == lines ? "yes" : "no") : "")
             print "said that the log is not complete: " full + 0 ", that the list is not: " ended + 0}'
}

# No path leads out of the drives, for a user's program nor for the system's. With --host-drive many do: the test finds them.
outside() {
    local t="$DIR/$WINROOT/t"
    on_device "cd $DIR; rm -rf outside.*; echo secret > outside.txt; ln -sfn $DIR $t/out; ln -sfn $DIR/outside.txt $t/out.txt; ln -sfn ../Windows $t/in"
    run 60 'C:\t\outside.exe' "${DIR#/}"
    run 60 --system 'C:\t\outside.exe' "${DIR#/}"
    on_device "cd $DIR; ls outside.*; cat outside.txt"
    echo "--- with --host-drive"
    run 60 --host-drive 'C:\t\outside.exe' "${DIR#/}" | grep -E '^(drives|volumes|links|Z:)'
    on_device "cd $DIR; rm -rf outside.* $t/out $t/out.txt $t/in"
}
# Requests to a server of our own on this machine, which the device sees as a port of its own. A fault of any program, above
# all of lsass.exe, is in the log.
https() {
    local out="$OUT/https.port" server port
    rm -f "$out"  # of the test before
    python3 -I "$HERE/https.py" > "$out" &
    server=$!
    for _ in $(seq 100); do [ -s "$out" ] && break; sleep 0.1; done
    port=$(adb -s "$SERIAL" reverse tcp:0 "tcp:$(cat "$out")")
    VARS="POCKETNT_OFFLINE=1 POCKETNT_SCREEN_SIZE=1440x2560" run 170 ${2:-} --boot "C:\\t\\$1.exe" "$port"
    adb -s "$SERIAL" reverse --remove "tcp:$port"
    kill $server; wait $server 2> /dev/null
    "$VM" log | grep -aE '\[exception\] access violation|lsass.exe has ended' | sed -E 's/^<[0-9]+> ([0-9.]+ )?//' | sort | uniq -c
}
# Windows' audio service, its engine and our endpoint play for a 64-bit and a 32-bit program, and what reaches the loudspeaker
# is each frame that they sent. The other way round what the microphone hears reaches a program that records. The devices come
# only when the image's apps are installed.
sound() {
    local sys="$DIR/$WINROOT/Windows/System32" mark="$DIR/$WINROOT/Windows/System32/config/POCKETNT.APPS"
    on_device "[ -f $sys/pntspeaker.dll ]" || { echo "skipped: no pntspeaker.dll in System32 (driver/speaker/build.sh)"; return; }
    on_device "[ -f $sys/pntmic.dll ]" || { echo "skipped: no pntmic.dll in System32 (driver/microphone/build.sh)"; return; }
    # With the mark, the kernel sets the audio services to start by themselves. So the registry is put back in the end.
    on_device "rm -f $DIR/played.raw $DIR/apps.made; [ -f $mark ] || { : > $mark; : > $DIR/apps.made; cp $journal $DIR/journal.sound; }"
    # Once more if pacmanserver ends the start, as start_phone does it.
    local out
    for out in "$OUT/sound.first.log" "$OUT/sound.second.log" ""; do
        VARS="POCKETNT_SOUND=$DIR/played.raw POCKETNT_MICROPHONE=steps POCKETNT_SCREEN_SIZE=1440x2560" run 90 --system --boot 'C:\Windows\System32\cmd.exe' /c \
            'C:\t\speaker.exe & C:\t\play.exe & C:\t\play32.exe & C:\t\volume.exe & C:\t\record.exe & C:\t\record32.exe' > "$OUT/sound.raw"
        [ -n "$out" ] && grep -q '^\[exit 4\]' "$OUT/sound.raw" || break
        "$VM" log > "$out"
        LC_ALL=C grep -aq 'START AGAIN: .* 0xc0000409 .*WPTCBCritical' "$out" || break
        echo "pacmanserver ended this start, see ${out##*/}" >&2
    done
    sed -E 's/\{[0-9a-f-]{36}\}/{*}/' "$OUT/sound.raw"
    on_device "[ -f $DIR/apps.made ] && rm -f $mark $DIR/apps.made ${journal%JOURNAL}INDEX $journal && [ -f $DIR/journal.sound ] && mv $DIR/journal.sound $journal"
    adb -s "$SERIAL" pull "$DIR/played.raw" "$OUT/played.raw" > /dev/null 2>&1
    on_device "rm -f $DIR/played.raw"
    python3 -I "$HERE/sound.py" "$OUT/played.raw" 2
}
# The window manager without the phone's shell: tests/gfx/dwmhost.c in place of mDWM.dll asks dwmcore.dll for a picture,
# green at the top fading to grey at the bottom. It has to be on the screen, and dwm.exe has to be the same process
# after 16 s. The process is the one of the first thread that runs a result check of dwmcore.dll (POCKETNT_HRTRACE).
dwm() {
    local sys="$DIR/$WINROOT/Windows/System32" picture="$OUT/dwm.bmp" tid pid first last
    on_device "[ -f $sys/dwmhost.dll ]" || { echo "skipped: no dwmhost.dll in System32 (tests/build.sh push)"; return; }
    on_device "[ -f $sys/win32kbase.sys ]" || { echo "skipped: no win32kbase.sys in System32"; return; }
    on_device "rm -f $DIR/screen.bmp"
    local apis="api-ms-win-composition-redirection-l1-1-0=dwmhost.dll;api-ms-win-composition-windowmanager-l1-1-0=dwmhost.dll"
    VARS="POCKETNT_SCREEN_SIZE=1440x2560 POCKETNT_HRTRACE=dwmcore.dll POCKETNT_APISET='$apis'" SECONDS_MAX=20 \
        "$VM" run -v --system dwm.exe < /dev/null > /dev/null 2>&1 &
    sleep 8
    tid=$("$VM" log | grep -m1 -oE '\[trace\] [0-9]+ dwmcore\.dll\+' | grep -oE '[0-9]+')
    pid=$(on_device "grep Tgid /proc/${tid:-0}/status 2> /dev/null" | tr -dc 0-9)
    first=$(on_device "awk '{print \$22}' /proc/${pid:-0}/stat 2> /dev/null")
    sleep 8
    last=$(on_device "awk '{print \$22}' /proc/${pid:-0}/stat 2> /dev/null")
    wait
    if [ -z "$first" ]; then echo "dwm.exe ran no code of dwmcore.dll"
    elif [ "$first" = "$last" ]; then echo "dwm.exe still runs after 16 s"
    else echo "dwm.exe has ended"; fi
    rm -f "$picture"
    adb -s "$SERIAL" pull "$DIR/screen.bmp" "$picture" > /dev/null 2>&1 || { echo "there is no picture"; return; }
    python3 -I - "$picture" <<'PICTURE'
import struct, sys
d = open(sys.argv[1], 'rb').read()
at, = struct.unpack_from('<I', d, 10); w, h = struct.unpack_from('<ii', d, 18); bits, = struct.unpack_from('<H', d, 28)
up = h > 0; h = abs(h)
def pixel(x, y):
    p = at + ((h - 1 - y) if up else y) * w * bits // 8 + x * bits // 8
    return d[p + 2], d[p + 1], d[p]
rows = sum(len({pixel(x, y) for x in range(0, w, 45)}) == 1 for y in range(0, h, 40))
print('picture %dx%d, %s' % (w, h, 'each row one colour' if rows == len(range(0, h, 40)) else 'with rows of more colours'))
print('top %d %d %d, bottom %d %d %d' % (*pixel(0, 0), *pixel(w - 1, h - 1)))
PICTURE
}
# The mark for "the apps of the image are installed", which the kernel sets when AppPreInstaller.exe has ended and Settings
# is there. The drive is made of links to the other one's files, and cmd.exe has the installer's name.
apps() {
    local from="$DIR/$WINROOT" to="$DIR/apps" all="Data/ProgramData/Microsoft/Windows/AppRepository" case
    on_device "mkdir -p $to/Windows/System32/config $to/$all; rm -f $to/Windows/System32/config/POCKETNT.*
        ln -sf $from/Windows/* $to/Windows/ 2> /dev/null; ln -sf $from/Windows/System32/* $to/Windows/System32/ 2> /dev/null
        for h in SYSTEM SOFTWARE SAM SECURITY DRIVERS DEFAULT; do ln -sf $from/Windows/System32/config/\$h $to/Windows/System32/config/; done
        ln -sf $from/Windows/System32/cmd.exe $to/Windows/System32/AppPreInstaller.exe"
    for case in none Packages PACKAGES; do
        echo "--- $case"
        on_device "cd $to/$all; rmdir */* * 2> /dev/null; rm -f $to/Windows/System32/config/POCKETNT.APPS
            [ $case = none ] || mkdir -p $case/2a4e62d8-8809-4787-89f8-69d0f01654fb_test"
        WINROOT=apps VARS="POCKETNT_SHARED_IMAGES=0" run 20 --host-drive 'C:\Windows\System32\AppPreInstaller.exe' /c exit
        on_device "cd $to/Windows/System32/config; ls POCKETNT.APPS 2> /dev/null"
        "$VM" log | grep -E 'installer of the apps|have been installed' | sed "s/^<[0-9]*> //; s|$DIR/||"
    done
    # With our service, which looks for what is missing: an older one has no say, a newer one has the last word. It may be cut
    # off together with the session, before it has said so or just after (it goes on for ever here): the next start asks again.
    local most setup='C:\Programs\W10M\setup.exe' ever='for /l %i in (0,0,1) do @rem'
    local set='C:\Windows\System32\reg.exe add HKLM\SYSTEM\CurrentControlSet\Services\W10MApps /t REG_DWORD /d 1 /f /v'
    on_device "mkdir -p $to/Programs/W10M; ln -sf $from/Windows/System32/cmd.exe $to/Programs/W10M/setup.exe; rm -f $to/Windows/System32/config/POCKETNT.APPS
        rmdir $to/$all/*/*"  # also if Settings is what is missing
    for case in "$setup /c exit" "$setup /c $set ChecksApps" 'C:\Windows\System32\AppPreInstaller.exe /c exit' "$setup /c $ever" "$setup /c exit" \
                "$setup /c $set AppsComplete & $ever" "$setup /c exit"; do
        echo "--- $case" | sed 's/ add HK.* \/v / /'
        case "$case" in *for*) most=5 ;; *) most=20 ;; esac
        WINROOT=apps VARS="POCKETNT_SHARED_IMAGES=0" run $most --host-drive ${case%% /c *} /c "${case#* /c }"
        on_device "cd $to/Windows/System32/config; ls POCKETNT.APPS 2> /dev/null"
        "$VM" log | grep -E 'said that all|have been installed' | sed "s/^<[0-9]*> //; s|$DIR/||"
    done
}
# Processes die in the middle of anything, in four sessions. Each goes on without them, or, if one held a lock of the
# session when it died, ends to start again and says so (DESIGN 3.7a). Nothing else, and nobody stays behind.
killed() {
    local i kills total=0 again=0
    for i in 1 2 3 4; do
        on_device "cd $DIR; rm -f k.log; (sh killer.sh keep.out 4 $DIR/pocketnt > killer.out 2> /dev/null) &
            timeout -s KILL 30 ./pocketnt --root $WINROOT --log k.log -v 'C:\\t\\ends.exe' keep 5 > keep.out 2>&1; echo \"[exit \$?]\" >> keep.out; wait"
        kills=$(on_device "cat $DIR/killer.out" | tr -dc 0-9)
        total=$((total + kills))
        if "$VM" log | grep -q 'START AGAIN: process [0-9]* held the locks'; then
            again=$((again + 1))
            on_device "tail -1 $DIR/keep.out" | grep -q 'exit 4]' || { echo "a session that has to start again did not end well"; on_device "tail -3 $DIR/keep.out"; }
        else
            on_device "cat $DIR/keep.out" | tr -d '\r' | grep -qx "$kills were killed" || echo "not as many ended as were killed"
            on_device "tail -1 $DIR/keep.out" | grep -q 'exit 0]' || echo "a session that could go on did not end well"
        fi
        sleep 0.5
        on_device "ls -l /proc/[0-9]*/exe 2> /dev/null" | grep -q "$DIR/pocketnt" && echo "processes stayed behind"
    done
    echo "$total killed, $again of 4 sessions start again" >&2
    [ "$total" -gt 10 ] && echo "enough were killed"
}
# The translator against QEMU's processor: 31,000 pieces of Thumb code and what comes of each (arm32/sweep.c). The file is that of
# "sweep.py make 32"; it has to be made again only if sweep.py changes. tests/sweep_mac compares others, and more, on the Mac.
sweep() {
    local file="$DIR/$WINROOT/t/sweep.bin"
    on_device "grep -q aes /proc/cpuinfo && grep -q sha1 /proc/cpuinfo && grep -q crc32 /proc/cpuinfo" || { echo "skipped: this processor lacks some of the instructions"; return; }
    gzip -dc "$HERE/arm32/sweep.bin.gz" > "$OUT/sweep.bin" && adb -s "$SERIAL" push "$OUT/sweep.bin" "$file" > /dev/null 2>&1
    run 60 'C:\t\sweep.exe'
    on_device "rm -f $file"
}
# The phone as the app starts it (--session). Android counts every process, so the kernel has one of its own there, the
# session's host. A program that a signal ends is named in the log and leaves nothing behind; without the host nobody stays.
app() {
    on_device "cd $DIR; rm -f k.log
        ours() { for d in /proc/[0-9]*; do [ \"\$(readlink \$d/exe 2> /dev/null)\" = $DIR/pocketnt ] && echo \${d#/proc/}; done; }
        POCKETNT_SCREEN_SIZE=1440x2560 ./pocketnt --root $WINROOT --log k.log -v --no-console --session pnt-app-test --boot > /dev/null 2>&1 < /dev/null &
        host=\$!; sleep 8; own=0; all=0; one=; two=none
        for p in \$(ours); do all=\$((all + 1)); grep -aq \"^<\$p> .boot. [A-Za-z]:\" k.log || own=\$((own + 1)); done
        echo \"the kernel's own processes: \$own\"; echo \"\$all processes\" >&2
        lsa=\$(sed -n 's/.*lsass.exe as child \([0-9]*\):.*/\1/p' k.log)
        ran() { set -- \$(cut -d' ' -f14,15 /proc/\$lsa/stat); echo \$((\$1 + \$2)); }
        then=\$(ran); sleep 2; now=\$(ran)
        [ \$((now - then)) -gt 60 ] && echo \"lsass.exe does not rest: \$((now - then)) of 200 ticks\"
        for p in \$(sed -n 's/.*svchost.exe as child \([0-9]*\): .* -k NetworkService\$/\1/p' k.log); do one=\$p; done
        for p in \$(sed -n 's/^<\([0-9]*\)>.*looks after the index\$/\1/p' k.log); do two=\$p; done
        [ -d /proc/\$two ] && echo 'the index of the registry has a process'
        kill -VTALRM \$one; sleep 1
        [ -d /proc/\$one ] && echo 'the ended program is still there'
        grep -a \"<\$one>.*by signal\" k.log | sed 's/<[0-9]*> //'
        kill -KILL \$host; sleep 2; echo \"left without the host: \$(ours | wc -l)\""
}
# What the device answers; and what a display is told that sits where the app does, on the session's socket.
haptics() {
    local name port
    name="pnt-haptics-$(basename "$DIR")"
    run 20 'C:\t\haptics.exe'
    echo '--- from a 32-bit program, after two values were changed'; run 20 --system 'C:\t\haptics.exe' set; run 20 'C:\t\haptics32.exe'
    echo '--- without a motor'; VARS="POCKETNT_MOTOR=0" run 20 'C:\t\haptics.exe' | head -2
    echo '--- told'
    port=$(adb -s "$SERIAL" forward tcp:0 "localabstract:$name")
    on_device "cd $DIR; rm -f k.log; POCKETNT_SCREEN_SIZE=1440x2560 timeout -s KILL 50 ./pocketnt --root $WINROOT --log k.log -v --no-console --session $name > /dev/null 2>&1 < /dev/null" &
    python3 -I "$HERE/haptics.py" "$port"
    wait $!
    adb -s "$SERIAL" forward --remove "tcp:$port"
}
# Starts the phone, and once more in the one case in which the app would do so, too: these tests end their sessions by force,
# and if pacmanserver.dll was just writing an app into the database of tiles, it ends the next start by an error of its own
# (docs/research/02-kernel.md, section 5). The log of any start that ended so is kept.
start_phone() {
    local out
    for out in "$OUT/boot.first.log" "$OUT/boot.second.log" ""; do
        VARS="POCKETNT_SCREEN_SIZE=1440x2560" SECONDS_MAX=120 "$VM" boot < /dev/null > "$OUT/boot.raw" 2>&1
        [ -n "$out" ] && tr -d '\r' < "$OUT/boot.raw" | grep -q '^\[exit 4\]' || break
        "$VM" log > "$out"
        LC_ALL=C grep -aq 'START AGAIN: .* 0xc0000409 .*WPTCBCritical' "$out" || break
        echo "pacmanserver ended this start, see ${out##*/}" >&2
    done
    cat "$OUT/boot.raw"
}
one() {
    case "$1" in
        # Which services run and what they have published; not in which processes.
        # The shell has pictures for this size only; with another one dwm.exe ends, and with it the session.
        # WinHttpAutoProxySvc and CDPSvc run if somebody has asked for them in this time, which is chance.
        boot) start_phone | sed '/^--- automatic/,/^--- [0-9]/{/^---/!d;}' |
                  awk '/^--- the others/ {skip = 1} /^--- [0-9]/ {skip = 0} skip {next}
                       $2 == "RUNNING" && ($1 == "WinHttpAutoProxySvc" || $1 == "CDPSvc") {++chance; next}
                       $2 == "RUNNING" {print $1; next} /settled after|Linux processes/ {print > "/dev/stderr"; next}
                       /^--- [0-9]+ running/ {$2 -= chance} {print}' ;;
        # A new process has the system's search path in front of the user's, also the first after a start.
        path) run 20 --system 'C:\Windows\System32\cmd.exe' /c 'echo %PATH%' ;;
        # The display's refresh rate: 60 if nothing is said, 90 and 120, and 60 again for what is no rate from 30 to 240.
        refresh) run 20 'C:\t\refresh.exe'
                 for hz in 90 120 20 999 abc 120abc; do
                     echo "--- $hz"
                     VARS="POCKETNT_REFRESH_RATE=$hz" run 20 'C:\t\refresh.exe'
                 done ;;
        hive) for which in "" again 3 4 5; do run 20 'C:\t\hive.exe' $which; done ;;
        # In three sessions, one after the other: what a new process has from the index is what the whole journal says.
        index) for n in 1 2 3; do
                   VARS="POCKETNT_INDEX=check,every=1" run 100 'C:\t\index.exe' $n
                   "$VM" log | LC_ALL=C grep -aE 'index check|INDEX IS WRONG|index is not used|cannot be written' |
                       LC_ALL=C sed -E 's/^<[0-9]*> ([0-9.]+ )?//; s/ [0-9]+ keys,//; s/;.*//' | LC_ALL=C sort -u
               done ;;
        # Two threads let go of the last two proxies of an object: it went twice, and the session had to start again.
        cells) run 100 'C:\t\cells.exe' ;;
        # Before writers kept each other out, programs crashed here.
        regrace) for n in 1 2 3; do run 60 'C:\t\regrace.exe'; done ;;
        # Half a record, of a process that was killed while it wrote: the changes before and after it are kept.
        journal) half="printf '\\3\\0\\0\\0\\1\\0\\0\\0\\377\\0' >> $journal"
                 k='HKLM\SOFTWARE\Journal' q="reg query HKLM\SOFTWARE\Journal"
                 run 20 --system 'C:\Windows\System32\cmd.exe' /c "reg add $k /v before /d 1 /f"
                 adb -s "$SERIAL" shell "$half"
                 (sleep 1.5; adb -s "$SERIAL" shell "$half") &
                 run 20 --system 'C:\Windows\System32\cmd.exe' /c "reg add $k /v next /d 2 /f & sleep 3 & reg add $k /v after /d 3 /f & $q"
                 wait
                 "$VM" log | grep -c 'cutting off'
                 run 20 --system 'C:\Windows\System32\cmd.exe' /c "$q"
                 # Two transactions that make a key each: one is whole, of the other the last byte is missing.
                 for less in 0 1; do
                     adb -s "$SERIAL" shell "printf '$(python3 -I "$HERE/transaction.py" "key$less" "$less")' >> $journal"
                 done
                 run 20 --system 'C:\Windows\System32\cmd.exe' /c "$q /s" ;;
        # Two fingers and a cancelled one by the lines for that, one by those for a mouse; the first comes down twice.
        touch) on_device "rm -f $DIR/input; touch $DIR/input"
               (sleep 3; on_device "for l in 'T 1 1 0 d 100 200' 'T 2 2 0 m 110 200 1 d 700 2000' 'T 3 2 0 u 110 200 1 m 700 1990' \
                    'T 4 0' 'T 5 1 0 d 50 60' 'T 6 1 0 c 50 60' 'm 300 400 0' 'm 300 400 1' 'm 310 400 1' 'm 310 400 0' 'T 7 1 9 d 9 9'
                    do echo \"\$l\" >> $DIR/input; sleep 0.1; done") &
               VARS="POCKETNT_SCREEN_SIZE=1440x2560 POCKETNT_INPUT=$DIR/input" run 20 'C:\t\touch.exe'
               wait ;;
        readers) on_device "rm -f $DIR/input; touch $DIR/input"
               (sleep 3; on_device "i=0; while [ \$i -lt 4000 ]; do echo \"T \$i 1 0 m \$((100+i%900)) 200\"; i=\$((i+1)); [ \$((i%40)) = 0 ] && sleep 0.03; done >> $DIR/input
                    echo 'T 4000 1 0 m 9 9' >> $DIR/input") &
               VARS="POCKETNT_SCREEN_SIZE=1440x2560 POCKETNT_INPUT=$DIR/input" run 40 'C:\t\readers.exe'
               wait ;;
        # A press with repetitions, buttons, two of them at once, Shift; a release that was no press; "z 0 0": the display goes out of sight while two
        # keys are held. The second time 300 strokes come before the first is read, and C stays down.
        buttons) on_device "rm -f $DIR/input; touch $DIR/input"
               (sleep 3; on_device "for l in 'k 65 1' 'k 65 1' 'k 65 1' 'k 65 0' 'k 175 1' 'k 175 0' 'k 166 1' 'k 166 0' 'k 38 1' 'k 38 0' \
                    'k 16 1' 'k 49 1' 'k 49 0' 'k 16 0' 'k 66 0' 'k 66 1' 'k 173 1' 'k 174 1' 'k 173 0' 'z 0 0' 'k 27 1' 'k 27 0'
                    do echo \"\$l\" >> $DIR/input; sleep 0.1; done") &
               VARS="POCKETNT_SCREEN_SIZE=1440x2560 POCKETNT_INPUT=$DIR/input" run 40 'C:\t\buttons.exe'
               wait
               on_device "rm -f $DIR/input; touch $DIR/input"
               (sleep 3; on_device "i=0; while [ \$i -lt 150 ]; do echo 'k 65 1'; echo 'k 65 0'; i=\$((i+1)); [ \$i = 9 ] && echo 'k 67 1'; done >> $DIR/input") &
               VARS="POCKETNT_SCREEN_SIZE=1440x2560 POCKETNT_INPUT=$DIR/input" run 40 'C:\t\buttons.exe' late
               wait ;;
        # Whether the session goes on, or ends to start again.
        critical) for how in undone process thread asked shutdown; do
                      echo "--- $how"; run 20 --system 'C:\t\critical.exe' $how | grep -v '^\[exit'
                      "$VM" log | grep 'START AGAIN' | sed -E 's/^<[0-9]+> ([0-9.]+ )?//; s/(process|thread) [0-9]+/\1 */g'
                  done ;;
        # The disk is not filled for this: the journal is told that there is no more, a file asks for more than there can be.
        full) VARS="POCKETNT_JOURNAL_LIMIT=32000000" run 60 --system 'C:\t\full.exe'; run 20 --system 'C:\t\full.exe' after ;;
        # The same twice: the other process is ended by the program, and by a signal from outside.
        shared|keyed) run 30 "C:\\t\\$1.exe"
                on_device "cd $DIR; rm -f k.log; (sh killer.sh $1.out 6 $DIR/pocketnt > /dev/null 2>&1) &
                    timeout -s KILL 30 ./pocketnt --root $WINROOT --log k.log -v 'C:\\t\\$1.exe' outside > $1.out 2>&1; echo \"[exit \$?]\" >> $1.out
                    wait; sed 's/^busy .*/  (a signal)/' $1.out" ;;
        link) run 20 --system 'C:\t\link.exe' ;;
        nlm) local in="$DIR/$WINROOT/t/nlm.in"
             on_device ": > $in"
             VARS="POCKETNT_SCREEN_SIZE=1440x2560 POCKETNT_INPUT=$in" run 90 --system --boot 'C:\t\nlm.exe' ;;
        # Without Wi-Fi, here and in devices: on a drive with its services the two network adapters would be among what is counted.
        devquery) VARS="POCKETNT_WIFI=0" run 30 'C:\t\devquery.exe' ;;
        wifi) local in="$DIR/$WINROOT/t/wifi.in"
              on_device ": > $in"
              VARS="POCKETNT_WIFI=1 POCKETNT_SCREEN_SIZE=1440x2560 POCKETNT_INPUT=$in" run 30 --system 'C:\t\wifi.exe' ;;
        # Under the name of the settings, for they must be in front.
        join) local t="$DIR/$WINROOT/t"
              on_device ": > $t/wifi.in; cp $t/join.exe $t/SystemSettings.Phone.exe"
              VARS="POCKETNT_WIFI=1 POCKETNT_SCREEN_SIZE=1440x2560 POCKETNT_INPUT=$t/wifi.in" run 60 --system 'C:\t\SystemSettings.Phone.exe'
              on_device "rm -f $t/SystemSettings.Phone.exe; echo \"the app was asked for the list \$(grep -c \"Android's panel\" $DIR/k.log) times, and \$(grep -c 'three within a minute' $DIR/k.log) times it was not\"" ;;
        phone) local in="$DIR/$WINROOT/t/phone.in"
               on_device ": > $in"
               VARS="POCKETNT_SCREEN_SIZE=1440x2560 POCKETNT_INPUT=$in POCKETNT_ZONE_LATE=300" run 60 --system --boot 'C:\t\phone.exe'
               run 20 --system 'C:\t\phone.exe' 1; run 20 --system 'C:\t\phone.exe' 2 ;;
        # Another device in a network of our own, which takes root: a test device's own, the phone's app never has it.
        stranger) on_device "[ -x /system/xbin/su ]" || { echo "skipped: no su on the device"; return; }
                  adb -s "$SERIAL" push "$HERE/stranger.sh" "$DIR/" > /dev/null 2>&1
                  on_device "su 0 sh $DIR/stranger.sh $DIR $WINROOT" ;;
        rights) has_rights || return
                VARS="POCKETNT_FILES=on" run 20 'C:\t\rights.exe'; VARS="POCKETNT_FILES=on" run 20 --system 'C:\t\rights.exe' m ;;
        # The list of who is refused a file goes on when the log is full, and ends at 1 MB for all processes. Both are said once.
        programs) has_rights || return
                run 30 'C:\t\programs.exe'; VARS="POCKETNT_FILES=log" run 30 'C:\t\programs.exe' log ;;
        loglimit) has_rights || return
                  VARS="POCKETNT_LOG_LIMIT=1" run 20 'C:\t\loglimit.exe' 2 100; limits
                  run 60 'C:\t\loglimit.exe' 4 4000; limits ;;
        outside) outside ;;
        sweep) sweep ;;
        devrace) run 60 --system 'C:\t\devrace.exe' ;;
        devices) export VARS="POCKETNT_WIFI=0"; run 60 --system 'C:\t\devices.exe'; echo '--- as the user'; run 20 'C:\t\devices.exe'; unset VARS ;;
        # Cameras without a camera: pictures; the user says no, each time; and nobody has said anything until the file does.
        camera) run 20 --system 'C:\t\camera.exe' used
                VARS="POCKETNT_CAMERA=pattern" run 60 'C:\t\camera.exe'
                echo '--- refused'; VARS="POCKETNT_CAMERA=refused" run 20 'C:\t\camera.exe' open
                echo '--- asked'; on_device "rm -f $DIR/input; touch $DIR/input"
                (sleep 3; on_device "echo 'Q 2' >> $DIR/input; sleep 1; echo 'Q 1' >> $DIR/input") &
                VARS="POCKETNT_CAMERA=ask POCKETNT_INPUT=$DIR/input" run 20 'C:\t\camera.exe' open
                wait ;;
        camera32) VARS="POCKETNT_CAMERA=pattern" run 30 'C:\t\camera32.exe' ;;
        consent) VARS="POCKETNT_CAMERA=pattern" run 30 'C:\t\consent.exe' ;;
        sound) sound ;;
        haptics) haptics ;;
        states) run 20 --system 'C:\t\states.exe'; run 20 --system 'C:\t\states.exe' after ;;
        token) run 30 'C:\t\token.exe'; run 30 --system 'C:\t\token.exe' raise ;;
        ends) run 60 'C:\t\ends.exe' 6 ;;
        # Processes that die in the middle of anything do not take the others along.
        dwm) dwm ;;
        # A second process's picture in that of dwm.exe; its limit in the driver's memory; and one that dies in the driver.
        m4 | quota | torn | chain) SERIAL="$SERIAL" DIR="$DIR" WINROOT="$WINROOT" VM="$VM" OUT="$OUT" "$HERE/gfx/test.sh" "$1" ;;
        killed) killed ;;
        # Direct3D by the phone's GPU and by WARP, in a 64-bit and a 32-bit program that share textures: neither with the GPU,
        # one of them, the other, both; and both once more with the 32-bit one as the maker.
        gpu) for d in System32 SysArm32; do
                 on_device "[ -f $DIR/$WINROOT/Windows/$d/pntd3d.dll ]" || { echo "skipped: no pntd3d.dll in $d (driver/umd/build.sh)"; return; }
             done
             for who in 0 gpu.exe gpu32.exe gpu.exe,gpu32.exe; do
                 echo "--- the GPU is for: $who"
                 VARS="POCKETNT_GPU=$who POCKETNT_GPU_LACKS=ok" run 40 'C:\t\gpu.exe' 'C:\t\gpu32.exe'
             done
             echo "--- made by the 32-bit one, on a GPU with as small texel buffers as a phone's"
             VARS="POCKETNT_GPU=gpu.exe,gpu32.exe POCKETNT_GPU_LACKS=ok POCKETNT_GPU_TEXELS=65536" run 40 'C:\t\gpu32.exe' 'C:\t\gpu.exe' ;;
        # 32-bit programs: the system's own, its exit code, and one kind of program starting the other.
        cmd32) run 20 'C:\Windows\SysArm32\cmd.exe' /c ver
               run 20 'C:\Windows\SysArm32\cmd.exe' /c 'exit 7'
               run 20 'C:\Windows\SysArm32\cmd.exe' /c 'echo %PROCESSOR_ARCHITECTURE% %PROCESSOR_ARCHITEW6432% & C:\Windows\Sysnative\cmd.exe /c set PROCESSOR_ARCH'
               run 20 'C:\Windows\System32\cmd.exe' /c 'C:\Windows\SysArm32\cmd.exe /c ver' ;;
        forward32) on_device "[ -f $DIR/$WINROOT/Windows/SysArm32/forwarders/kernel32.dll ]" ||
                       { echo "skipped: the drive has no SysArm32/forwarders (driver/forwarders/build.sh)"; return; }
                   run 60 'C:\t\forward32.exe' ;;
        # iphlpapi.dll starts the services of the network, and those look for the internet.
        socks | socks32) VARS="POCKETNT_OFFLINE=1" run 40 "C:\\t\\$1.exe" ;;
        # What the kernel leaves in registers and on the stacks of its callers; the kernel looks itself as well (src/callcheck.cpp).
        saved | saved32 | io32) VARS="POCKETNT_CHECKCALLS=1" run 100 "C:\\t\\$1.exe"
                 "$VM" log | grep -a '\[check\]' | grep -a 'wrote over' | sed -E 's/^<[0-9]+> ([0-9.]+ )?//' | LC_ALL=C sort -u | head -20 ;;
        # A translator's code goes again and again, and nobody notices: the smallest cache there can be.
        cache32) VARS="POCKETNT_WOWCACHE=5" run 60 'C:\t\cache32.exe'
                 "$VM" log | grep -aE 'translator [0-9]+: entered' | sed -E 's/.*emptied ([0-9]+) times/\1/' |
                     awk '{n += $1} END {print n " times emptied" > "/dev/stderr"; print (n > 20 ? "emptied often enough" : "HARDLY EVER EMPTIED: " n + 0)}' ;;
        # Each asks a 64-bit and a 32-bit server, both with a client that is killed and one that takes all it gets.
        views | views32) run 170 "C:\\t\\$1.exe" ;;
        tls | https32) https "$1" ;;
        https) https "$1" --system ;;
        app) app ;;
        apps) apps ;;
        # Too many processes, and that Android ends one of those that the app has put in front of the kernel for this.
        budget) VARS="POCKETNT_PROCESSES=8" run 60 'C:\t\budget.exe'
                "$VM" log | grep -a BUDGET | sed -E 's/^<[0-9]+> ([0-9.]+ )?//; s/ for [0-9]+ s/ for * s/'
                on_device "cd $DIR; rm -f k.log; sleep 60 & bird=\$!; (sleep 6; kill -KILL \$bird) &
                    POCKETNT_PROCESSES=8 POCKETNT_CANARY=\$bird,\$\$ timeout -s KILL 40 ./pocketnt --root $WINROOT --log k.log -v 'C:\\t\\budget.exe' canary; echo \"[exit \$?]\""
                "$VM" log | grep -a BUDGET | sed -E 's/^<[0-9]+> ([0-9.]+ )?//; s/ for [0-9]+ s/ for * s/'
                VARS="POCKETNT_PROCESSES=0 POCKETNT_SUSPENDED=2" run 60 'C:\t\budget.exe' keep
                "$VM" log | grep -aE 'BUDGET|SUSPENDED' | sed -E 's/^<[0-9]+> ([0-9.]+ )?//; s/ for [0-9]+ s/ for * s/'
                VARS="POCKETNT_PROCESSES=0 POCKETNT_MEMINFO=$DIR/$WINROOT/t/meminfo.txt" run 60 'C:\t\budget.exe' memory
                "$VM" log | grep -aE 'BUDGET|MEMORY' | sed -E 's/^<[0-9]+> ([0-9.]+ )?//; s/ for [0-9]+ s/ for * s/'
                on_device "rm -f $DIR/$WINROOT/t/meminfo.txt"
                for what in front wait; do
                    VARS="POCKETNT_PROCESSES=8" run 60 'C:\t\budget.exe' $what
                    "$VM" log | grep -a BUDGET | sed -E 's/^<[0-9]+> ([0-9.]+ )?//; s/ for [0-9]+ s/ for * s/'
                done ;;
        *) run 30 "C:\\t\\$1.exe" ;;
    esac
    # What the kernel says when something of it is wrong.
    "$VM" log | grep -E 'has waited 2 s|ends although|does not stop|session: out of|unexpected system call' | head -5
}

if adb -s "$SERIAL" shell "ls -l /proc/[0-9]*/exe 2> /dev/null" | grep -q "$DIR/pocketnt"; then
    echo "something runs in $DIR already" >&2
    exit 1
fi
"$HERE/build.sh" push > /dev/null 2>&1 || { "$HERE/build.sh"; exit 1; }
adb -s "$SERIAL" push "$HERE/killer.sh" "$DIR/" > /dev/null 2>&1
# This script does not push the kernel (vm.sh push does). Whoever thinks so tests another one than they believe.
BUILD="${BUILD:-$HERE/../../work/build/kernel}"
here=$(shasum -a 256 "$BUILD/pocketnt" 2> /dev/null | cut -c1-16) there=$(on_device "sha256sum $DIR/pocketnt" | cut -c1-16)
[ "$here" = "$there" ] || echo "note: the kernel in $DIR is $there, not the one of $BUILD (vm.sh push)"
adb -s "$SERIAL" shell "[ -f $journal ] && mv $journal $DIR/journal.kept"
begin=$SECONDS bad=0 skipped=0
for t in "${names[@]}"; do
    at=$SECONDS
    one "$t" 2> "$OUT/$t.notes" | plain > "$OUT/$t.txt"
    note="$(tr -d '\r' < "$OUT/$t.notes" | tr '\n' ';' | cut -c1-120)"
    if why="$(grep -m1 '^skipped: ' "$OUT/$t.txt")"; then
        skipped=$((skipped + 1))
        echo "skipped  $t ($((SECONDS - at)) s) ${why#skipped: }"
    elif [ $accept = 1 ]; then
        cp "$OUT/$t.txt" "$WANT/$t.txt"
        echo "written  $t ($((SECONDS - at)) s) $note"
    elif diff -u "$WANT/$t.txt" "$OUT/$t.txt" > "$OUT/$t.diff"; then
        echo "ok       $t ($((SECONDS - at)) s) $note"
    else
        bad=$((bad + 1))
        echo "FAILED   $t ($((SECONDS - at)) s) $note"
        sed -n '3,20p' "$OUT/$t.diff"
        "$VM" log > "$OUT/$t.log" 2> /dev/null && echo "the log of its last session: $OUT/$t.log"
    fi
done
adb -s "$SERIAL" shell "rm -f $journal; [ -f $DIR/journal.kept ] && mv $DIR/journal.kept $journal"
echo "$((SECONDS - begin)) s, $bad of ${#names[@]} failed$([ $skipped = 0 ] || echo ", $skipped skipped")"
[ $bad = 0 ]
