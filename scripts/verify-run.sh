#!/usr/bin/env bash
# Interactive human verification runner (no sudo required).
# Shows one checklist item at a time from docs/HUMAN-VERIFY.md, reads p/f/n + note,
# and saves results to docs/verify-results-<date>.md.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SRC="${1:-$ROOT/docs/HUMAN-VERIFY.md}"
HOST="${S8_HOST:-zerone@ztos}"
OUT="$ROOT/docs/verify-results-$(date +%Y%m%d).md"

{
  echo "# Human Verification Results ($(date -Is))"
  echo
  echo "Target: \`$HOST\`"
  echo
  echo "| Item | Result | Notes |"
  echo "|---|---|---|"
} > "$OUT"

section=""
while IFS= read -r line; do
  if [[ "$line" =~ ^##\ (.+)$ ]]; then
    section="${BASH_REMATCH[1]}"
    echo
    echo "=== $section ==="
    continue
  fi
  if [[ "$line" =~ ^-\ \[\ \]\ \*\*([^*]+)\*\*\ \|\ ([^|]+)\|\ ([^|]+)\| ]]; then
    name="${BASH_REMATCH[1]}"
    action="${BASH_REMATCH[2]}"
    expected="${BASH_REMATCH[3]}"
    echo
    echo "[$section] $name"
    echo "  Action:   $action"
    echo "  Expected: $expected"
    read -r -p "  Result (p=pass, f=fail, n=skip/note, q=quit): " ans </dev/tty
    case "$ans" in
      p|P) res="PASS" ;;
      f|F) res="FAIL" ;;
      q|Q) echo "Stopped early. Partial results saved to $OUT"; break ;;
      *)   res="SKIP" ;;
    esac
    read -r -p "  Notes (optional): " note </dev/tty
    note="${note//|//}"
    printf "| %s | **%s** | %s |\n" "$name" "$res" "$note" >> "$OUT"
  fi
done < "$SRC"

echo
echo "Saved results to: $OUT"
"$ROOT/scripts/verify-report.sh" "$OUT"
