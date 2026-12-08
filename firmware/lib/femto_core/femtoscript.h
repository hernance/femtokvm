#pragma once
#include <cstddef>
#include <cstdint>
#include "run_report.h"

// FemtoScript v0.1 interpreter. Parses a .femto profile and steps it from
// supervisor::tick() (async: DELAY/WAIT_ never block the USB/WDT loop).
// STRING is parsed but refused at execute time unless allow_string is set
// (ADR: no autonomous STRING into a live OS without an independent channel).

enum class FsStatus : uint8_t { Idle, Running, Done, Halted, Error };

enum class FsOp : uint8_t {
    Delay,
    DefaultDelay,
    Key,
    String,
    WaitHidEnum,
    WaitLed,
    ReportEvent,
    OnTimeout
};

enum class FsTimeout : uint8_t { Halt, Continue, Retry };

struct FsInsn {
    FsOp     op;
    uint32_t a;          // delay/timeout ms, or HID usage
    uint8_t  b;          // LED id (Led) or ON/OFF, timeout policy
    bool     led_on;
    char     text[32];
};

static const uint8_t FS_MAX_INSNS = 96;

struct FsProgram {
    FsInsn  insns[FS_MAX_INSNS];
    uint8_t count;
};

struct FsHost {
    uint32_t (*now_ms)();
    bool     (*hid_ready)();
    bool     (*led_is)(Led led, bool on);
    void     (*press_usage)(uint8_t hid_usage);
    void     (*report)(const char* label);
    bool     allow_string;
};

struct FsExec {
    const FsProgram* prog;
    uint8_t    pc;
    uint32_t   default_delay_ms;
    uint32_t   wait_until_ms;
    uint8_t    retries_left;
    bool       waiting;
    bool       post_key_delay;
    FsTimeout  on_timeout;
    FsStatus   status;
    char       err[40];
};

bool fs_parse(const char* src, size_t n, FsProgram& out, char* err, size_t errn);
void fs_exec_begin(FsExec& ex, const FsProgram& prog);
FsStatus fs_exec_tick(FsExec& ex, FsHost& host);
