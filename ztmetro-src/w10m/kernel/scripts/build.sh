#!/usr/bin/env bash
# Builds the kernel and its Android programs for arm64 with the NDK, into work/build/kernel.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
NDK="${ANDROID_NDK_HOME:-$HOME/Library/Android/sdk/ndk/28.2.13676358}"
[[ -d "$NDK" ]] || { echo "Set ANDROID_NDK_HOME" >&2; exit 1; }
OUT="${OUT:-$ROOT/../work/build/kernel}"
# Ninja goes by dates. A file that was copied here with an older one looks unchanged, and objects that do not agree about a
# structure are linked together. So what differs from the last build here gets today's date; without a list everything is built.
mkdir -p "$OUT"
(cd "$ROOT" && find . -path ./tests -prune -o -type f -exec cksum {} +) | sort -k3 > "$OUT/sources.now"
first=()
if [[ -f "$OUT/sources.built" ]]; then
  comm -13 <(sort "$OUT/sources.built") <(sort "$OUT/sources.now") | cut -d' ' -f3- | (cd "$ROOT" && while IFS= read -r f; do touch "$f"; done)
elif [[ -f "$OUT/build.ninja" ]]; then
  first=(--clean-first)
fi
cmake -S "$ROOT" -B "$OUT" -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-31 \
  -DCMAKE_BUILD_TYPE="${BUILD_TYPE:-Release}" >/dev/null
cmake --build "$OUT" -j "${JOBS:-4}" ${first[@]+"${first[@]}"} "$@"
mv "$OUT/sources.now" "$OUT/sources.built"
echo "[kernel] $OUT/pocketnt"
