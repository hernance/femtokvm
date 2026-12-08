#!/bin/sh
# Verify the 0.6.0 rescue fix: confirm the SAS and send NOTHING else. If the
# firmware's auto-nudge works, "vostro login:" must appear with no extra Enter.
# (Contrast with test-rescue-probe.sh, which sends extra newlines and would mask
#  the fix.)
#
# Usage: test-rescue-verify.sh <session-code> [s3-ip]
set -eu

CODE=${1:?usage: test-rescue-verify.sh <session-code> [s3-ip]}
S3=${2:-192.0.2.117}
PORT=2414
ITER=20000
IDENTITY='femtokvm-rescue'
CIPHER='ECDHE-PSK-AES128-CBC-SHA256'
OUT=/tmp/rescue-verify.raw

echo "== fetch + decrypt PSK =="
psk_hex=$(curl -fsSL --connect-timeout 5 --max-time 20 "http://$S3/rescue.psk.enc" \
  | openssl base64 -d -A \
  | openssl enc -d -aes-256-cbc -pbkdf2 -iter "$ITER" -pass pass:"$CODE" 2>/dev/null \
  | tr -d '\r\n')
case "$psk_hex" in ''|*[!0-9a-f]*) echo "FAIL: bad PSK (wrong code or not armed)"; exit 1;; esac
[ "${#psk_hex}" -eq 64 ] || { echo "FAIL: PSK length ${#psk_hex}"; exit 1; }
echo "PSK OK"

echo
echo "== connect, confirm SAS (one CR), then send NOTHING; capture 18s =="
{
  sleep 3; printf '\r'   # confirm SAS only -- NO extra newline
  sleep 13
} | openssl s_client -quiet -ign_eof -tls1_2 -noservername \
      -cipher "$CIPHER" -psk_identity "$IDENTITY" -psk "$psk_hex" \
      -connect "$S3:$PORT" > "$OUT" 2>/tmp/rescue-verify.err &
P=$!
sleep 18
kill "$P" 2>/dev/null || true
wait "$P" 2>/dev/null || true

echo
echo "== RAW server output =="
cat -v "$OUT" || true
echo
echo "== verdict =="
grep -q "Session confirmed" "$OUT" && echo "  [x] SAS confirmed" || echo "  [ ] SAS NOT confirmed"
if grep -qi "login:" "$OUT"; then
  echo "  [x] LOGIN PROMPT appeared from the firmware auto-nudge -- FIX CONFIRMED"
else
  echo "  [ ] login prompt MISSING -- fix did NOT work"
fi
