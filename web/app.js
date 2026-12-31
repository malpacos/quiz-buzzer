"use strict";
const B = window.Buzzer;
const $ = (id) => document.getElementById(id);

// ------------------------------------------------------------ transports
// Each has send(bytes) and close(), and calls onData(bytes) / onClose().

async function openUsb(onData, onClose) {
  const device = await navigator.usb.requestDevice({ filters: [{ vendorId: 0x1209, productId: 0x0001 }] });
  await device.open();
  if (!device.configuration) await device.selectConfiguration(1);
  const itf = device.configuration.interfaces.find((i) => i.alternates[0].interfaceClass === 0xff);
  if (!itf) { await device.close(); throw new Error("This USB device is not a buzzer."); }
  const ep = (dir) => itf.alternates[0].endpoints.find((e) => e.direction === dir).endpointNumber;
  const n = itf.interfaceNumber;
  await device.claimInterface(n);
  const line = (value) => device.controlTransferOut({ requestType: "class", recipient: "interface", request: 0x22, value, index: n });
  await line(1);

  let open = true;
  const closed = () => { if (open) { open = false; navigator.usb.removeEventListener("disconnect", gone); onClose(); } };
  const gone = (e) => { if (e.device === device) closed(); };
  navigator.usb.addEventListener("disconnect", gone);
  (async () => {
    try {
      while (open) {
        const r = await device.transferIn(ep("in"), 64);
        if (r.data) onData(new Uint8Array(r.data.buffer, r.data.byteOffset, r.data.byteLength));
      }
    } catch { closed(); }
  })();
  return {
    send: (bytes) => device.transferOut(ep("out"), bytes),
    async close() { closed(); try { await line(0); await device.close(); } catch { /* already gone */ } },
  };
}

async function openBle(onData, onClose) {
  const uuid = (n) => `6e40000${n}-b5a3-f393-e0a9-e50e24dcca9e`; // Nordic UART service
  const device = await navigator.bluetooth.requestDevice({ filters: [{ services: [uuid(1)] }] });
  let open = true;
  const closed = () => { if (open) { open = false; onClose(); } };
  device.addEventListener("gattserverdisconnected", closed, { once: true });
  try {
    const service = await (await device.gatt.connect()).getPrimaryService(uuid(1));
    const rx = await service.getCharacteristic(uuid(2));
    const tx = await service.getCharacteristic(uuid(3));
    tx.addEventListener("characteristicvaluechanged", (e) => {
      const v = e.target.value;
      onData(new Uint8Array(v.buffer, v.byteOffset, v.byteLength));
    });
    await tx.startNotifications();
    return {
      async send(bytes) {
        for (let i = 0; i < bytes.length; i += 20) await rx.writeValueWithResponse(bytes.slice(i, i + 20));
      },
      async close() { device.gatt.disconnect(); closed(); },
    };
  } catch (e) { open = false; device.gatt.disconnect(); throw e; }
}

// ------------------------------------------------------------ link: one request at a time

let link = null, waiting = null, chain = Promise.resolve();

const reader = () => new B.FrameReader((cmd, status, data) => {
  if (!waiting || waiting.cmd !== cmd) return;
  const w = waiting;
  waiting = null;
  clearTimeout(w.timer);
  status ? w.reject(new Error(B.STATUS[status] || `Device error ${status}.`)) : w.resolve(data);
});

function request(cmd, payload) {
  const run = () => new Promise((resolve, reject) => {
    if (!link) return reject(new Error("Not connected."));
    const timer = setTimeout(() => { waiting = null; reject(new Error("The device did not answer.")); }, 5000);
    waiting = { cmd, resolve, reject, timer };
    link.send(B.encodeFrame(cmd, payload)).catch((e) => { clearTimeout(timer); waiting = null; reject(e); });
  });
  const result = chain.then(run);
  chain = result.catch(() => {});
  return result;
}

// ------------------------------------------------------------ editor

let config = null, savedCount = 0, poller = null, viaUsb = false, canEject = false;

function say(text, error = false) { $("status").textContent = text; $("status").className = error ? "error" : ""; }

function el(tag, props = {}, ...children) {
  const e = Object.assign(document.createElement(tag), props);
  e.append(...children);
  return e;
}

function cyclePin(pin) {
  const i = config.buttons.findIndex((b) => b.pin === pin);
  if (i >= 0) {
    config.buttons.splice(i, 1);
    config.grounds.push(pin);
  } else if (config.grounds.includes(pin)) {
    config.grounds = config.grounds.filter((p) => p !== pin);
  } else if (config.buttons.length < B.MAX_BUTTONS) {
    // Next free digit key: 1, 2, 3... which quiz software usually expects.
    const used = new Set(config.buttons.map((b) => b.key));
    let key = 0x1e;
    while (used.has(key) && key < 0x27) key++;
    config.buttons.push({ pin, mods: 0, key, mode: 0, eject: false });
  } else return say(`${B.MAX_BUTTONS} buttons is the maximum.`, true);
  savedCount = 0; // the lamps would no longer match the device
  render();
}

function pad(p) {
  if (typeof p === "string") return el("span", { className: "pad", textContent: p });
  const i = config.buttons.findIndex((b) => b.pin === p);
  const role = i >= 0 ? "button" : config.grounds.includes(p) ? "ground" : "";
  const label = i >= 0 ? `button ${i + 1}` : role || "unused";
  const e = el("button", { className: `pad ${role}`, textContent: B.pinName(p) + (i >= 0 ? ` #${i + 1}` : role ? " GND" : "") });
  e.dataset.pin = p;
  e.setAttribute("aria-label", `${B.pinName(p)}: ${label}`);
  e.onclick = () => { cyclePin(p); document.querySelector(`[data-pin="${p}"]`).focus(); };
  return e;
}

function keySelect(b) {
  const s = el("select", { ariaLabel: "Key" }, el("option", { value: 0, textContent: "No key" }));
  for (const [usage, label] of Object.values(B.KEYS)) s.append(el("option", { value: usage, textContent: label }));
  if (b.key && ![...s.options].some((o) => +o.value === b.key)) s.append(el("option", { value: b.key, textContent: `Key code ${b.key}` }));
  s.value = b.key;
  s.onchange = () => { b.key = +s.value; };
  return s;
}

function captureButton(b) {
  const e = el("button", { textContent: "Detect key" });
  let on = false;
  const stop = () => { on = false; e.textContent = "Detect key"; };
  e.onclick = () => { on = true; e.textContent = "Press a key"; };
  e.onblur = stop;
  e.onkeydown = (ev) => {
    if (!on) return;
    ev.preventDefault();
    const k = B.KEYS[ev.code];
    if (!k) return; // a modifier on its own: wait for the key
    b.key = k[0];
    b.mods = (ev.ctrlKey ? 1 : 0) | (ev.shiftKey ? 2 : 0) | (ev.altKey ? 4 : 0) | (ev.metaKey ? 8 : 0);
    stop();
    render();
  };
  e.onkeyup = (ev) => ev.preventDefault(); // Space must not click the button again
  return e;
}

function buttonRow(b, i) {
  const mods = el("div", { className: "mods" }, ...B.MODS.map(([bit, label]) => {
    const c = el("input", { type: "checkbox", checked: !!(b.mods & (bit | (bit << 4))) });
    c.onchange = () => { b.mods = (b.mods & ~(bit | (bit << 4))) | (c.checked ? bit : 0); };
    return el("label", {}, c, label);
  }));
  const mode = el("select", { ariaLabel: "Behaviour" },
    el("option", { value: 0, textContent: "One keystroke per press" }),
    el("option", { value: 1, textContent: "Hold while pressed" }));
  mode.value = b.mode;
  mode.onchange = () => { b.mode = +mode.value; };
  const eject = el("input", { type: "checkbox", className: "eject", checked: b.eject, disabled: !canEject });
  eject.onchange = () => { b.eject = eject.checked; };
  return el("div", { className: "item row" },
    el("span", { className: "lamp" }),
    el("span", { className: "title" }, `Button ${i + 1}`, el("small", { textContent: B.pinName(b.pin) })),
    keySelect(b), captureButton(b), mods, mode, el("label", { className: "check" }, eject, "Hold 2 s: iPhone keyboard"));
}

function render() {
  const cells = [el("div", { className: "usb", textContent: "USB" })];
  B.BOARD.left.forEach((p, i) => {
    const m = { 9: 0, 10: 1, 11: 2 }[i]; // the three inner pads sit at the far end
    cells.push(pad(p), m === undefined ? el("span") : pad(B.BOARD.middle[m]), pad(B.BOARD.right[i]));
  });
  $("board").replaceChildren(...cells);
  $("buttons").replaceChildren(...(config.buttons.length ? config.buttons.map(buttonRow)
    : [el("p", { textContent: "No buttons. Click a pin above to add one." })]));
  $("save").disabled = !config.buttons.length;
}

async function load() {
  const info = B.decodeInfo(await request(B.CMD.INFO));
  $("info").textContent = `${info.name}, firmware ${info.firmware}, ` +
    (info.usbPower ? "powered by USB" : `battery about ${info.percent}% (${(info.millivolts / 1000).toFixed(2)} V)`);
  if (!info.unlocked) throw new Error(B.STATUS[2]);
  config = B.decodeConfig(await request(B.CMD.GET_CONFIG));
  savedCount = config.buttons.length;
  $("name").value = config.name;
  $("sleep").value = config.sleepMinutes;
  $("debounce").value = config.debounceMs;
  $("output").value = config.output;
  const [major, minor] = info.firmware.split(".").map(Number);
  canEject = major > 1 || minor >= 3;
  const canOff = major > 1 || minor >= 5;
  if (!canOff) config.offOnHold = false; // it would reject the setting
  $("off").checked = config.offOnHold;
  $("off").disabled = !canOff;
  $("offHelp").textContent = canOff ? "Any configured button turns it on again."
    : `Needs firmware 1.5 or newer.${info.firmware === "1.4" ? " Firmware 1.4 always turns off." : ""} Update the firmware first.`;
  if (!canEject) config.buttons.forEach((b) => (b.eject = false)); // it would reject the setting
  $("ejectHelp").textContent = canEject
    ? "iPhone keyboard: hold the button for 2 seconds to show or hide the on-screen keyboard. Bluetooth only. The button's own key is typed first; choose \"No key\" to avoid that."
    : "The iPhone keyboard option needs firmware 1.3 or newer. Update the firmware first.";
  render();
  $("editor").hidden = false;
}

async function pollState() {
  if (link && savedCount) {
    try {
      const d = await request(B.CMD.STATE);
      const down = d[0] | (d[1] << 8);
      document.querySelectorAll(".lamp").forEach((l, i) => l.classList.toggle("on", i < savedCount && !!(down & (1 << i))));
    } catch (e) { if (link) say(e.message, true); }
  }
  if (link) poller = setTimeout(pollState, 150);
}

function disconnected() {
  link = null;
  clearTimeout(poller);
  if (waiting) { clearTimeout(waiting.timer); waiting.reject(new Error("Disconnected.")); waiting = null; }
  $("editor").hidden = $("disconnect").hidden = true;
  $("usb").hidden = $("ble").hidden = false;
  say("Disconnected.");
}

async function connect(open) {
  say("Connecting…");
  try {
    const r = reader();
    link = await open((d) => r.push(d), disconnected);
  } catch (e) {
    link = null;
    return say(e.name === "NotFoundError" ? "No device was chosen." : `Could not connect: ${e.message}`, true);
  }
  viaUsb = open === openUsb;
  $("usb").hidden = $("ble").hidden = true;
  $("disconnect").hidden = false;
  $("bootloader").hidden = false;
  try {
    await load();
    say("Connected.");
    pollState();
  } catch (e) {
    const l = link;
    if (l) await l.close();
    say(e.message, true);
  }
}

async function act(work, done) {
  document.querySelectorAll("footer button").forEach((b) => (b.disabled = true));
  try { await work(); say(done); } catch (e) { say(e.message, true); }
  document.querySelectorAll("footer button").forEach((b) => (b.disabled = false));
  if (config) $("save").disabled = !config.buttons.length;
}

$("usb").onclick = () => connect(openUsb);
$("ble").onclick = () => connect(openBle);
$("disconnect").onclick = () => link && link.close();

$("save").onclick = () => act(async () => {
  for (const id of ["name", "sleep", "debounce"]) if (!$(id).reportValidity()) throw new Error("Check the highlighted field.");
  const silent = config.buttons.findIndex((b) => !b.key && !b.mods && !b.eject);
  if (silent >= 0) throw new Error(`Button ${silent + 1} has no key.`);
  config.name = $("name").value.trim();
  config.sleepMinutes = +$("sleep").value;
  config.debounceMs = +$("debounce").value;
  config.output = +$("output").value;
  config.offOnHold = $("off").checked;
  await request(B.CMD.SET_CONFIG, B.encodeConfig(config));
  await load();
}, "Saved. A new name may show only after the computer pairs again.");

$("defaults").onclick = () => confirm("Replace all settings on the device with the defaults?") &&
  act(async () => { await request(B.CMD.DEFAULTS); await load(); }, "Defaults restored.");

$("forget").onclick = () => confirm("Forget all paired computers? Also remove the buzzer from each computer's Bluetooth settings.") &&
  act(() => request(B.CMD.FORGET_HOSTS), "Pairings removed.");

$("bootloader").onclick = () => confirm("Restart into the USB bootloader? A drive appears; copy firmware.uf2 to it." +
  (viaUsb ? "" : " The device needs a USB cable for this.")) &&
  act(() => request(B.CMD.BOOTLOADER), "Restarting into the bootloader.");

const missing = [];
if (!navigator.usb) { $("usb").disabled = true; missing.push("USB"); }
if (!navigator.bluetooth) { $("ble").disabled = true; missing.push("Bluetooth"); }
if (missing.length) say(`This browser cannot connect by ${missing.join(" or ")}. Use Chrome or Edge, on https or localhost.`, true);
