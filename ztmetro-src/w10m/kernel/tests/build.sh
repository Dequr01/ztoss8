#!/usr/bin/env bash
# Builds the guest tests (tests/src/*.c) for ARM64 Windows with clang and lld from LLVM: no Windows SDK. The
# import libraries are made from the export tables of the DLLs in ROOT. A source names what it needs in a
# line "// link: dll dll...", and "// subsystem: windows" if it is no console program. The graphics tests (tests/gfx) are built the same way; one with a .def beside it is a DLL.
# Output: work/build/tests/<name of DIR>/, so that runs for different directories on the device do not meet.
# "build.sh push" also copies them to the VM: programs to C:\t, DLLs to C:\Windows\System32.
set -euo pipefail
export PATH="$HOME/Library/Android/sdk/platform-tools:$PATH"
HERE="$(cd "$(dirname "$0")" && pwd)"
W="$(cd "$HERE/../.." && pwd)"
ROOT="${ROOT:-$W/work/rootfs/core/c}" LLVM="${LLVM:-/opt/homebrew/opt/llvm@22/bin}" LLD="${LLD:-/opt/homebrew/opt/lld@22/bin}"
DIR="${DIR:-/data/local/tmp/kernel}" WINROOT="${WINROOT:-core}" ADB="adb -s ${SERIAL:-127.0.0.1:6520}"
OUT="$W/work/build/tests/$(basename "$DIR")"
mkdir -p "$OUT/lib"
for src in "$HERE"/src/*.c "$HERE"/gfx/*.c; do
    name="$(basename "$src" .c)" libs=()
    for dll in $(sed -n 's|^// link: ||p' "$src"); do
        def="$OUT/lib/${dll#*/}.def" lib="$OUT/lib/${dll#*/}.lib"
        if [ ! -f "$lib" ]; then
            python3 "$HERE/../tools/pe.py" "$ROOT/Windows/System32/$dll" > "$def"
            "$LLVM/llvm-dlltool" -m arm64 -d "$def" -l "$lib"
        fi
        libs+=("$lib")
    done
    "$LLVM/clang" --target=aarch64-pc-windows-msvc -O1 -ffreestanding -fshort-wchar -fms-extensions -Wall -Wno-unused-function -c "$src" -o "$OUT/$name.obj"
    subsystem="$(sed -n 's|^// subsystem: ||p' "$src")"
    def="${src%.c}.def" kind=(/subsystem:${subsystem:-console} "/out:$OUT/$name.exe")
    [ -f "$def" ] && kind=(/dll "/def:$def" "/out:$OUT/$name.dll")
    "$LLD/lld-link" /nologo /machine:arm64 /entry:start /nodefaultlib "${kind[@]}" "$OUT/$name.obj" "${libs[@]}"
done
# 32-bit programs (tests/arm32), with the DLLs of SysArm32
mkdir -p "$OUT/lib32"
for src in "$HERE"/arm32/*.c; do
    name="$(basename "$src" .c)" libs=()
    for dll in $(sed -n 's|^// link: ||p' "$src"); do
        def="$OUT/lib32/${dll#*/}.def" lib="$OUT/lib32/${dll#*/}.lib" from=SysArm32
        case "$dll" in forwarders/*) from=System32 ;; esac  # the names are those of the 64-bit ones
        if [ ! -f "$lib" ]; then
            python3 "$HERE/../tools/pe.py" "$ROOT/Windows/$from/$dll" > "$def"
            "$LLVM/llvm-dlltool" -m arm -d "$def" -l "$lib"
        fi
        libs+=("$lib")
    done
    cpu="$(sed -n 's|^// cpu: ||p' "$src")"
    "$LLVM/clang" --target=thumbv7-pc-windows-msvc -mcpu="${cpu:-cortex-a15}" -O1 -ffreestanding -fshort-wchar -fms-extensions -Wall -Wno-unused-function -c "$src" -o "$OUT/$name.obj"
    "$LLD/lld-link" /nologo /machine:arm /entry:start /nodefaultlib /subsystem:console "/out:$OUT/$name.exe" "$OUT/$name.obj" "${libs[@]}"
done
if [ "${1:-}" = push ]; then
    C="$DIR/$WINROOT"
    $ADB shell "mkdir -p $C/t"
    $ADB push "$OUT"/*.exe "$HERE"/*.cmd "$C/t/" > /dev/null
    $ADB push "$OUT"/*.dll "$C/Windows/System32/" > /dev/null
fi
