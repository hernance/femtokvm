#!/bin/sh
# Diagnostic probe for the LAN rescue path. Non-interactive: replicates the
# install.sh client, confirms the SAS, then nudges the getty with newlines and
# captures the RAW server byte stream so we can see exactly where it stops.
#
# Usage: test-rescue-probe.sh <session-code> [s3-ip]
set -eu

CODE=${1:?usage: test-rescue-probe.sh <session-code> [s3-ip]}
S3=${2:-192.0.2.117}
PORT=2414
ITER=20000
IDENTITY='femtokvm-rescue'
CIPHER='ECDHE-PSK-AES128-CBC-SHA256'
OUT=/tmp/rescue-probe.raw

echo "== 1. fetch + decrypt PSK (exactly like install.sh) =="
psk_hex=$(curl -fsSL --connect-timeout 5 --max-time 20 "http://$S3/rescue.psk.enc" \
  | openssl base64 -d -A \
  | openssl enc -d -aes-256-cbc -pbkdf2 -iter "$ITER" -pass pass:"$CODE" 2>/dev/null \
  | tr -d '\r\n')
case "$psk_hex" in
  ''|*[!0-9a-f]*) echo "FAIL: PSK decrypt produced garbage -> wrong code or S3 not armed"; exit 1 ;;
esac
[ "${#psk_hex}" -eq 64 ] || { echo "FAIL: PSK length ${#psk_hex} != 64"; exit 1; }
echo "PSK OK (64 hex chars)"

echo
echo "== 2. connect + confirm SAS + nudge getty, capture raw stream (25s) =="
# Timed stdin: wait for handshake+banner, send CR to confirm SAS, then send a
# couple of newlines to try to wake agetty's login prompt.
{
  sleep 3;  printf '\r'      # confirm the SAS ("press Enter")
  sleep 4;  printf '\n'      # nudge #1 -> should make agetty reprint "login:"
  sleep 4;  printf '\n'      # nudge #2
  sleep 8
} | openssl s_client -quiet -ign_eof -tls1_2 -noservername \
      -cipher "$CIPHER" -psk_identity "$IDENTITY" -psk "$psk_hex" \
      -connect "$S3:$PORT" > "$OUT" 2>/tmp/rescue-probe.err &
OSSL_PID=$!
sleep 25
kill "$OSSL_PID" 2>/dev/null || true
wait "$OSSL_PID" 2>/dev/null || true

echo
echo "== 3. RAW server output (cat -v) =="
cat -v "$OUT" || true
echo
echo "== 4. hexdump (first 800 bytes) =="
od -c "$OUT" | head -50
echo
echo "== 5. openssl stderr =="
cat /tmp/rescue-probe.err || true
echo
echo "== verdict markers =="
grep -q "FemtoKVM rescue" "$OUT" && echo "  [x] banner received"      || echo "  [ ] banner MISSING"
grep -q "Session confirmed" "$OUT" && echo "  [x] SAS confirmed"      || echo "  [ ] SAS NOT confirmed"
grep -qi "login:" "$OUT"      && echo "  [x] LOGIN PROMPT received"   || echo "  [ ] login prompt MISSING"
