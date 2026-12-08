#include "cdc_bridge.h"
#include "feature_config.h"

#if FEMTOK_CAP_LAN_RESCUE

#include <WiFi.h>
#include <atomic>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <lwip/sockets.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/error.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/ssl.h>
#include <mbedtls/ssl_ciphersuites.h>

namespace {
constexpr size_t IO_CHUNK_BYTES = 256;
constexpr size_t MAX_PSK_BYTES = 32;
constexpr uint32_t IO_TIMEOUT_MS = 200;
constexpr uint32_t HANDSHAKE_TIMEOUT_MS = 10000;
constexpr uint32_t SAS_TIMEOUT_MS = 30000;
constexpr int TLS_CIPHERS[] = {
    MBEDTLS_TLS_ECDHE_PSK_WITH_AES_128_CBC_SHA256,
    0,
};

Stream* g_cdc = nullptr;
TaskHandle_t g_task = nullptr;
std::atomic<bool> g_stop{true};
std::atomic<bool> g_listening{false};
std::atomic<bool> g_connected{false};
std::atomic<bool> g_session_complete{false};
std::atomic<int> g_listen_fd{-1};
std::atomic<int> g_client_fd{-1};
uint16_t g_port = 0;
uint8_t g_psk[MAX_PSK_BYTES] = {0};
size_t g_psk_len = 0;
char g_identity[33] = {0};
char g_sas[15] = {0};
std::atomic<uint32_t> g_connects{0};
std::atomic<uint32_t> g_disconnects{0};
std::atomic<uint32_t> g_cdc_rx_bytes{0};
std::atomic<uint32_t> g_tcp_tx_bytes{0};
std::atomic<uint32_t> g_tcp_rx_bytes{0};
std::atomic<uint32_t> g_cdc_tx_bytes{0};

int tls_send(void* ctx, const unsigned char* data, size_t len) {
    const int fd = *static_cast<int*>(ctx);
    const int rc = send(fd, data, len, 0);
    if (rc >= 0) return rc;
    if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
        return MBEDTLS_ERR_SSL_WANT_WRITE;
    }
    return MBEDTLS_ERR_NET_SEND_FAILED;
}

int tls_recv_timeout(void* ctx, unsigned char* data, size_t len, uint32_t timeout_ms) {
    const int fd = *static_cast<int*>(ctx);
    fd_set read_fds;
    FD_ZERO(&read_fds);
    FD_SET(fd, &read_fds);
    timeval timeout{
        static_cast<time_t>(timeout_ms / 1000),
        static_cast<suseconds_t>((timeout_ms % 1000) * 1000),
    };
    const int ready = select(fd + 1, &read_fds, nullptr, nullptr, &timeout);
    if (ready == 0) return MBEDTLS_ERR_SSL_TIMEOUT;
    if (ready < 0) {
        if (errno == EINTR) return MBEDTLS_ERR_SSL_WANT_READ;
        return MBEDTLS_ERR_NET_RECV_FAILED;
    }
    const int rc = recv(fd, data, len, 0);
    if (rc > 0) return rc;
    if (rc == 0) return MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY;
    if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
        return MBEDTLS_ERR_SSL_WANT_READ;
    }
    return MBEDTLS_ERR_NET_RECV_FAILED;
}

int tls_recv(void* ctx, unsigned char* data, size_t len) {
    return tls_recv_timeout(ctx, data, len, IO_TIMEOUT_MS);
}

bool tls_write_all(mbedtls_ssl_context& ssl, const uint8_t* data, size_t len) {
    size_t offset = 0;
    while (!g_stop && offset < len) {
        const int rc = mbedtls_ssl_write(&ssl, data + offset, len - offset);
        if (rc > 0) {
            offset += static_cast<size_t>(rc);
        } else if (rc != MBEDTLS_ERR_SSL_WANT_READ &&
                   rc != MBEDTLS_ERR_SSL_WANT_WRITE &&
                   rc != MBEDTLS_ERR_SSL_TIMEOUT) {
            return false;
        } else {
            vTaskDelay(pdMS_TO_TICKS(1));
        }
    }
    return offset == len;
}

bool confirm_sas(mbedtls_ssl_context& ssl) {
    char banner[128];
    const int banner_len = snprintf(
        banner, sizeof(banner),
        "\r\nFemtoKVM rescue\r\nSession code: %s\r\nCompare it with the ARM output, then press Enter: ",
        g_sas);
    if (!tls_write_all(ssl, reinterpret_cast<uint8_t*>(banner), banner_len)) return false;

    const uint32_t deadline = millis() + SAS_TIMEOUT_MS;
    bool saw_enter = false;
    while (!g_stop && static_cast<int32_t>(millis() - deadline) < 0) {
        uint8_t c = 0;
        const int rc = mbedtls_ssl_read(&ssl, &c, 1);
        if (rc == 1) {
            if (c == '\r' || c == '\n') {
                saw_enter = true;
                break;
            }
            static constexpr char DENIED[] = "\r\nUnexpected input. Close and reconnect.\r\n";
            tls_write_all(ssl, reinterpret_cast<const uint8_t*>(DENIED), sizeof(DENIED) - 1);
            return false;
        } else if (rc != MBEDTLS_ERR_SSL_WANT_READ &&
                   rc != MBEDTLS_ERR_SSL_WANT_WRITE &&
                   rc != MBEDTLS_ERR_SSL_TIMEOUT) {
            return false;
        }
    }
    if (!saw_enter) return false;
    static constexpr char ACCEPTED[] = "\r\nSession confirmed.\r\n\r\n";
    return tls_write_all(ssl, reinterpret_cast<const uint8_t*>(ACCEPTED),
                         sizeof(ACCEPTED) - 1);
}

bool do_handshake(mbedtls_ssl_context& ssl) {
    const uint32_t deadline = millis() + HANDSHAKE_TIMEOUT_MS;
    while (!g_stop && static_cast<int32_t>(millis() - deadline) < 0) {
        const int rc = mbedtls_ssl_handshake(&ssl);
        if (rc == 0) return true;
        if (rc != MBEDTLS_ERR_SSL_WANT_READ &&
            rc != MBEDTLS_ERR_SSL_WANT_WRITE &&
            rc != MBEDTLS_ERR_SSL_TIMEOUT) {
            return false;
        }
    }
    return false;
}

void bridge_session(mbedtls_ssl_context& ssl) {
    uint8_t buffer[IO_CHUNK_BYTES];
    // agetty prints "login:" once, when the getty (re)starts at arm time -- before
    // the TLS client connects. By the time we start bridging that prompt may already
    // be gone (drained by an earlier connect, lost to buffering, or printed during a
    // timing gap), leaving the operator staring at a blank screen with no hint that a
    // bare Enter would summon it. The SAS-confirm Enter is consumed upstream and never
    // reaches agetty. Send one newline so agetty deterministically emits a fresh prompt
    // at the start of every session.
    if (g_cdc) {
        g_cdc->write('\n');
        g_cdc->flush();
    }
    while (!g_stop) {
        bool progressed = false;

        const int cdc_available = g_cdc ? g_cdc->available() : 0;
        if (cdc_available > 0) {
            size_t count = static_cast<size_t>(cdc_available);
            if (count > sizeof(buffer)) count = sizeof(buffer);
            const size_t read_count = g_cdc->readBytes(buffer, count);
            g_cdc_rx_bytes += read_count;
            if (!tls_write_all(ssl, buffer, read_count)) return;
            g_tcp_tx_bytes += read_count;
            progressed = true;
        }

        const int rc = mbedtls_ssl_read(&ssl, buffer, sizeof(buffer));
        if (rc > 0) {
            g_tcp_rx_bytes += static_cast<uint32_t>(rc);
            size_t offset = 0;
            while (!g_stop && offset < static_cast<size_t>(rc)) {
                const int available = g_cdc ? g_cdc->availableForWrite() : 0;
                if (available <= 0) {
                    vTaskDelay(pdMS_TO_TICKS(1));
                    continue;
                }
                size_t count = static_cast<size_t>(rc) - offset;
                if (count > static_cast<size_t>(available)) count = available;
                const size_t written = g_cdc->write(buffer + offset, count);
                offset += written;
                g_cdc_tx_bytes += written;
            }
            progressed = true;
        } else if (rc != MBEDTLS_ERR_SSL_WANT_READ &&
                   rc != MBEDTLS_ERR_SSL_WANT_WRITE &&
                   rc != MBEDTLS_ERR_SSL_TIMEOUT) {
            return;
        }

        if (!progressed) vTaskDelay(pdMS_TO_TICKS(1));
    }
}

int make_listener(uint16_t port) {
    const int fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (fd < 0) return -1;
    const int reuse = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_port = htons(port);
    if (bind(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0 ||
        listen(fd, 1) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

int accept_with_timeout(int listener) {
    fd_set read_fds;
    FD_ZERO(&read_fds);
    FD_SET(listener, &read_fds);
    timeval timeout{0, 200000};
    const int ready = select(listener + 1, &read_fds, nullptr, nullptr, &timeout);
    if (ready <= 0) return -1;
    return accept(listener, nullptr, nullptr);
}

void close_owned_socket(std::atomic<int>& slot, int fd) {
    int expected = fd;
    if (!slot.compare_exchange_strong(expected, -1)) return;
    shutdown(fd, SHUT_RDWR);
    close(fd);
}

void harden_client_socket(int fd) {
    const int flags = fcntl(fd, F_GETFL, 0);
    if (flags >= 0) fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    const int on = 1, idle = 20, intvl = 5, cnt = 3;
    setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &on, sizeof(on));
#ifdef TCP_KEEPIDLE
    setsockopt(fd, IPPROTO_TCP, TCP_KEEPIDLE, &idle, sizeof(idle));
    setsockopt(fd, IPPROTO_TCP, TCP_KEEPINTVL, &intvl, sizeof(intvl));
    setsockopt(fd, IPPROTO_TCP, TCP_KEEPCNT, &cnt, sizeof(cnt));
#else
    (void)idle;
    (void)intvl;
    (void)cnt;
#endif
}

void bridge_task(void*) {
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context ctr_drbg;
    mbedtls_ssl_config config;
    mbedtls_entropy_init(&entropy);
    mbedtls_ctr_drbg_init(&ctr_drbg);
    mbedtls_ssl_config_init(&config);

    static constexpr char PERSONALIZATION[] = "femtokvm-rescue";
    bool tls_ready =
        mbedtls_ctr_drbg_seed(&ctr_drbg, mbedtls_entropy_func, &entropy,
                              reinterpret_cast<const uint8_t*>(PERSONALIZATION),
                              sizeof(PERSONALIZATION) - 1) == 0 &&
        mbedtls_ssl_config_defaults(&config, MBEDTLS_SSL_IS_SERVER,
                                    MBEDTLS_SSL_TRANSPORT_STREAM,
                                    MBEDTLS_SSL_PRESET_DEFAULT) == 0;
    if (tls_ready) {
        mbedtls_ssl_conf_rng(&config, mbedtls_ctr_drbg_random, &ctr_drbg);
        mbedtls_ssl_conf_ciphersuites(&config, TLS_CIPHERS);
        mbedtls_ssl_conf_read_timeout(&config, IO_TIMEOUT_MS);
        tls_ready = mbedtls_ssl_conf_psk(
            &config, g_psk, g_psk_len,
            reinterpret_cast<const uint8_t*>(g_identity), strlen(g_identity)) == 0;
    }

    const int listener = tls_ready ? make_listener(g_port) : -1;
    g_listen_fd.store(listener);
    g_listening = listener >= 0;

    while (!g_stop && listener >= 0) {
        const int client = accept_with_timeout(listener);
        if (client < 0) continue;
        if (g_stop) {
            shutdown(client, SHUT_RDWR);
            close(client);
            break;
        }
        g_client_fd.store(client);
        if (g_stop) {
            close_owned_socket(g_client_fd, client);
            break;
        }
        harden_client_socket(client);

        mbedtls_ssl_context ssl;
        mbedtls_ssl_init(&ssl);
        if (mbedtls_ssl_setup(&ssl, &config) == 0) {
            int client_context = client;
            mbedtls_ssl_set_bio(&ssl, &client_context, tls_send, tls_recv,
                                tls_recv_timeout);
            if (do_handshake(ssl) && confirm_sas(ssl)) {
                g_connected = true;
                g_connects++;
                bridge_session(ssl);
                g_connected = false;
                g_disconnects++;
                g_session_complete = true;
            }
            if (!g_stop) mbedtls_ssl_close_notify(&ssl);
        }
        mbedtls_ssl_free(&ssl);
        close_owned_socket(g_client_fd, client);
        if (g_session_complete) break;
    }

    if (listener >= 0) close_owned_socket(g_listen_fd, listener);
    g_listening = false;
    g_connected = false;
    mbedtls_ssl_config_free(&config);
    mbedtls_ctr_drbg_free(&ctr_drbg);
    mbedtls_entropy_free(&entropy);
    g_task = nullptr;
    vTaskDelete(nullptr);
}
}

bool cdc_bridge::begin(Stream& cdc, uint16_t port, const uint8_t* psk, size_t psk_len,
                       const char* identity, const char* sas) {
    stop();
    for (int i = 0; g_task && i < 300; ++i) vTaskDelay(pdMS_TO_TICKS(10));
    if (g_task) return false;
    if (!psk || psk_len < 16 || psk_len > sizeof(g_psk) ||
        !identity || !identity[0] || !sas || !sas[0] || port == 0) {
        return false;
    }
    g_cdc = &cdc;
    g_port = port;
    memcpy(g_psk, psk, psk_len);
    g_psk_len = psk_len;
    strlcpy(g_identity, identity, sizeof(g_identity));
    strlcpy(g_sas, sas, sizeof(g_sas));
    g_connects = 0;
    g_disconnects = 0;
    g_session_complete = false;
    g_cdc_rx_bytes = 0;
    g_tcp_tx_bytes = 0;
    g_tcp_rx_bytes = 0;
    g_cdc_tx_bytes = 0;
    g_stop = false;
    if (xTaskCreatePinnedToCore(bridge_task, "rescue_tls", 24576, nullptr, 2,
                                &g_task, 0) != pdPASS) {
        g_stop = true;
        return false;
    }
    return true;
}

void cdc_bridge::stop() {
    g_stop = true;
    const int client = g_client_fd.exchange(-1);
    const int listener = g_listen_fd.exchange(-1);
    if (client >= 0) {
        shutdown(client, SHUT_RDWR);
        close(client);
    }
    if (listener >= 0) {
        shutdown(listener, SHUT_RDWR);
        close(listener);
    }
}

bool cdc_bridge::listening() { return g_listening; }
bool cdc_bridge::connected() { return g_connected; }
bool cdc_bridge::session_complete() { return g_session_complete; }
uint32_t cdc_bridge::connect_count() { return g_connects; }
uint32_t cdc_bridge::disconnect_count() { return g_disconnects; }
uint32_t cdc_bridge::cdc_rx_bytes() { return g_cdc_rx_bytes; }
uint32_t cdc_bridge::tcp_tx_bytes() { return g_tcp_tx_bytes; }
uint32_t cdc_bridge::tcp_rx_bytes() { return g_tcp_rx_bytes; }
uint32_t cdc_bridge::cdc_tx_bytes() { return g_cdc_tx_bytes; }

#endif
