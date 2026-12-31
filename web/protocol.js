// Wire format shared with firmware/src/core.h. Works in the browser and in Node (tests).
(function (root) {
  "use strict";

  const CMD = { INFO: 1, GET_CONFIG: 2, SET_CONFIG: 3, DEFAULTS: 4, STATE: 5, FORGET_HOSTS: 6, BOOTLOADER: 7 };
  const STATUS = [
    "OK",
    "The device rejected these settings.",
    "Locked. Hold button 1 until the LED blinks fast (about 5 seconds), let go, then try again.",
    "The device could not store the settings.",
    "This firmware does not know that command.",
  ];
  const HEADER = 27, NAME_LEN = 16, MAX_BUTTONS = 16;

  // Pads as seen from the component side, USB connector at the top.
  const BOARD = {
    left: [6, 8, "GND", "GND", 17, 20, 22, 24, 32, 11, 36, 38],
    right: ["B+", "GND", "RST", "VCC", 31, 29, 2, 47, 45, 43, 10, 9],
    middle: [33, 34, 39],
  };
  const pinName = (p) => `P${p >> 5}.${String(p & 31).padStart(2, "0")}`;

  function encodeConfig(c) {
    const name = new TextEncoder().encode(c.name);
    if (name.length > NAME_LEN) throw new Error(`The name is too long (${NAME_LEN} bytes at most).`);
    const out = new Uint8Array(HEADER + c.buttons.length * 4);
    out.set([1, c.output | (c.offOnHold ? 4 : 0), c.debounceMs, c.sleepMinutes]);
    out.set(name, 4);
    for (const p of c.grounds) out[20 + (p >> 3)] |= 1 << (p & 7);
    out[26] = c.buttons.length;
    c.buttons.forEach((b, i) => out.set([b.pin, b.mods, b.key, b.mode | (b.eject ? 2 : 0)], HEADER + i * 4));
    return out;
  }

  function decodeConfig(d) {
    if (d.length < HEADER || d[0] !== 1) throw new Error("Unknown configuration format. Update this page or the firmware.");
    const grounds = [];
    for (let p = 0; p < 48; p++) if (d[20 + (p >> 3)] & (1 << (p & 7))) grounds.push(p);
    const buttons = [];
    for (let i = 0; i < d[26]; i++) {
      const [pin, mods, key, mode] = d.slice(HEADER + i * 4, HEADER + i * 4 + 4);
      // Firmware 1.2 had one option for button 1, stored in byte 1.
      const eject = !!(mode & 2) || (i === 0 && !!(d[1] & 2));
      buttons.push({ pin, mods, key, mode: mode & 1, eject });
    }
    const raw = d.slice(4, 4 + NAME_LEN);
    const end = raw.indexOf(0);
    return {
      output: d[1] & 1, offOnHold: !!(d[1] & 4), debounceMs: d[2], sleepMinutes: d[3],
      name: new TextDecoder().decode(end < 0 ? raw : raw.slice(0, end)),
      grounds, buttons,
    };
  }

  function decodeInfo(d) {
    return {
      firmware: `${d[0]}.${d[1]}`, configVersion: d[2], millivolts: d[3] | (d[4] << 8), percent: d[5],
      usbPower: !!(d[6] & 1), unlocked: !!(d[6] & 2), name: new TextDecoder().decode(d.slice(7)),
    };
  }

  const encodeFrame = (cmd, payload = []) => Uint8Array.from([0xa5, cmd, payload.length, ...payload]);

  // Collects received bytes and calls onFrame(cmd, status, data) per response.
  class FrameReader {
    constructor(onFrame) { this.onFrame = onFrame; this.buf = []; }
    push(bytes) {
      this.buf.push(...bytes);
      for (;;) {
        while (this.buf.length && this.buf[0] !== 0xa5) this.buf.shift();
        if (this.buf.length < 3 || this.buf.length < 3 + this.buf[2]) return;
        const f = this.buf.splice(0, 3 + this.buf[2]);
        if (f[2]) this.onFrame(f[1] & 0x7f, f[3], Uint8Array.from(f.slice(4)));
      }
    }
  }

  // KeyboardEvent.code -> [HID usage, label]
  const KEYS = {};
  const add = (code, usage, label) => { KEYS[code] = [usage, label]; };
  for (let i = 0; i < 26; i++) { const l = String.fromCharCode(65 + i); add("Key" + l, 4 + i, l); }
  for (let i = 1; i <= 10; i++) add("Digit" + (i % 10), 0x1d + i, String(i % 10));
  add("Space", 0x2c, "Space"); add("Enter", 0x28, "Enter"); add("Escape", 0x29, "Esc");
  add("Backspace", 0x2a, "Backspace"); add("Tab", 0x2b, "Tab");
  add("Minus", 0x2d, "-"); add("Equal", 0x2e, "="); add("BracketLeft", 0x2f, "["); add("BracketRight", 0x30, "]");
  add("Backslash", 0x31, "\\"); add("Semicolon", 0x33, ";"); add("Quote", 0x34, "'"); add("Backquote", 0x35, "`");
  add("Comma", 0x36, ","); add("Period", 0x37, "."); add("Slash", 0x38, "/"); add("CapsLock", 0x39, "Caps Lock");
  for (let i = 1; i <= 12; i++) add("F" + i, 0x39 + i, "F" + i);
  for (let i = 13; i <= 24; i++) add("F" + i, 0x68 + i - 13, "F" + i);
  add("PrintScreen", 0x46, "Print Screen"); add("ScrollLock", 0x47, "Scroll Lock"); add("Pause", 0x48, "Pause");
  add("Insert", 0x49, "Insert"); add("Home", 0x4a, "Home"); add("PageUp", 0x4b, "Page Up");
  add("Delete", 0x4c, "Delete"); add("End", 0x4d, "End"); add("PageDown", 0x4e, "Page Down");
  add("ArrowRight", 0x4f, "Right arrow"); add("ArrowLeft", 0x50, "Left arrow");
  add("ArrowDown", 0x51, "Down arrow"); add("ArrowUp", 0x52, "Up arrow");
  add("NumpadDivide", 0x54, "Num /"); add("NumpadMultiply", 0x55, "Num *"); add("NumpadSubtract", 0x56, "Num -");
  add("NumpadAdd", 0x57, "Num +"); add("NumpadEnter", 0x58, "Num Enter");
  for (let i = 1; i <= 10; i++) add("Numpad" + (i % 10), 0x58 + i, "Num " + (i % 10));
  add("NumpadDecimal", 0x63, "Num ."); add("IntlBackslash", 0x64, "Intl \\");

  const MODS = [[1, "Ctrl"], [2, "Shift"], [4, "Alt"], [8, "Win/Cmd"]];

  const api = { CMD, STATUS, BOARD, MAX_BUTTONS, NAME_LEN, KEYS, MODS, pinName, encodeConfig, decodeConfig, decodeInfo, encodeFrame, FrameReader };
  if (typeof module !== "undefined") module.exports = api;
  else root.Buzzer = api;
})(this);
