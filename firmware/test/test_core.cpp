// Host tests: g++ -std=c++11 -I../src test_core.cpp ../src/core.cpp -o /tmp/t && /tmp/t
#include "core.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)

static Config sample() {
    Config c = defaultConfig();
    strcpy(c.name, "Team Red");
    c.output = OUTPUT_BLE;
    c.offOnHold = true;
    c.grounds = (1ull << 38) | (1ull << 9);
    c.count = 3;
    c.buttons[1] = {20, 0x02, 0x04, MODE_HOLD, true};
    c.buttons[2] = {47, 0x01, 0x00, MODE_HOLD, false};
    return c;
}

static void testConfig() {
    uint8_t buf[CONFIG_MAX], again[CONFIG_MAX];
    Config c = sample(), d;
    size_t n = encodeConfig(c, buf);
    CHECK(n == CONFIG_HEADER + 12);
    CHECK(decodeConfig(buf, n, d));
    CHECK(encodeConfig(d, again) == n && !memcmp(buf, again, n));
    CHECK(d.output == OUTPUT_BLE && !d.buttons[0].ejectOnHold && d.buttons[1].ejectOnHold);
    CHECK(d.offOnHold && !defaultConfig().offOnHold);
    CHECK(d.buttons[1].mode == MODE_HOLD && !d.buttons[2].ejectOnHold);
    buf[1] = 8;
    CHECK(!decodeConfig(buf, n, d));
    buf[1] = 3; // firmware 1.2: one option, always on button 1
    CHECK(decodeConfig(buf, n, d) && d.output == OUTPUT_BLE && d.buttons[0].ejectOnHold);
    encodeConfig(d, again);
    CHECK(again[1] == OUTPUT_BLE && again[CONFIG_HEADER + 3] == 2);
    buf[1] = 1; // as saved before firmware 1.5
    CHECK(decodeConfig(buf, n, d) && !d.offOnHold);
    buf[1] = 5;
    CHECK(decodeConfig(buf, n, d));
    CHECK(d.grounds == c.grounds && !strcmp(d.name, "Team Red"));

    // The same bytes are checked by web/test_protocol.js.
    const char *hex = "0105080a5465616d2052656400000000000000000002000040000311002c001402040"
                      "32f010001";
    char got[2 * CONFIG_MAX + 1];
    for (size_t i = 0; i < n; i++) sprintf(got + 2 * i, "%02x", buf[i]);
    CHECK(!strcmp(got, hex));

    CHECK(defaultConfig().sleepMinutes == 10);
    n = encodeConfig(defaultConfig(), buf);
    CHECK(decodeConfig(buf, n, d));

    auto bad = [](void (*change)(Config &)) {
        uint8_t b[CONFIG_MAX];
        Config x = sample(), out;
        change(x);
        return !decodeConfig(b, encodeConfig(x, b), out);
    };
    CHECK(bad([](Config &x) { x.count = 0; }));
    CHECK(bad([](Config &x) { x.buttons[0].pin = 18; }));    // reset pin
    CHECK(bad([](Config &x) { x.buttons[0].pin = 200; }));
    CHECK(bad([](Config &x) { x.buttons[1].pin = 17; }));    // used twice
    CHECK(bad([](Config &x) { x.grounds |= 1ull << 17; }));  // button and ground
    CHECK(bad([](Config &x) { x.grounds |= 1ull << 13; }));  // VCC cut-off
    CHECK(bad([](Config &x) { x.buttons[0].key = 0; }));     // sends nothing
    CHECK(bad([](Config &x) { x.buttons[0].mode = 4; }));
    CHECK(bad([](Config &x) { x.debounceMs = 0; }));
    // A button that only toggles the iPhone keyboard is fine.
    CHECK(!bad([](Config &x) { x.buttons[0].key = 0; x.buttons[0].ejectOnHold = true; }));
    n = encodeConfig(sample(), buf);
    CHECK(!decodeConfig(buf, n - 1, d));
    CHECK(!decodeConfig(buf, 0, d));
    buf[26] = 255;
    CHECK(!decodeConfig(buf, n, d));
}

static void testParser() {
    FrameParser p;
    uint8_t frame[] = {0x00, 0xA5, 3, 2, 0xA5, 7};
    for (int i = 0; i < 5; i++) CHECK(!p.feed(frame[i], 0));
    CHECK(p.feed(frame[5], 0));
    CHECK(p.cmd == 3 && p.len == 2 && p.payload[0] == 0xA5 && p.payload[1] == 7);
    CHECK(!p.feed(0xA5, 1) && !p.feed(1, 1) && p.feed(0, 1)); // no payload
    CHECK(!p.feed(0xA5, 10) && !p.feed(3, 10));               // cut off...
    CHECK(!p.feed(0xA5, 1000) && !p.feed(1, 1000) && p.feed(0, 1000)); // ...recovers
    CHECK(!p.feed(0xA5, 2000) && !p.feed(3, 2000) && !p.feed(255, 2000)); // too long
    CHECK(!p.feed(0xA5, 2001) && !p.feed(5, 2001) && p.feed(0, 2001));
}

static void testDebounce() {
    Debouncer d;
    CHECK(d.update(true, 100, 8)); // at once
    CHECK(!d.update(false, 103, 8) && !d.update(true, 105, 8));
    CHECK(d.down());
    CHECK(d.update(false, 120, 8) && !d.down());
    d.reset(true, 200); // held through wake-up
    CHECK(!d.update(true, 300, 8));
    CHECK(d.update(false, 301, 8));
}

static void testKeyboard() {
    Config c = sample();
    Keyboard k;
    Report r;
    CHECK(!k.poll(c, 0, r));
    k.edge(c, 0, true, 1000); // tap: released by itself although still held
    CHECK(k.poll(c, 1000, r) && r.keys[0] == 0x2C && r.mods == 0);
    CHECK(!k.poll(c, 1000 + TAP_MS - 1, r));
    CHECK(k.poll(c, 1000 + TAP_MS, r) && r.keys[0] == 0);
    k.edge(c, 0, false, 1500);
    CHECK(!k.poll(c, 1500, r));

    k.edge(c, 0, true, 2000); // a tap shorter than TAP_MS still lasts TAP_MS
    k.edge(c, 0, false, 2010);
    CHECK(k.poll(c, 2010, r) && r.keys[0] == 0x2C);
    CHECK(k.poll(c, 2030, r) && r.keys[0] == 0);

    k.edge(c, 1, true, 3000); // hold, plus a modifier-only button
    k.edge(c, 2, true, 3000);
    CHECK(k.poll(c, 3000, r) && r.keys[0] == 0x04 && r.mods == 0x03);
    CHECK(!k.poll(c, 9000, r));
    k.cancel(1); // held for the iPhone keyboard: lets go of its own key only
    CHECK(k.poll(c, 9000, r) && r.keys[0] == 0 && r.mods == 0x01);
    k.edge(c, 1, true, 9000);
    CHECK(k.poll(c, 9000, r) && r.keys[0] == 0x04);
    k.edge(c, 1, false, 9001);
    CHECK(k.poll(c, 9001, r) && r.keys[0] == 0 && r.mods == 0x01);
}

static void testQueue() {
    ReportQueue q;
    for (int i = 0; i < 40; i++) q.push(Report{uint8_t(i), {}}); // drops the oldest
    CHECK(q.front().mods == 8);
    int n = 0;
    for (; !q.empty(); q.pop()) CHECK(q.front().mods == 8 + n++);
    CHECK(n == 32);
}

static void testChunks() {
    // The largest answer, over a link that is sometimes busy and, like the BLE
    // library, cuts every write at 23 bytes.
    uint8_t in[4 + CONFIG_MAX], out[sizeof(in)];
    for (size_t i = 0; i < sizeof(in); i++) in[i] = i;
    size_t got = 0;
    int calls = 0;
    CHECK(sendChunked(in, sizeof(in), 3, [&](const uint8_t *d, size_t n) {
        if (++calls % 3 == 0) return false;
        if (n > 23) n = 23;
        memcpy(out + got, d, n);
        got += n;
        return true;
    }));
    CHECK(got == sizeof(in) && !memcmp(in, out, got));
    calls = 0;
    CHECK(!sendChunked(in, 50, 3, [&](const uint8_t *, size_t) { calls++; return false; }));
    CHECK(calls == 3);
}

static void testHold() {
    Hold h;
    CHECK(!h.fired(9999, 2000));
    h.press(1000);
    CHECK(!h.fired(2999, 2000) && h.fired(3000, 2000) && !h.fired(9000, 2000)); // once
    h.press(10000);
    h.release();
    CHECK(!h.fired(13000, 2000));

    KeyPulse k;
    CHECK(k.next(0) == -1);
    k.start(1000);
    CHECK(k.next(1000) == 1 && k.next(1100) == 1); // busy: tried again
    k.sent(1100);
    CHECK(k.next(1149) == -1 && k.next(1150) == 0 && k.next(9000) == 0);
    k.sent(9000);
    CHECK(k.next(9999) == -1);
    k.start(20000);
    CHECK(k.next(20501) == -1); // press gave up, so no release either
}

int main() {
    testConfig();
    testParser();
    testDebounce();
    testKeyboard();
    testQueue();
    testChunks();
    testHold();
    puts("core tests: ok");
}
