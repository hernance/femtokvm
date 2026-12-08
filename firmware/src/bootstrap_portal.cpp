#include "bootstrap_portal.h"
#include "feature_config.h"
#include "rescue_config.h"

#if FEMTOK_CAP_LAN_RESCUE

#include <WiFi.h>
#include <WebServer.h>
#include <mbedtls/base64.h>
#include <mbedtls/aes.h>
#include <mbedtls/md.h>
#include <mbedtls/pkcs5.h>
#include <cstring>

namespace {
constexpr size_t SALT_BYTES = 8;
constexpr size_t KEY_BYTES = 32;
constexpr size_t AES_IV_BYTES = 16;
constexpr size_t DERIVED_BYTES = KEY_BYTES + AES_IV_BYTES;
constexpr size_t PSK_HEX_BYTES = 64;
constexpr size_t PLAINTEXT_BYTES = PSK_HEX_BYTES;
constexpr size_t PADDED_BYTES = 80;  // 64-byte hex PSK + PKCS7 to the next AES block
constexpr size_t BLOB_BYTES = 16 + PADDED_BYTES;  // Salted__ + salt + ciphertext
constexpr size_t BLOB_B64_BYTES = 256;

WebServer g_server(80);
bool g_active = false;
uint8_t g_blob[BLOB_BYTES] = {0};
size_t g_blob_len = 0;
char g_blob_b64[BLOB_B64_BYTES] = {0};
size_t g_blob_b64_len = 0;
char g_sas[15] = {0};
char g_psk_hex[PSK_HEX_BYTES + 1] = {0};

void hex_encode(const uint8_t* data, size_t len, char* out, size_t out_len) {
    static constexpr char HEX_DIGITS[] = "0123456789abcdef";
    if (out_len < len * 2 + 1) return;
    for (size_t i = 0; i < len; ++i) {
        out[i * 2] = HEX_DIGITS[(data[i] >> 4) & 0x0f];
        out[i * 2 + 1] = HEX_DIGITS[data[i] & 0x0f];
    }
    out[len * 2] = '\0';
}

bool build_blob(const uint8_t* psk, size_t psk_len, const char* sas) {
    if (!psk || psk_len == 0 || !sas || !*sas) return false;
    if (psk_len * 2 != PSK_HEX_BYTES) return false;

    hex_encode(psk, psk_len, g_psk_hex, sizeof(g_psk_hex));

    uint8_t salt[SALT_BYTES];
    esp_fill_random(salt, sizeof(salt));

    uint8_t derived[DERIVED_BYTES];
    // mbedtls 3.x: pbkdf2_hmac(md_ctx,...) was superseded by pbkdf2_hmac_ext(md_type,...);
    // the ESP32-S3 Arduino libs ship the new API only.
    if (mbedtls_pkcs5_pbkdf2_hmac_ext(
            MBEDTLS_MD_SHA256,
            reinterpret_cast<const unsigned char*>(sas),
            strlen(sas),
            salt,
            sizeof(salt),
            rescue_config::PBKDF2_ITERATIONS,
            sizeof(derived),
            derived) != 0) {
        return false;
    }

    uint8_t plain[PADDED_BYTES] = {0};
    memcpy(plain, g_psk_hex, PLAINTEXT_BYTES);
    const uint8_t pad = static_cast<uint8_t>(PADDED_BYTES - PLAINTEXT_BYTES);
    memset(plain + PLAINTEXT_BYTES, pad, pad);

    uint8_t iv[AES_IV_BYTES];
    memcpy(iv, derived + KEY_BYTES, sizeof(iv));

    mbedtls_aes_context aes;
    mbedtls_aes_init(&aes);
    if (mbedtls_aes_setkey_enc(&aes, derived, KEY_BYTES * 8) != 0) {
        mbedtls_aes_free(&aes);
        return false;
    }

    memcpy(g_blob, "Salted__", 8);
    memcpy(g_blob + 8, salt, sizeof(salt));
    if (mbedtls_aes_crypt_cbc(&aes, MBEDTLS_AES_ENCRYPT, sizeof(plain), iv, plain,
                              g_blob + 16) != 0) {
        mbedtls_aes_free(&aes);
        return false;
    }
    mbedtls_aes_free(&aes);
    g_blob_len = sizeof(g_blob);
    size_t out_len = 0;
    if (mbedtls_base64_encode(reinterpret_cast<unsigned char*>(g_blob_b64),
                              sizeof(g_blob_b64) - 1, &out_len,
                              g_blob, g_blob_len) != 0) {
        return false;
    }
    g_blob_b64[out_len] = '\0';
    g_blob_b64_len = out_len;
    return true;
}

String install_script() {
    const String host = WiFi.localIP().toString();
    String script;
    script.reserve(2000);
    script += "#!/bin/sh\n";
    script += "set -eu\n";
    script += "BASE_URL='http://";
    script += host;
    script += "'\n";
    script += "TLS_HOST='";
    script += host;
    script += "'\n";
    script += "TLS_PORT='";
    script += String(rescue_config::PORT);
    script += "'\n";
    script += "IDENTITY='femtokvm-rescue'\n";
    script += "CIPHER='ECDHE-PSK-AES128-CBC-SHA256'\n";
    script += "printf 'Session code shown on the S3 (lowercase, e.g. abcd-2345-wxyz): ' >&2\n";
    script += "IFS= read -r code </dev/tty\n";
    script += "case \"$code\" in\n";
    script += "  [a-hj-np-z2-9][a-hj-np-z2-9][a-hj-np-z2-9][a-hj-np-z2-9]-[a-hj-np-z2-9][a-hj-np-z2-9][a-hj-np-z2-9][a-hj-np-z2-9]-[a-hj-np-z2-9][a-hj-np-z2-9][a-hj-np-z2-9][a-hj-np-z2-9]) ;;\n";
    script += "  *) echo 'wrong session code format (lowercase, e.g. abcd-2345-wxyz)' >&2; exit 1 ;;\n";
    script += "esac\n";
    script += "tmp_psk=$(mktemp)\n";
    script += "trap 'rm -f \"$tmp_psk\"' EXIT\n";
    script += "if ! curl -fsSL --connect-timeout 5 --max-time 20 \"$BASE_URL/rescue.psk.enc\" ";
    script += "| openssl base64 -d -A ";
    script += "| openssl enc -d -aes-256-cbc -pbkdf2 -iter ";
    script += String(rescue_config::PBKDF2_ITERATIONS);
    script += " -pass pass:\"$code\" 2>/dev/null > \"$tmp_psk\"; then\n";
    script += "  echo 'wrong session code (it is lowercase, e.g. abcd-2345-wxyz) -- re-run and retry' >&2; exit 1\n";
    script += "fi\n";
    script += "psk_hex=$(tr -d '\\r\\n' < \"$tmp_psk\")\n";
    script += "case \"$psk_hex\" in\n";
    script += "  ''|*[!0-9a-f]*) echo 'wrong session code (decryption produced garbage) -- retry' >&2; exit 1 ;;\n";
    script += "esac\n";
    script += "[ \"${#psk_hex}\" -eq 64 ] || { echo 'wrong session code (bad PSK length) -- retry' >&2; exit 1; }\n";
    script += "printf 'Connecting to the rescue console: it will show the same session code -- compare it with the arm console, then press Enter (the console prompts, not this script).\\n' >&2\n";
    script += "printf '(No prompt appears? The S3 rescue state is stuck: power-cycle the S3 and re-arm.)\\n' >&2\n";
    // Do not redirect the shell's stdin: with `curl | sh`, fd 0 is still the
    // script source. Redirecting it to /dev/tty makes sh parse operator input
    // as the remaining script. Only terminal-facing commands may use the tty.
    script += "saved=$(stty -g </dev/tty)\n";
    script += "cleanup() { stty \"$saved\" </dev/tty 2>/dev/null || true; rm -f \"$tmp_psk\"; }\n";
    script += "trap cleanup EXIT\n";
    script += "trap 'exit 129' HUP\n";
    script += "trap 'exit 130' INT\n";
    script += "trap 'exit 143' TERM\n";
    // Use transparent terminal passthrough, as the standalone rescue client does.
    script += "stty raw -echo opost onlcr </dev/tty 2>/dev/null || true\n";
    script += "openssl s_client -quiet -ign_eof -tls1_2 -noservername -cipher \"$CIPHER\" "
              "-psk_identity \"$IDENTITY\" -psk \"$psk_hex\" "
              "-connect \"$TLS_HOST:$TLS_PORT\" </dev/tty >/dev/tty 2>/dev/tty\n";
    return script;
}

void handle_root() {
    String html;
    html.reserve(512);
    const String host = WiFi.localIP().toString();
    html += "<!doctype html><html><head><meta charset='utf-8'><title>FemtoKVM rescue</title>";
    html += "<meta name='viewport' content='width=device-width,initial-scale=1'></head><body>";
    html += "<h1>FemtoKVM rescue</h1>";
    html += "<p>Bootstrap installer:</p><pre>curl -fsSL http://";
    html += host;
    html += "/install.sh | sh</pre>";
    html += "<p>The script asks for the session code shown on the arm console, decrypts the PSK ";
    html += "locally, and opens the TLS-PSK console.</p></body></html>";
    g_server.send(200, "text/html; charset=utf-8", html);
}

void handle_install() {
    g_server.sendHeader("Cache-Control", "no-store");
    g_server.send(200, "text/x-shellscript; charset=utf-8", install_script());
}

void handle_bundle() {
    g_server.sendHeader("Cache-Control", "no-store");
    g_server.sendHeader("Content-Disposition", "attachment; filename=rescue.psk.enc");
    g_server.send(200, "text/plain; charset=utf-8", g_blob_b64_len ? String(g_blob_b64) : String());
}

void handle_not_found() {
    String msg;
    msg.reserve(128);
    msg += "FemtoKVM rescue portal\n\n";
    msg += "GET /install.sh\n";
    msg += "GET /rescue.psk.enc\n";
    g_server.send(404, "text/plain; charset=utf-8", msg);
}
}  // namespace

bool bootstrap_portal::begin(const uint8_t* psk, size_t psk_len, const char* sas) {
    if (g_active) return true;
    if (!build_blob(psk, psk_len, sas)) return false;
    memcpy(g_sas, sas, sizeof(g_sas) - 1);
    g_server.on("/", HTTP_GET, handle_root);
    g_server.on("/install.sh", HTTP_GET, handle_install);
    g_server.on("/rescue.psk.enc", HTTP_GET, handle_bundle);
    g_server.onNotFound(handle_not_found);
    g_server.begin();
    g_active = true;
    return true;
}

void bootstrap_portal::stop() {
    if (!g_active) return;
    g_server.stop();
    g_active = false;
    g_blob_len = 0;
    g_blob_b64_len = 0;
    memset(g_blob, 0, sizeof(g_blob));
    memset(g_blob_b64, 0, sizeof(g_blob_b64));
    memset(g_psk_hex, 0, sizeof(g_psk_hex));
    memset(g_sas, 0, sizeof(g_sas));
}

void bootstrap_portal::tick() {
    if (g_active) g_server.handleClient();
}

bool bootstrap_portal::active() { return g_active; }

#endif
