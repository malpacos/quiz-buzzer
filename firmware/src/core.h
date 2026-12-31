// Hardware-independent logic: configuration format, wire protocol, debouncing
// and keyboard reports. Compiled for the board and for the host tests.
#pragma once
#include <stddef.h>
#include <stdint.h>

// ---------------------------------------------------------------- config

constexpr uint8_t CONFIG_VERSION = 1;
constexpr size_t MAX_BUTTONS = 16;
constexpr size_t NAME_LEN = 16;
constexpr size_t CONFIG_HEADER = 27;
constexpr size_t CONFIG_MAX = CONFIG_HEADER + MAX_BUTTONS * 4;

enum Output : uint8_t { OUTPUT_AUTO = 0, OUTPUT_BLE = 1 };
enum ButtonMode : uint8_t { MODE_TAP = 0, MODE_HOLD = 1 };

struct Button {
    uint8_t pin;  // nRF GPIO number: P0.xx = xx, P1.xx = 32 + xx
    uint8_t mods; // HID modifier bits
    uint8_t key;  // HID usage, 0 = none
    uint8_t mode; // ButtonMode
    bool ejectOnHold; // hold for 2 s: show/hide the iPhone keyboard
};

struct Config {
    uint8_t output;
    bool offOnHold; // hold button 1 for 10 s: turn off
    uint8_t debounceMs;
    uint8_t sleepMinutes; // 0 = never
    char name[NAME_LEN + 1];
    uint64_t grounds; // bit n: GPIO n is driven low as an extra ground
    uint8_t count;
    Button buttons[MAX_BUTTONS];
};

bool pinUsable(uint8_t pin); // is this GPIO on a SuperMini pad?
Config defaultConfig();
size_t encodeConfig(const Config &c, uint8_t out[CONFIG_MAX]);
bool decodeConfig(const uint8_t *in, size_t len, Config &out); // out untouched on failure

// ---------------------------------------------------------------- protocol
// Request:  A5 cmd len payload[len]
// Response: A5 cmd|80 len status data[len-1]

constexpr uint8_t FRAME_START = 0xA5;

enum Command : uint8_t {
    CMD_INFO = 1,
    CMD_GET_CONFIG = 2,
    CMD_SET_CONFIG = 3,
    CMD_DEFAULTS = 4,
    CMD_STATE = 5,
    CMD_FORGET_HOSTS = 6,
    CMD_BOOTLOADER = 7,
};

enum Status : uint8_t { ST_OK = 0, ST_INVALID = 1, ST_LOCKED = 2, ST_STORAGE = 3, ST_UNKNOWN = 4 };

class FrameParser {
public:
    bool feed(uint8_t byte, uint32_t now); // true when a frame is complete
    uint8_t cmd = 0;
    uint8_t len = 0;
    uint8_t payload[CONFIG_MAX];

private:
    uint8_t state_ = 0;
    uint8_t got_ = 0;
    uint32_t last_ = 0;
};

// A Bluetooth notification carries 20 bytes at the default MTU, and the BLE
// library silently drops the rest of a longer write.
constexpr size_t BLE_CHUNK = 20;

// Sends everything in chunks. send(data, len) returns false when it is busy;
// each chunk is tried up to `tries` times.
template <typename Send>
bool sendChunked(const uint8_t *data, size_t len, int tries, Send send) {
    while (len) {
        size_t n = len < BLE_CHUNK ? len : BLE_CHUNK;
        int left = tries;
        while (!send(data, n))
            if (--left <= 0) return false;
        data += n;
        len -= n;
    }
    return true;
}

// ---------------------------------------------------------------- buttons

// Reports a change on the first edge, then ignores the pin for the debounce
// time. Adds no latency to a press, which is what a quiz needs.
class Debouncer {
public:
    void reset(bool down, uint32_t now) { down_ = down; since_ = now; }
    bool update(bool raw, uint32_t now, uint8_t ms);
    bool down() const { return down_; }

private:
    bool down_ = false;
    uint32_t since_ = 0;
};

// Fires once when a button has been held long enough.
class Hold {
public:
    void press(uint32_t now) { since_ = now; armed_ = true; }
    void release() { armed_ = false; }
    bool fired(uint32_t now, uint32_t ms) {
        if (!armed_ || now - since_ < ms) return false;
        armed_ = false;
        return true;
    }

private:
    bool armed_ = false;
    uint32_t since_ = 0;
};

// One press and release of a key, each repeated until the link accepts it.
// A press that is not accepted in time is dropped; a release never is.
class KeyPulse {
public:
    void start(uint32_t now) { if (state_ == IDLE) state_ = PRESS, since_ = now; }
    int next(uint32_t now) { // 1: send the press, 0: send the release, -1: nothing
        if (state_ == PRESS && now - since_ > 500) state_ = IDLE;
        if (state_ == PRESS) return 1;
        return state_ == RELEASE && now - since_ >= 50 ? 0 : -1;
    }
    void sent(uint32_t now) { state_ = state_ == PRESS ? RELEASE : IDLE; since_ = now; }

private:
    enum { IDLE, PRESS, RELEASE } state_ = IDLE;
    uint32_t since_ = 0;
};

struct Report {
    uint8_t mods;
    uint8_t keys[6];
    bool operator==(const Report &o) const;
};

constexpr uint32_t TAP_MS = 30;

// Turns button edges into keyboard reports.
class Keyboard {
public:
    void reset();
    void edge(const Config &c, size_t index, bool down, uint32_t now);
    void cancel(size_t index) { active_[index] = false; } // let go of its key
    // Ends finished taps; returns true and fills `out` when the report changed.
    bool poll(const Config &c, uint32_t now, Report &out);

private:
    bool active_[MAX_BUTTONS] = {};
    uint32_t since_[MAX_BUTTONS] = {};
    Report last_ = {};
};

// Keeps every report in order, so that a short press is not lost while the
// radio is busy.
class ReportQueue {
public:
    void clear() { head_ = count_ = 0; }
    bool empty() const { return count_ == 0; }
    void push(const Report &r);
    const Report &front() const { return items_[head_]; }
    void pop();

private:
    static constexpr size_t SIZE = 32;
    Report items_[SIZE] = {};
    size_t head_ = 0, count_ = 0;
};
