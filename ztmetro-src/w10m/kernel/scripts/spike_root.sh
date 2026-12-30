#!/usr/bin/env bash
# A minimal C: drive for work on the kernel: the core packages' files as they are, without hives.
# The complete root comes from the rootfs builder; this one needs nothing but work/cabs.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
CABS="$ROOT/work/cabs" OUT="${1:-$ROOT/work/kernel-root}"
rm -rf "$OUT" && mkdir -p "$OUT/Windows/System32/config"
for package in microsoft.mobilecore.prod.mainos Microsoft.MainOS.Production Microsoft.MS_SELFHOST.MSN.MainOS; do
  for component in "$CABS/$package"/*/; do
    for dir in "$component"*/; do
      name="$(basename "$dir")"
      [[ "$name" == [Ww]indows ]] && name=Windows
      mkdir -p "$OUT/$name"
      cp -cR "$dir" "$OUT/$name/"  # -c: APFS clones
    done
  done
done
rm -rf "$OUT/Windows/SysArm32" "$OUT/Windows/SysWOW64" "$OUT/Windows/servicing"
du -sh "$OUT"
