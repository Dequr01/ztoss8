#!/usr/bin/env bash
# Runs the kernel in the test VM.
#   vm.sh root                                 replaces drive C: with work/rootfs/core/c (2 GB, about a minute)
#   vm.sh push                                 the programs that build.sh made
#   vm.sh run [kernel options] PROGRAM [ARGS]  the log is k.log in the directory on the device
#   vm.sh boot [SERVICE...]                    starts the phone: wininit, services.exe, lsass and what they start; then
#                                              the services named. Prints every service with its state once it has
#                                              settled, and how many Linux processes there were. The screen is that of
#                                              the phone unless VARS says another POCKETNT_SCREEN_SIZE.
#   vm.sh log                                  shows it
# SECONDS_MAX limits a run, VARS="NAME=VALUE ..." is its environment, WINROOT names the directory of drive C:.
# BUILD is where the programs are, DIR the directory on the device: whoever works beside others has their own.
set -euo pipefail
export PATH="$HOME/Library/Android/sdk/platform-tools:$PATH"
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
SERIAL="${SERIAL:-127.0.0.1:6520}" DIR="${DIR:-/data/local/tmp/kernel}" WINROOT="${WINROOT:-core}"
BUILD="${BUILD:-$ROOT/work/build/kernel}"
quote() { local a; for a in "$@"; do printf " '%s'" "${a//\'/\'\\\'\'}"; done; }
case "$1" in
  root)
    # A drive on a full disk is one with odd errors, for others in the VM too. What is there now makes room.
    room=$(adb -s "$SERIAL" shell "old=\$(du -sk $DIR/$WINROOT 2>/dev/null | cut -f1); set -- \$(df -k /data | tail -1); echo \$((\$4 + \${old:-0}))")
    [ "$room" -ge $((3 * 1024 * 1024)) ] || { echo "vm.sh root: the device has only $((room / 1024)) MB free, a drive needs 3 GB" >&2; exit 1; }
    adb -s "$SERIAL" shell "rm -rf $DIR/$WINROOT && mkdir -p $DIR/$WINROOT"
    cd "$ROOT/work/rootfs/core/c"
    COPYFILE_DISABLE=1 tar -cf - --no-xattrs . | adb -s "$SERIAL" exec-in "tar -xf - -C $DIR/$WINROOT"
    adb -s "$SERIAL" shell "mkdir -p $DIR/$WINROOT/t"
    # Who may be a protected process, and the rights of files.
    adb -s "$SERIAL" push "$ROOT/work/rootfs/core/signed.tsv" "$DIR/" | tail -1
    [ ! -f "$ROOT/work/rootfs/core/security.bin" ] || adb -s "$SERIAL" push "$ROOT/work/rootfs/core/security.bin" "$DIR/" | tail -1 ;;
  push)
    adb -s "$SERIAL" push "$BUILD"/{pocketnt,pntgpu} "$DIR"/ | tail -1 ;;
  run)
    shift
    adb -s "$SERIAL" shell "cd $DIR && rm -f k.log; ${VARS:-} timeout -s KILL ${SECONDS_MAX:-30} ./pocketnt --root $WINROOT --log k.log$(quote "$@"); echo \"[exit \$?]\"" ;;
  boot)
    shift
    # Android allows an app 32 processes beside its own; the count is of all that are ours, taken twice a second.
    # svctable only watches: with "--session NAME --boot" the same starts without any program.
    # The counter ends by itself when its file is gone: the device's shell does not get over a job that a signal ended.
    adb -s "$SERIAL" shell "cd $DIR && rm -f k.log; touch counting
      (most=0; while [ -f counting ]; do n=\$(ls -l /proc/[0-9]*/exe 2>/dev/null | grep -c '$DIR/pocketnt'); [ \$n -gt \$most ] && most=\$n; sleep 0.5; done
       echo \"Linux processes: \$most at most\") &
      POCKETNT_SCREEN_SIZE=1440x2560 ${VARS:-} timeout -s KILL ${SECONDS_MAX:-90} ./pocketnt --root $WINROOT --log k.log -v --system --boot 'C:\\Windows\\System32\\cmd.exe' /c 'C:\\t\\boot.cmd'$(quote "$@"); r=\$?
      rm -f counting; wait; echo \"[exit \$r]\"" ;;
  log)
    adb -s "$SERIAL" shell "cat $DIR/k.log" ;;
esac
