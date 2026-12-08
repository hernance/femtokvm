#include "femtoscript.h"
#include <cstring>
#include <cctype>
#include <cstdio>

// HID usage IDs (TinyUSB hid.h). Kept numeric so this file builds native.
static const uint8_t U_ENTER = 0x28, U_ESC = 0x29, U_BACKSPACE = 0x2A, U_TAB = 0x2B;
static const uint8_t U_SPACE = 0x2C, U_F1 = 0x3A, U_RIGHT = 0x4F, U_LEFT = 0x50;
static const uint8_t U_DOWN = 0x51, U_UP = 0x52;
static const uint8_t U_CTRL = 0xE0, U_SHIFT = 0xE1, U_ALT = 0xE2, U_GUI = 0xE3;

static bool eq(const char* a, const char* b) { return std::strcmp(a, b) == 0; }

static bool parse_u32(const char* s, uint32_t& out) {
    if (!s || !*s) return false;
    uint32_t v = 0;
    for (const char* p = s; *p; ++p) {
        if (*p < '0' || *p > '9') return false;
        v = v * 10u + uint32_t(*p - '0');
    }
    out = v;
    return true;
}

static bool lookup_key(const char* tok, uint8_t& usage) {
    if (tok[0] == 'F' && tok[1] >= '1' && tok[1] <= '9' && tok[2] == '\0') {
        usage = uint8_t(U_F1 + (tok[1] - '1'));
        return true;
    }
    if (eq(tok, "F10")) { usage = uint8_t(U_F1 + 9); return true; }
    if (eq(tok, "F11")) { usage = uint8_t(U_F1 + 10); return true; }
    if (eq(tok, "F12")) { usage = uint8_t(U_F1 + 11); return true; }
    if (eq(tok, "ENTER")) { usage = U_ENTER; return true; }
    if (eq(tok, "ESC")) { usage = U_ESC; return true; }
    if (eq(tok, "TAB")) { usage = U_TAB; return true; }
    if (eq(tok, "SPACE")) { usage = U_SPACE; return true; }
    if (eq(tok, "BACKSPACE")) { usage = U_BACKSPACE; return true; }
    if (eq(tok, "DELETE")) { usage = 0x4C; return true; }
    if (eq(tok, "UP")) { usage = U_UP; return true; }
    if (eq(tok, "DOWN")) { usage = U_DOWN; return true; }
    if (eq(tok, "LEFT")) { usage = U_LEFT; return true; }
    if (eq(tok, "RIGHT")) { usage = U_RIGHT; return true; }
    if (eq(tok, "CTRL")) { usage = U_CTRL; return true; }
    if (eq(tok, "SHIFT")) { usage = U_SHIFT; return true; }
    if (eq(tok, "ALT")) { usage = U_ALT; return true; }
    if (eq(tok, "GUI")) { usage = U_GUI; return true; }
    return false;
}

static bool lookup_led(const char* tok, Led& led) {
    if (eq(tok, "NUMLOCK")) { led = Led::NUMLOCK; return true; }
    if (eq(tok, "CAPSLOCK")) { led = Led::CAPSLOCK; return true; }
    if (eq(tok, "SCROLLLOCK")) { led = Led::SCROLLLOCK; return true; }
    return false;
}

static void copy_text(char* dst, size_t cap, const char* src) {
    if (!src) { dst[0] = 0; return; }
    size_t n = 0;
    while (src[n] && n + 1 < cap) { dst[n] = src[n]; ++n; }
    dst[n] = 0;
}

static void set_err(char* err, size_t errn, const char* msg) {
    if (!err || errn == 0) return;
    copy_text(err, errn, msg);
}

bool fs_parse(const char* src, size_t n, FsProgram& out, char* err, size_t errn) {
    out.count = 0;
    if (!src) { set_err(err, errn, "null source"); return false; }
    size_t i = 0;
    while (i < n) {
        size_t line_start = i;
        while (i < n && src[i] != '\n' && src[i] != '\r') ++i;
        size_t line_end = i;
        if (i < n && src[i] == '\r') ++i;
        if (i < n && src[i] == '\n') ++i;

        while (line_start < line_end && (src[line_start] == ' ' || src[line_start] == '\t'))
            ++line_start;
        while (line_end > line_start && (src[line_end - 1] == ' ' || src[line_end - 1] == '\t'))
            --line_end;
        if (line_start >= line_end) continue;

        char line[128];
        size_t ln = line_end - line_start;
        if (ln >= sizeof(line)) { set_err(err, errn, "line too long"); return false; }
        std::memcpy(line, src + line_start, ln);
        line[ln] = 0;

        char cmd[24] = {0};
        const char* rest = line;
        size_t c = 0;
        while (*rest && *rest != ' ' && *rest != '\t' && c + 1 < sizeof(cmd)) {
            cmd[c++] = *rest++;
        }
        cmd[c] = 0;
        while (*rest == ' ' || *rest == '\t') ++rest;

        if (eq(cmd, "REM")) continue;

        if (out.count >= FS_MAX_INSNS) { set_err(err, errn, "too many instructions"); return false; }
        FsInsn insn{};
        insn.text[0] = 0;

        uint8_t usage = 0;
        if (lookup_key(cmd, usage)) {
            insn.op = FsOp::Key;
            insn.a = usage;
        } else if (eq(cmd, "DELAY")) {
            insn.op = FsOp::Delay;
            if (!parse_u32(rest, insn.a)) { set_err(err, errn, "DELAY needs ms"); return false; }
        } else if (eq(cmd, "DEFAULT_DELAY")) {
            insn.op = FsOp::DefaultDelay;
            if (!parse_u32(rest, insn.a)) { set_err(err, errn, "DEFAULT_DELAY needs ms"); return false; }
        } else if (eq(cmd, "STRING")) {
            insn.op = FsOp::String;
            copy_text(insn.text, sizeof(insn.text), rest);
        } else if (eq(cmd, "WAIT_FOR_HID_ENUM")) {
            insn.op = FsOp::WaitHidEnum;
            insn.a = 30000;
            if (*rest && !parse_u32(rest, insn.a)) { set_err(err, errn, "bad WAIT_FOR_HID_ENUM"); return false; }
        } else if (eq(cmd, "WAIT_FOR_LED")) {
            insn.op = FsOp::WaitLed;
            char ledtok[16] = {0}, onoff[8] = {0};
            unsigned timeout = 60000;
            if (std::sscanf(rest, "%15s %7s %u", ledtok, onoff, &timeout) < 2) {
                set_err(err, errn, "WAIT_FOR_LED needs LED ON|OFF");
                return false;
            }
            Led led;
            if (!lookup_led(ledtok, led)) { set_err(err, errn, "unknown LED"); return false; }
            insn.a = timeout;
            insn.b = static_cast<uint8_t>(led);
            if (eq(onoff, "ON")) insn.led_on = true;
            else if (eq(onoff, "OFF")) insn.led_on = false;
            else { set_err(err, errn, "WAIT_FOR_LED ON|OFF"); return false; }
        } else if (eq(cmd, "REPORT_EVENT")) {
            insn.op = FsOp::ReportEvent;
            copy_text(insn.text, sizeof(insn.text), rest);
        } else if (eq(cmd, "ON_TIMEOUT")) {
            insn.op = FsOp::OnTimeout;
            if (eq(rest, "HALT")) insn.b = static_cast<uint8_t>(FsTimeout::Halt);
            else if (eq(rest, "CONTINUE")) insn.b = static_cast<uint8_t>(FsTimeout::Continue);
            else if (eq(rest, "RETRY")) insn.b = static_cast<uint8_t>(FsTimeout::Retry);
            else { set_err(err, errn, "ON_TIMEOUT HALT|CONTINUE|RETRY"); return false; }
        } else {
            // Spec: unknown commands warn + continue (forward-compat).
            continue;
        }
        out.insns[out.count++] = insn;
    }
    return true;
}

void fs_exec_begin(FsExec& ex, const FsProgram& prog) {
    std::memset(&ex, 0, sizeof(ex));
    ex.prog = &prog;
    ex.on_timeout = FsTimeout::Halt;
    ex.retries_left = 3;
    ex.status = FsStatus::Running;
}

static void fail(FsExec& ex, const char* msg) {
    copy_text(ex.err, sizeof(ex.err), msg);
    ex.status = FsStatus::Error;
}

static void advance(FsExec& ex) {
    ex.waiting = false;
    ex.post_key_delay = false;
    ex.pc++;
    if (ex.pc >= ex.prog->count) ex.status = FsStatus::Done;
}

static bool wait_expired(FsExec& ex, uint32_t now) {
    return now >= ex.wait_until_ms;
}

static FsStatus handle_timeout(FsExec& ex) {
    switch (ex.on_timeout) {
        case FsTimeout::Continue:
            advance(ex);
            return ex.status;
        case FsTimeout::Retry:
            if (ex.retries_left == 0) {
                fail(ex, "WAIT retry exhausted");
                return ex.status;
            }
            ex.retries_left--;
            ex.waiting = false;  // re-enter the same insn
            return ex.status;
        case FsTimeout::Halt:
        default:
            ex.status = FsStatus::Halted;
            copy_text(ex.err, sizeof(ex.err), "WAIT timed out");
            return ex.status;
    }
}

FsStatus fs_exec_tick(FsExec& ex, FsHost& host) {
    if (ex.status != FsStatus::Running) return ex.status;
    if (!ex.prog || !host.now_ms) { fail(ex, "no program"); return ex.status; }
    const uint32_t now = host.now_ms();
    if (ex.pc >= ex.prog->count) { ex.status = FsStatus::Done; return ex.status; }
    const FsInsn& in = ex.prog->insns[ex.pc];

    if (ex.post_key_delay) {
        if (!wait_expired(ex, now)) return ex.status;
        advance(ex);
        return ex.status;
    }

    switch (in.op) {
        case FsOp::DefaultDelay:
            ex.default_delay_ms = in.a;
            advance(ex);
            break;
        case FsOp::Delay:
            if (!ex.waiting) {
                ex.waiting = true;
                ex.wait_until_ms = now + in.a;
            } else if (wait_expired(ex, now)) {
                advance(ex);
            }
            break;
        case FsOp::Key:
            if (host.press_usage) host.press_usage(static_cast<uint8_t>(in.a));
            if (ex.default_delay_ms > 0) {
                ex.post_key_delay = true;
                ex.wait_until_ms = now + ex.default_delay_ms;
            } else {
                advance(ex);
            }
            break;
        case FsOp::String:
            if (!host.allow_string) { fail(ex, "STRING refused (no independent channel)"); break; }
            fail(ex, "STRING host not wired");
            break;
        case FsOp::WaitHidEnum:
            if (host.hid_ready && host.hid_ready()) { advance(ex); break; }
            if (!ex.waiting) {
                ex.waiting = true;
                ex.wait_until_ms = now + in.a;
            } else if (wait_expired(ex, now)) {
                return handle_timeout(ex);
            }
            break;
        case FsOp::WaitLed: {
            Led led = static_cast<Led>(in.b);
            if (host.led_is && host.led_is(led, in.led_on)) { advance(ex); break; }
            if (!ex.waiting) {
                ex.waiting = true;
                ex.wait_until_ms = now + in.a;
            } else if (wait_expired(ex, now)) {
                return handle_timeout(ex);
            }
            break;
        }
        case FsOp::ReportEvent:
            if (host.report) host.report(in.text);
            advance(ex);
            break;
        case FsOp::OnTimeout:
            ex.on_timeout = static_cast<FsTimeout>(in.b);
            ex.retries_left = 3;
            advance(ex);
            break;
    }
    return ex.status;
}
