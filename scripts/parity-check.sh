#!/usr/bin/env bash
# Read-only parity check: compares live S8 (zerone@ztos) files against repo copies.
set -euo pipefail

HOST="${S8_HOST:-zerone@ztos}"
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

PAIRS=(
  "device-layer/vendor/ztos/manifest.toml|/vendor/ztos/manifest.toml"
  "device-scripts/ztos-bt-set-addr|/usr/local/sbin/ztos-bt-set-addr"
  "device-scripts/ztos-bt-addr.service|/etc/systemd/system/ztos-bt-addr.service"
  "device-scripts/systemd-networkd-wait-online-10-any.conf|/etc/systemd/system/systemd-networkd-wait-online.service.d/10-any.conf"
  "device-scripts/ztos-hw-apply|/usr/local/bin/ztos-hw-apply"
  "device-scripts/ztos-soundd|/usr/local/bin/ztos-soundd"
  "device-scripts/ztos-music|/usr/local/bin/ztos-music"
  "device-scripts/ztos-memory-policy|/usr/local/sbin/ztos-memory-policy"
  "device-scripts/ztos-memory-policy.service|/etc/systemd/system/ztos-memory-policy.service"
  "device-scripts/ztos-memory-policy.timer|/etc/systemd/system/ztos-memory-policy.timer"
  "device-scripts/ztos-usb-mode|/usr/local/bin/ztos-usb-mode"
  "device-scripts/ztos-usb-prompt|/usr/local/bin/ztos-usb-prompt"
  "device-scripts/ztos-usb-watch|/usr/local/bin/ztos-usb-watch"
  "device-scripts/ztos-usb-watch.service|/etc/systemd/user/ztos-usb-watch.service"
  "device-scripts/10-default-charge.conf|/etc/systemd/system/zboot-usb-gadget.service.d/10-default-charge.conf"
  "device-scripts/ztos-zygote.service|/etc/systemd/user/ztos-zygote.service"
  "blobs/bcm4361B0_semco.hcd|/usr/lib/firmware/brcm/BCM4347B0.hcd"
  "blobs/bcm4361B0_semco.hcd|/usr/lib/firmware/brcm/BCM.hcd"
)

REMOTE_PATHS=$(printf "%s\n" "${PAIRS[@]}" | cut -d'|' -f2)
REMOTE_SHAS=$(ssh -o BatchMode=yes -o ConnectTimeout=8 "$HOST" "python3 - << 'PY'
import hashlib, os, sys
paths = '''$REMOTE_PATHS'''.splitlines()
for p in paths:
    if os.path.isfile(p):
        print(p + '|' + hashlib.sha256(open(p, 'rb').read()).hexdigest()[:16])
    else:
        print(p + '|MISSING')
PY")

echo "| Repo Path | Live S8 Path | Repo SHA | Live SHA | Status |"
echo "|---|---|---|---|---|"
MISMATCH=0
for entry in "${PAIRS[@]}"; do
  rel="${entry%%|*}"
  rem="${entry##*|}"
  local_file="$ROOT/$rel"
  if [ -f "$local_file" ]; then
    lsha=$(sha256sum "$local_file" | cut -c1-16)
  else
    lsha="MISSING"
  fi
  rsha=$(printf "%s\n" "$REMOTE_SHAS" | awk -F'|' -v p="$rem" '$1==p{print $2; exit}')
  if [ "$lsha" = "$rsha" ] && [ "$lsha" != "MISSING" ]; then
    st="MATCH"
  else
    st="DIFF"
    MISMATCH=$((MISMATCH + 1))
  fi
  printf "| \`%s\` | \`%s\` | \`%s\` | \`%s\` | **%s** |\n" "$rel" "$rem" "$lsha" "$rsha" "$st"
done
echo ""
echo "Parity summary: mismatches=$MISMATCH total=${#PAIRS[@]}"
exit 0
