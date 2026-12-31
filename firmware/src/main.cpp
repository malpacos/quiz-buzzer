// Quiz buzzer firmware: BLE + USB keyboard, configured over WebUSB or Web Bluetooth.
#include <Adafruit_LittleFS.h>
#include <Adafruit_TinyUSB.h>
#include <Arduino.h>
#include <InternalFileSystem.h>
#include <bluefruit.h>

#include "core.h"

using namespace Adafruit_LittleFS_Namespace;

static constexpr uint8_t FW_MAJOR = 1, FW_MINOR = 6;
static constexpr uint32_t EJECT_HOLD_MS = 2000;
static constexpr uint32_t CONFIG_HOLD_MS = 5000;        // hold button 1 this long...
static constexpr uint32_t OFF_HOLD_MS = 10000;          // hold button 1: turn off
static_assert(EJECT_HOLD_MS < CONFIG_HOLD_MS && CONFIG_HOLD_MS < OFF_HOLD_MS, "holds overlap");
// Consumer page "AL Keyboard Layout". Apple's Accessory Design Guidelines, table
// 14-3, name it "Toggle Onscreen Keyboard"; Eject (0xB8) is not in that table.
static constexpr uint16_t USAGE_TOGGLE_KEYBOARD = 0x1AE;
static constexpr uint32_t CONFIG_WINDOW_MS = 3 * 60000; // ...to allow Bluetooth configuration
static const char CONFIG_FILE[] = "/buzzer.cfg";
static const char CONFIG_TMP[] = "/buzzer.tmp";

static Config config;
static Debouncer debouncers[MAX_BUTTONS];
static Hold configHold, offHold; // on button 1
static Hold ejectHolds[MAX_BUTTONS];
static uint32_t lastActivity = 0;
static Keyboard keyboard;
static ReportQueue reports;

static bool configWindow = false;
static uint32_t configWindowStart = 0;

static const uint8_t hidDescriptor[] = {TUD_HID_REPORT_DESC_KEYBOARD()};
static Adafruit_USBD_HID usbHid;
static Adafruit_USBD_WebUSB usbWeb;
static FrameParser usbParser, bleParser;

// Tells which connections listen for key reports; a configuration page does not.
class BleKeyboard : public BLEHidAdafruit {
public:
    bool subscribed(uint16_t conn) {
        if (isBootMode()) return _chr_boot_keyboard_input && _chr_boot_keyboard_input->notifyEnabled(conn);
        return _chr_inputs[0].notifyEnabled(conn);
    }
    bool consumerSubscribed(uint16_t conn) { return _chr_inputs[1].notifyEnabled(conn); }
};

static BLEDis bleDis;
static BLEBas bleBattery;
static BleKeyboard bleHid;
static BLEUart bleUart(256);
static volatile uint16_t bleConfigConn = BLE_CONN_HANDLE_INVALID;

// ---------------------------------------------------------------- storage

static bool loadConfig() {
    File f(InternalFS);
    if (!f.open(CONFIG_FILE, FILE_O_READ)) return false;
    uint8_t buf[CONFIG_MAX];
    int n = f.read(buf, sizeof(buf));
    f.close();
    return n > 0 && decodeConfig(buf, n, config);
}

static bool saveConfig(const Config &c) {
    uint8_t buf[CONFIG_MAX];
    size_t n = encodeConfig(c, buf);
    InternalFS.remove(CONFIG_TMP);
    File f(InternalFS);
    if (!f.open(CONFIG_TMP, FILE_O_WRITE)) return false;
    bool ok = f.write(buf, n) == n;
    f.close();
    // rename replaces the old file, so losing power never leaves half a config
    return ok && InternalFS.rename(CONFIG_TMP, CONFIG_FILE);
}

// ---------------------------------------------------------------- pins

static void releasePins() {
    for (uint8_t pin = 0; pin < 48; pin++)
        if (pinUsable(pin)) nrf_gpio_cfg_default(pin);
}

static bool rawDown(size_t i) { return digitalRead(config.buttons[i].pin) == LOW; }

static void holdButton1(bool down, uint32_t now) {
    if (down) {
        configHold.press(now);
        offHold.press(now);
    } else {
        configHold.release();
        offHold.release();
    }
}

static void setupPins() {
    for (uint8_t pin = 0; pin < 48; pin++) {
        if (config.grounds >> pin & 1) {
            pinMode(pin, OUTPUT);
            digitalWrite(pin, LOW);
        }
    }
    for (size_t i = 0; i < config.count; i++) pinMode(config.buttons[i].pin, INPUT_PULLUP);
    delay(2);
    // A button that is already down (the wake-up press) is not a new press.
    for (size_t i = 0; i < config.count; i++) debouncers[i].reset(rawDown(i), millis());
    // It still counts for the long holds, but must not toggle a keyboard.
    for (Hold &h : ejectHolds) h.release();
    holdButton1(debouncers[0].down(), millis());
}

// ---------------------------------------------------------------- output

static bool usbActive() { return TinyUSBDevice.mounted(); }

static bool useUsb() { return config.output == OUTPUT_AUTO && usbActive() && !TinyUSBDevice.suspended(); }

static bool sendBle(const Report &r) {
    uint16_t handles[BLE_MAX_CONNECTION];
    uint8_t n = Bluefruit.getConnectedHandles(handles, BLE_MAX_CONNECTION);
    bool busy = false;
    for (uint8_t i = 0; i < n; i++) {
        BLEConnection *conn = Bluefruit.Connection(handles[i]);
        if (!conn || !conn->secured() || !bleHid.subscribed(handles[i])) continue;
        hid_keyboard_report_t hid = {};
        hid.modifier = r.mods;
        memcpy(hid.keycode, r.keys, sizeof(hid.keycode));
        if (!bleHid.keyboardReport(handles[i], &hid)) busy = true;
    }
    return !busy;
}

static void pumpReports() {
    static uint32_t headSince = 0;
    if (reports.empty()) {
        headSince = millis();
        return;
    }
    bool sent;
    if (useUsb()) {
        if (!usbHid.ready()) sent = false;
        else {
            Report r = reports.front();
            sent = usbHid.keyboardReport(0, r.mods, r.keys);
        }
    } else {
        sent = sendBle(reports.front());
    }
    // Give up on a report nobody takes: a late buzz is worse than none.
    if (sent || millis() - headSince > 500) {
        reports.pop();
        headSince = millis();
    }
}

static void releaseAllKeys() {
    keyboard.reset();
    reports.push(Report{});
}

static bool sendConsumer(uint16_t usage) {
    uint16_t handles[BLE_MAX_CONNECTION];
    uint8_t n = Bluefruit.getConnectedHandles(handles, BLE_MAX_CONNECTION);
    bool busy = false;
    for (uint8_t i = 0; i < n; i++) {
        BLEConnection *conn = Bluefruit.Connection(handles[i]);
        if (!conn || !conn->secured() || !bleHid.consumerSubscribed(handles[i])) continue;
        if (!bleHid.consumerReport(handles[i], usage)) busy = true;
    }
    return !busy;
}

static KeyPulse eject;

static void pumpEject() {
    uint32_t now = millis();
    int step = eject.next(now);
    if (step >= 0 && sendConsumer(step ? USAGE_TOGGLE_KEYBOARD : 0)) eject.sent(now);
}

// ---------------------------------------------------------------- bluetooth

static const char *deviceName() {
    static char name[NAME_LEN + 1];
    if (config.name[0]) memcpy(name, config.name, sizeof(name));
    else snprintf(name, sizeof(name), "Buzzer %04X", (unsigned)(NRF_FICR->DEVICEADDR[0] & 0xFFFF));
    return name;
}

static void startAdvertising() {
    Bluefruit.Advertising.stop();
    Bluefruit.setName(deviceName());
    Bluefruit.Advertising.clearData();
    Bluefruit.ScanResponse.clearData();
    Bluefruit.Advertising.addFlags(BLE_GAP_ADV_FLAGS_LE_ONLY_GENERAL_DISC_MODE);
    Bluefruit.Advertising.addAppearance(BLE_APPEARANCE_HID_KEYBOARD);
    Bluefruit.Advertising.addService(bleHid);
    Bluefruit.Advertising.addName();
    Bluefruit.ScanResponse.addService(bleUart);
    Bluefruit.Advertising.setIntervalMS(20, 150);
    Bluefruit.Advertising.setFastTimeout(30);
    Bluefruit.Advertising.start(0);
}

static void onConnect(uint16_t handle) {
    BLEConnection *conn = Bluefruit.Connection(handle);
    // 15 ms interval; may skip up to 30 idle events, but a press goes out at the next one.
    if (conn) conn->requestConnectionParameter(12, 30, 400);
}

static void onDisconnect(uint16_t handle, uint8_t) {
    if (handle == bleConfigConn) bleConfigConn = BLE_CONN_HANDLE_INVALID;
}

static void setupBluetooth() {
    Bluefruit.autoConnLed(false);
    Bluefruit.begin(2, 0); // keyboard host + configuration page
    Bluefruit.setTxPower(4);
    Bluefruit.setAppearance(BLE_APPEARANCE_HID_KEYBOARD);
    Bluefruit.Periph.setConnInterval(9, 12);
    Bluefruit.Periph.setConnSlaveLatency(30);
    Bluefruit.Periph.setConnSupervisionTimeout(400);
    Bluefruit.Periph.setConnectCallback(onConnect);
    Bluefruit.Periph.setDisconnectCallback(onDisconnect);

    bleDis.setManufacturer("DIY");
    bleDis.setModel("Quiz Buzzer");
    bleDis.begin();
    bleBattery.begin();
    bleHid.begin();
    bleUart.begin();
    bleUart.setRxCallback([](uint16_t handle) { bleConfigConn = handle; });

    Bluefruit.Advertising.restartOnDisconnect(false); // updateAdvertising() decides
    startAdvertising();
}

// Visible when no host is connected, and to a second device (the configuration
// page) while the configuration window is open.
static void updateAdvertising() {
    static uint32_t last = 0;
    if (millis() - last < 200) return;
    last = millis();
    bool want = Bluefruit.connected() < (configWindow ? 2 : 1);
    if (want == Bluefruit.Advertising.isRunning()) return;
    if (want) startAdvertising();
    else Bluefruit.Advertising.stop();
}

// ---------------------------------------------------------------- battery

static bool usbPowered() { return NRF_POWER->USBREGSTATUS & POWER_USBREGSTATUS_VBUSDETECT_Msk; }

static uint16_t batteryMv() {
    // The battery feeds VDDH, which the chip can measure without extra parts.
    analogReference(AR_INTERNAL); // 3.6 V full scale
    analogReadResolution(12);
    return analogReadVDDHDIV5() * 5UL * 3600 / 4096;
}

static uint8_t batteryPercent(uint16_t mv) {
    if (mv >= 4150) return 100;
    if (mv <= 3300) return 0;
    if (mv < 3650) return (mv - 3300) * 15 / 350;
    return 15 + (mv - 3650) * 85UL / 500;
}

static void updateBattery() {
    static uint32_t last = 0;
    static bool first = true;
    if (!first && millis() - last < 60000) return;
    first = false;
    last = millis();
    if (!usbPowered()) bleBattery.notify(batteryPercent(batteryMv()));
}

// ---------------------------------------------------------------- configuration

static void applyConfig(const Config &c) {
    releaseAllKeys();
    releasePins();
    config = c;
    setupPins();
    Bluefruit.setName(deviceName());
    if (Bluefruit.Advertising.isRunning()) startAdvertising();
}

// Fills `out` with status + data, returns its length.
static size_t handleCommand(const FrameParser &f, bool overUsb, uint8_t *out) {
    // Over the air, holding the button proves that you have the device in hand.
    if (!overUsb && !configWindow && f.cmd != CMD_INFO) {
        out[0] = ST_LOCKED;
        return 1;
    }
    if (!overUsb && configWindow) configWindowStart = millis(); // stays open while in use
    out[0] = ST_OK;
    switch (f.cmd) {
    case CMD_INFO: {
        uint16_t mv = batteryMv();
        out[1] = FW_MAJOR;
        out[2] = FW_MINOR;
        out[3] = CONFIG_VERSION;
        out[4] = mv;
        out[5] = mv >> 8;
        out[6] = batteryPercent(mv);
        out[7] = (usbPowered() ? 1 : 0) | (overUsb || configWindow ? 2 : 0);
        const char *name = deviceName();
        size_t n = strlen(name);
        memcpy(out + 8, name, n);
        return 8 + n;
    }
    case CMD_GET_CONFIG:
        return 1 + encodeConfig(config, out + 1);
    case CMD_SET_CONFIG: {
        Config c;
        if (!decodeConfig(f.payload, f.len, c)) out[0] = ST_INVALID;
        else if (!saveConfig(c)) out[0] = ST_STORAGE;
        else applyConfig(c);
        return 1;
    }
    case CMD_DEFAULTS:
        if (saveConfig(defaultConfig())) applyConfig(defaultConfig());
        else out[0] = ST_STORAGE;
        return 1;
    case CMD_STATE: {
        uint16_t down = 0;
        for (size_t i = 0; i < config.count; i++) down |= debouncers[i].down() << i;
        out[1] = down;
        out[2] = down >> 8;
        return 3;
    }
    case CMD_FORGET_HOSTS:
        Bluefruit.Periph.clearBonds();
        return 1;
    case CMD_BOOTLOADER:
        return 1; // the reset happens after the answer is out
    default:
        out[0] = ST_UNKNOWN;
        return 1;
    }
}

static void answer(const FrameParser &f, bool overUsb) {
    lastActivity = millis();
    uint8_t frame[3 + 1 + CONFIG_MAX];
    size_t n = handleCommand(f, overUsb, frame + 3);
    frame[0] = FRAME_START;
    frame[1] = f.cmd | 0x80;
    frame[2] = n;
    if (overUsb) {
        usbWeb.write(frame, n + 3);
        usbWeb.flush();
    } else {
        uint16_t conn = bleConfigConn;
        sendChunked(frame, n + 3, 20, [conn](const uint8_t *data, size_t len) {
            if (bleUart.write(conn, data, len) == len) return true;
            delay(5);
            return false;
        });
    }
    if (f.cmd == CMD_BOOTLOADER && frame[3] == ST_OK) {
        delay(200);
        enterUf2Dfu();
    }
}

static void pollConfigLinks() {
    while (usbWeb.available())
        if (usbParser.feed(usbWeb.read(), millis())) answer(usbParser, true);
    while (bleUart.available())
        if (bleParser.feed(bleUart.read(), millis())) answer(bleParser, false);
}

static void openConfigWindow() {
    configWindow = true;
    configWindowStart = millis();
    releaseAllKeys();
}

// ---------------------------------------------------------------- main

static void pollButtons() {
    uint32_t now = millis();
    for (size_t i = 0; i < config.count; i++) {
        if (!debouncers[i].update(rawDown(i), now, config.debounceMs)) continue;
        bool down = debouncers[i].down();
        lastActivity = now;
        if (i == 0) holdButton1(down, now);
        if (down) ejectHolds[i].press(now);
        else ejectHolds[i].release();
        if (down && TinyUSBDevice.suspended()) TinyUSBDevice.remoteWakeup();
        keyboard.edge(config, i, down, now);
    }
    for (size_t i = 0; i < config.count; i++) {
        if (!ejectHolds[i].fired(now, EJECT_HOLD_MS) || !config.buttons[i].ejectOnHold || useUsb()) continue;
        keyboard.cancel(i);
        eject.start(now);
    }
    if (configHold.fired(now, CONFIG_HOLD_MS)) openConfigWindow();
    Report r;
    if (keyboard.poll(config, now, r)) reports.push(r);
}

static void updateLed() {
    uint32_t t = millis();
    bool on;
    if (configWindow) on = t % 250 < 125;                  // configuration allowed
    else if (Bluefruit.connected() || usbActive()) on = false;
    else on = t % 2000 < 40;                               // looking for a host
    digitalWrite(PIN_LED1, on ? HIGH : LOW);
}

static bool anyDown() {
    for (size_t i = 0; i < config.count; i++)
        if (rawDown(i)) return true;
    return false;
}

// System OFF: about a microamp, RAM is lost. A press resets the chip.
static void sleepNow(bool waitForRelease) {
    digitalWrite(PIN_LED1, LOW);
    Bluefruit.Advertising.stop();
    uint16_t handles[BLE_MAX_CONNECTION];
    uint8_t n = Bluefruit.getConnectedHandles(handles, BLE_MAX_CONNECTION);
    for (uint8_t i = 0; i < n; i++) Bluefruit.disconnect(handles[i]);
    for (int i = 0; i < 100 && Bluefruit.connected(); i++) delay(10);

    if (waitForRelease) {
        // The button that turned it off is still down, and letting go must not
        // wake it. Sleep after 100 quiet ms; stop waiting if something is stuck.
        TinyUSBDevice.detach();
        uint32_t start = millis(), quietSince = start;
        while (millis() - quietSince < 100 && millis() - start < 60000) {
            if (anyDown()) quietSince = millis();
            delay(5);
        }
    }

    // Ground pins keep driving low in System OFF, so buttons on them wake it too.
    for (size_t i = 0; i < config.count; i++) {
        // A stuck button would wake it at once; wait for its release instead.
        auto sense = rawDown(i) ? NRF_GPIO_PIN_SENSE_HIGH : NRF_GPIO_PIN_SENSE_LOW;
        nrf_gpio_cfg_sense_input(config.buttons[i].pin, NRF_GPIO_PIN_PULLUP, sense);
    }
    sd_power_system_off();
    NVIC_SystemReset(); // not reached
}

void setup() {
    // USB first, so that all interfaces are there when the host enumerates.
    TinyUSBDevice.setID(0x1209, 0x0001); // pid.codes test ID, for private use only
    TinyUSBDevice.setManufacturerDescriptor("DIY");
    TinyUSBDevice.setProductDescriptor("Quiz Buzzer");
    usbHid.setBootProtocol(HID_ITF_PROTOCOL_KEYBOARD);
    usbHid.setPollInterval(1);
    usbHid.setReportDescriptor(hidDescriptor, sizeof(hidDescriptor));
    usbHid.begin();
    usbWeb.begin();
    if (TinyUSBDevice.mounted()) { // already enumerated without our interfaces
        TinyUSBDevice.detach();
        delay(10);
        TinyUSBDevice.attach();
    }

    InternalFS.begin();
    if (!loadConfig()) config = defaultConfig();
    setupPins();
    setupBluetooth();
    lastActivity = millis();
}

void loop() {
    pollButtons();
    pumpReports();
    pumpEject();
    pollConfigLinks();
    updateAdvertising();
    updateBattery();
    updateLed();

    uint32_t now = millis();
    if (configWindow && now - configWindowStart >= CONFIG_WINDOW_MS) configWindow = false;
    if (config.sleepMinutes && !configWindow && !usbActive() &&
        now - lastActivity >= config.sleepMinutes * 60000UL)
        sleepNow(false);
    if (config.offOnHold && offHold.fired(now, OFF_HOLD_MS)) sleepNow(true);
    delay(1);
}
