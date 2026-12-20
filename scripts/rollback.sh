#!/usr/bin/env bash
# Rolls back the S8 (zerone@ztos) to the newest /var/backups/ztos-release/*/restore.sh,
# restarts ztmetro only (via greetd), and verifies SSH + ztmetro.ctl.
set -euo pipefail

HOST="${S8_HOST:-zerone@ztos}"

echo "=== Locating newest release backup on $HOST ==="
RESTORE=$(ssh -o BatchMode=yes -o ConnectTimeout=8 "$HOST" \
  "ls -1 /var/backups/ztos-release/*/restore.sh 2>/dev/null | sort | tail -n 1")
if [ -z "$RESTORE" ]; then
  echo "ERROR: no restore.sh found under /var/backups/ztos-release/" >&2
  exit 1
fi
echo "Running: sudo $RESTORE"
ssh -o BatchMode=yes -o ConnectTimeout=10 "$HOST" "sudo '$RESTORE'"
sleep 4

echo "=== Verifying fresh SSH and ztmetro.ctl ==="
ssh -o BatchMode=yes -o ConnectTimeout=10 "$HOST" "set -euo pipefail
pgrep -af '/usr/local/bin/ztmetro'
timeout 3 sh -c 'printf \"state\n\" > /run/user/1001/ztmetro.ctl'
systemctl is-active greetd
systemctl --failed --no-pager
echo 'ROLLBACK OK'
"
