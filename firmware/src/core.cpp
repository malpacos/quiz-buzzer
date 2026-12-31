#include "core.h"
#include <string.h>

static constexpr uint64_t bit(uint8_t pin) { return uint64_t(1) << pin; }

static constexpr uint64_t USABLE_PINS =
    // left row, from the USB connector
    bit(6) | bit(8) | bit(17) | bit(20) | bit(22) | bit(24) | bit(32) | bit(11) | bit(36) | bit(38) |
    // right row
    bit(31) | bit(29) | bit(2) | bit(47) | bit(45) | bit(43) | bit(10) | bit(9) |
    // pads in the middle
    bit(33) | bit(34) | bit(39);

bool pinUsable(uint8_t pin) { return pin < 48 && (USABLE_PINS & bit(pin)); }

Config defaultConfig() {
    Config c = {};
    c.output = OUTPUT_AUTO;
    c.debounceMs = 8;
    c.sleepMinutes = 10;
    c.count = 1;
    c.buttons[0] = {17, 0, 0x2C, MODE_TAP, false}; // P0.17, next to a GND pad: Space
    return c;
}

size_t encodeConfig(const Config &c, uint8_t *out) {
    memset(out, 0, CONFIG_MAX);
    out[0] = CONFIG_VERSION;
    out[1] = c.output | (c.offOnHold ? 4 : 0); // 2 is taken, see decodeConfig
    out[2] = c.debounceMs;
    out[3] = c.sleepMinutes;
    memcpy(out + 4, c.name, strnlen(c.name, NAME_LEN));
    for (int i = 0; i < 6; i++) out[20 + i] = c.grounds >> (8 * i);
    out[26] = c.count;
    for (size_t i = 0; i < c.count; i++) {
        uint8_t *p = out + CONFIG_HEADER + i * 4;
        p[0] = c.buttons[i].pin;
        p[1] = c.buttons[i].mods;
        p[2] = c.buttons[i].key;
        p[3] = c.buttons[i].mode | (c.buttons[i].ejectOnHold ? 2 : 0);
    }
    return CONFIG_HEADER + c.count * 4;
}

bool decodeConfig(const uint8_t *in, size_t len, Config &out) {
    if (len < CONFIG_HEADER || in[0] != CONFIG_VERSION) return false;
    Config c = {};
    if (in[1] & ~7) return false; // options this firmware does not know
    c.output = in[1] & 1;
    c.offOnHold = in[1] & 4;
    c.debounceMs = in[2];
    c.sleepMinutes = in[3];
    memcpy(c.name, in + 4, NAME_LEN);
    for (int i = 0; i < 6; i++) c.grounds |= uint64_t(in[20 + i]) << (8 * i);
    c.count = in[26];

    // At least one button is needed, or the device could never wake up.
    if (c.debounceMs < 1 || c.debounceMs > 100) return false;
    if (c.count < 1 || c.count > MAX_BUTTONS || len != CONFIG_HEADER + c.count * 4u) return false;
    if (c.grounds & ~USABLE_PINS) return false;

    uint64_t used = c.grounds;
    for (size_t i = 0; i < c.count; i++) {
        const uint8_t *p = in + CONFIG_HEADER + i * 4;
        if (p[3] & ~3) return false;
        Button b = {p[0], p[1], p[2], uint8_t(p[3] & 1), bool(p[3] & 2)};
        if (i == 0 && in[1] & 2) b.ejectOnHold = true; // where firmware 1.2 kept it
        if (!pinUsable(b.pin) || (used & bit(b.pin))) return false;
        if (!b.key && !b.mods && !b.ejectOnHold) return false; // does nothing
        if (b.key >= 0xE0) return false; // modifiers belong in mods
        used |= bit(b.pin);
        c.buttons[i] = b;
    }
    out = c;
    return true;
}

bool FrameParser::feed(uint8_t byte, uint32_t now) {
    if (state_ && now - last_ > 500) state_ = 0; // the rest never came
    last_ = now;
    switch (state_) {
    case 0:
        if (byte == FRAME_START) state_ = 1;
        return false;
    case 1:
        cmd = byte;
        state_ = 2;
        return false;
    case 2:
        len = byte;
        got_ = 0;
        state_ = len > sizeof(payload) ? 0 : 3;
        if (len) return false;
        break;
    default:
        payload[got_++] = byte;
        if (got_ < len) return false;
    }
    state_ = 0;
    return true;
}

bool Debouncer::update(bool raw, uint32_t now, uint8_t ms) {
    if (raw == down_ || now - since_ < ms) return false;
    down_ = raw;
    since_ = now;
    return true;
}

bool Report::operator==(const Report &o) const {
    return mods == o.mods && !memcmp(keys, o.keys, sizeof(keys));
}

void Keyboard::reset() { *this = Keyboard(); }

void Keyboard::edge(const Config &c, size_t i, bool down, uint32_t now) {
    if (down) {
        active_[i] = true;
        since_[i] = now;
    } else if (c.buttons[i].mode == MODE_HOLD) {
        active_[i] = false;
    }
}

bool Keyboard::poll(const Config &c, uint32_t now, Report &out) {
    Report r = {};
    size_t n = 0;
    for (size_t i = 0; i < c.count; i++) {
        const Button &b = c.buttons[i];
        if (active_[i] && b.mode == MODE_TAP && now - since_[i] >= TAP_MS) active_[i] = false;
        if (!active_[i]) continue;
        r.mods |= b.mods;
        if (b.key && n < 6 && !memchr(r.keys, b.key, 6)) r.keys[n++] = b.key;
    }
    if (r == last_) return false;
    out = last_ = r;
    return true;
}

void ReportQueue::push(const Report &r) {
    if (count_ == SIZE) pop();
    items_[(head_ + count_++) % SIZE] = r;
}

void ReportQueue::pop() {
    if (!count_) return;
    head_ = (head_ + 1) % SIZE;
    count_--;
}
