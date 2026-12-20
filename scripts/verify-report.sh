#!/usr/bin/env bash
# Summarizes a verify-results-<date>.md file into a compact markdown table.
set -euo pipefail

FILE="${1:?usage: scripts/verify-report.sh <docs/verify-results-YYYYMMDD.md>}"
python3 - "$FILE" << 'PY'
import re, sys

path = sys.argv[1]
rows = []
for line in open(path, encoding="utf-8"):
    m = re.match(r"\|\s*(.*?)\s*\|\s*\*\*(PASS|FAIL|SKIP)\*\*\s*\|\s*(.*?)\s*\|", line)
    if m and m.group(1) != "Item":
        rows.append(m.groups())

counts = {"PASS": 0, "FAIL": 0, "SKIP": 0}
for _, res, _ in rows:
    counts[res] += 1

print(f"## Verification Summary (`{path}`)")
print()
print("| Total | PASS | FAIL | SKIP |")
print("|---:|---:|---:|---:|")
print(f"| {len(rows)} | {counts['PASS']} | {counts['FAIL']} | {counts['SKIP']} |")

issues = [r for r in rows if r[1] != "PASS" or r[2]]
if issues:
    print()
    print("| Item | Result | Notes |")
    print("|---|---|---|")
    for item, res, note in issues:
        print(f"| {item} | **{res}** | {note} |")
PY
