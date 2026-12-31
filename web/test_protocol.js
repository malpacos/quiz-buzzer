// Run: node web/test_protocol.js
const assert = require("node:assert");
const fs = require("node:fs");
const path = require("node:path");
const B = require("./protocol.js");

// Same configuration and bytes as in firmware/test/test_core.cpp.
const config = {
  output: 1, offOnHold: true, debounceMs: 8, sleepMinutes: 10, name: "Team Red", grounds: [9, 38],
  buttons: [
    { pin: 17, mods: 0, key: 0x2c, mode: 0, eject: false },
    { pin: 20, mods: 2, key: 4, mode: 1, eject: true },
    { pin: 47, mods: 1, key: 0, mode: 1, eject: false },
  ],
};
const test = fs.readFileSync(path.join(__dirname, "../firmware/test/test_core.cpp"), "utf8");
const hex = [.../hex = ([^;]*);/.exec(test)[1].matchAll(/"([^"]*)"/g)].map((m) => m[1]).join("");
assert.equal(Buffer.from(B.encodeConfig(config)).toString("hex"), hex);
assert.deepEqual(B.decodeConfig(B.encodeConfig(config)), config);
const from12 = B.encodeConfig(config);
from12[1] |= 2;
assert.equal(B.decodeConfig(from12).buttons[0].eject, true);
assert.throws(() => B.encodeConfig({ ...config, name: "x".repeat(17) }));

// The page must offer exactly the pins the firmware accepts.
const core = fs.readFileSync(path.join(__dirname, "../firmware/src/core.cpp"), "utf8");
const mask = /USABLE_PINS =([^;]*);/.exec(core)[1];
const num = (a, b) => a - b;
const fwPins = [...mask.matchAll(/bit\((\d+)\)/g)].map((m) => +m[1]).sort(num);
const webPins = [...B.BOARD.left, ...B.BOARD.right, ...B.BOARD.middle].filter(Number.isInteger).sort(num);
assert.deepEqual(webPins, fwPins);

// Frames survive being split and joined.
const got = [];
const reader = new B.FrameReader((cmd, status, data) => got.push([cmd, status, [...data]]));
for (const b of [0x00, 0xa5, 0x85, 3, 0, 0xa5, 1]) reader.push([b]);
reader.push([0xa5, 0x83, 1, 2, 0xa5, 0x84, 1, 0]);
assert.deepEqual(got, [[5, 0, [0xa5, 1]], [3, 2, []], [4, 0, []]]);

assert.equal(B.KEYS.Space[0], 0x2c);
assert.equal(B.KEYS.Digit0[0], 0x27);
assert.equal(B.KEYS.F24[0], 0x73);
assert.equal(B.KEYS.Numpad0[0], 0x62);
assert.equal(B.pinName(38), "P1.06");
console.log("protocol tests: ok");
