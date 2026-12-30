#!/usr/bin/env bash
# build.sh OUT.dll: pntmic.dll, our audio endpoint plugin for recording (main.cpp). As driver/umd/build.sh: with zig's headers for
# Windows and LLVM's linker, import libraries from the DLLs of the image (ROOT), and the same file from the same sources.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"; W="${W:-$(cd "$HERE/../../.." && pwd)}"; ROOT="${ROOT:-$W/work/rootfs/core/c}"
LLVM="${LLVM:-/opt/homebrew/opt/llvm@22/bin}" LLD="${LLD:-/opt/homebrew/opt/lld@22/bin}"
O="$(mktemp -d)"; trap 'rm -rf "$O"' EXIT
libs=(); objects=()
for d in kernelbase ntdll combase; do
    python3 -I "$HERE/../../tools/pe.py" "$ROOT/Windows/System32/$d.dll" > "$O/$d.def"
    "$LLVM/llvm-dlltool" -m arm64 -d "$O/$d.def" -l "$O/$d.lib"; libs+=("$O/$d.lib")
done
for f in microphone/main umd/runtime; do
    zig c++ -target aarch64-windows-gnu -O2 -fno-exceptions -fno-rtti -fno-threadsafe-statics -fno-stack-protector -Wall -Wno-unknown-pragmas -c -o "$O/${f##*/}.obj" "$HERE/../$f.cpp"
    objects+=("$O/${f##*/}.obj")
done
"$LLD/lld-link" /nologo /machine:arm64 /dll /entry:DllMain /nodefaultlib /opt:ref /Brepro /export:DllGetClassObject,PRIVATE /export:DllCanUnloadNow,PRIVATE "/out:$1" "${objects[@]}" "${libs[@]}"
rm -f "${1%.dll}.lib"
