#!/usr/bin/env bash
# build.sh OUT.dll: pntwifi.dll, the service that keeps Windows' Wi-Fi in the network that Android uses. The import
# libraries are made from the DLLs of the image (ROOT). The same sources give the same file (/Brepro).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"; W="${W:-$(cd "$HERE/../../.." && pwd)}"; ROOT="${ROOT:-$W/work/rootfs/core/c}"
LLVM="${LLVM:-/opt/homebrew/opt/llvm@22/bin}" LLD="${LLD:-/opt/homebrew/opt/lld@22/bin}"
O="$(mktemp -d)"; trap 'rm -rf "$O"' EXIT
libs=()
for d in kernelbase sechost wlanapi; do
    python3 -I "$W/kernel/tools/pe.py" "$ROOT/Windows/System32/$d.dll" > "$O/$d.def"
    "$LLVM/llvm-dlltool" -m arm64 -d "$O/$d.def" -l "$O/$d.lib"; libs+=("$O/$d.lib")
done
"$LLVM/clang" --target=aarch64-pc-windows-msvc -O2 -ffreestanding -fno-builtin -fshort-wchar -fms-extensions -Wall -c -o "$O/main.obj" "$HERE/main.c"
"$LLD/lld-link" /nologo /machine:arm64 /dll /entry:DllMain /nodefaultlib /opt:ref /Brepro "/out:$1" "$O/main.obj" "${libs[@]}"
rm -f "${1%.dll}.lib"
