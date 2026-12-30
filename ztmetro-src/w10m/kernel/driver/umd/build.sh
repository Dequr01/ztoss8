#!/usr/bin/env bash
# build.sh OUT.dll [arm]: pntd3d.dll, our Direct3D 11 driver for Windows programs, for ARM64 or for ARM32 programs. With zig's
# headers for Windows and LLVM's linker; the import libraries are made from the DLLs of the image (ROOT).
# The same sources give the same file: /Brepro puts a checksum where the time would be.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"; W="${W:-$(cd "$HERE/../../.." && pwd)}"; ROOT="${ROOT:-$W/work/rootfs/core/c}"
LLVM="${LLVM:-/opt/homebrew/opt/llvm@22/bin}" LLD="${LLD:-/opt/homebrew/opt/lld@22/bin}"
O="$(mktemp -d)"; trap 'rm -rf "$O"' EXIT
target=aarch64-windows-gnu machine=arm64 system=System32 files=(client main runtime)
[[ "${2:-}" != arm ]] || target=thumb-windows-gnu machine=arm system=SysArm32 files=(client main runtime arm)
libs=(); objects=()
for d in kernelbase ntdll; do
    python3 -I "$W/kernel/tools/pe.py" "$ROOT/Windows/$system/$d.dll" > "$O/$d.def"
    "$LLVM/llvm-dlltool" -m $machine -d "$O/$d.def" -l "$O/$d.lib"; libs+=("$O/$d.lib")
done
for f in "${files[@]}"; do
    zig c++ -target $target -std=c++20 -O2 -fno-exceptions -fno-rtti -fno-threadsafe-statics -fno-stack-protector -Wall -Wno-unknown-pragmas -c -o "$O/$f.obj" "$HERE/$f.cpp"
    objects+=("$O/$f.obj")
done
"$LLD/lld-link" /nologo /machine:$machine /dll /entry:DllMain /nodefaultlib /opt:ref /Brepro "/out:$1" "${objects[@]}" "${libs[@]}"
rm -f "${1%.dll}.lib"
