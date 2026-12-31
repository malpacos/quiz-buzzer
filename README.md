# Quiz buzzer

A 54 mm quiz button built on one mechanical keyboard switch. Each buzzer is its own
Bluetooth keyboard: pair several with one computer and give each a different key.
It also works over USB, and more buttons can be wired to one buzzer.

![Case: assembled, cut in half, electronics on the cover, body from below](docs/case.png)

> **Status:** the firmware compiles, the logic and the configurator pass their tests, and the
> 3D model passes a collision check. It has not yet been printed or run on a real board.
> Print the cap and body first and check the fit.

## Parts for one buzzer

| Part | Notes |
|---|---|
| nRF52840 SuperMini, or nice!nano | about 33.4 × 18 mm; measure yours, clones vary |
| 301230 LiPo, 3 × 12 × 30 mm | must have a protection circuit; read the warning below |
| MX-compatible switch | plate-mounted (snaps into a 14 mm hole) |
| 2 × M2.5×8 screws | cover; pan head up to 5 mm wide |
| 1 × M2×8 screw (M2×6 also works) | holds the clamp for board and battery |
| 4 × 8 mm rubber feet | recommended, stops it sliding |
| Thin wire; optionally a 2.5–3 mm zip tie | zip tie is the strain relief for external cables |

**Battery warning.** The SuperMini charges at 100 mA. A 301230 cell holds only about 80 mAh, and
such cells are commonly rated for 1C (80 mA) at most, often with 0.5C recommended. Check your
cell's datasheet. If it does not allow 100 mA, replace the board's charge-current resistor
(for a TP4054 charger, current in mA = 1000 / kΩ, so 20 kΩ gives 50 mA) or use a cell that
does. **Never bridge the "boost" jumper**: it raises charging to 300 mA. Check polarity before
soldering; there is no standard for battery wire colours.

## Print

Ready-made files are in [`case/stl`](case/stl), already in print orientation.

| File | Supports |
|---|---|
| `cap.stl` | none |
| `body.stl` | yes, "on build plate only": under the switch plate, 9 mm tall |
| `cover.stl` | none |
| `clamp.stl` | none |
| `body_satellite.stl`, `cover_satellite.stl` | as above; only for a wired button without electronics |

PETG or PLA, 0.2 mm layers, 3 or more walls. The finished buzzer is 60 mm wide and 37.5 mm high;
54 mm is the moving cap.

The cap lands on the body after 3.4 mm, before the switch bottoms out, so a hard slap loads the
case and not the switch. To adjust the fit, edit the values at the top of
[`case/buzzer.scad`](case/buzzer.scad) in OpenSCAD, then run `case/build.sh`:

- cap too tight or loose on the switch: `stem_w`, `stem_t`
- cap rubs on the body: `cap_gap`
- your board or battery differs: `pcb_*`, `bat_*`

## Wire and assemble

1. Before closing the case, flash the firmware (next section) and test it.
2. Solder one switch leg to **P0.17** (marked 017) and the other to the **GND** pad next to it.
   The switch has no polarity.
3. Solder the battery to **B+** and **B−/GND**.
4. Lay the battery in the cover and put the board on top, components up, with the USB connector
   at the edge of the cover. Push the clamp's tongue into the hook and fix the other end with the
   M2 screw. Snug is enough: the battery must not be squeezed. Lead wires inwards, not under the
   clamp's feet.
5. Snap the switch into the body from above, close the cover with the two M2.5×8 screws and
   press on the cap.

There is no power switch; the buzzer sleeps by itself. A 10-second hold can turn it off if you
enable that in the configurator.

### More buttons on one buzzer (optional)

Wire each extra button between any free pin and ground. The cable leaves through the slot
opposite the USB port: lay it in before closing the cover and tie it to the bridge on the cover.
When the GND pads run out, the configurator can turn any free pin into a ground.

## Flash

1. Connect USB and briefly short **RST** to **GND** twice within half a second. A drive appears.
2. Copy [`firmware/quiz-buzzer.uf2`](firmware/quiz-buzzer.uf2) to it.

For later updates press **Update firmware** in the configurator; the case stays closed.
The bootloader must contain SoftDevice S140 6.1.1, as SuperMini boards normally do
(`INFO_UF2.TXT` on the drive shows it).

To build it yourself, install [PlatformIO](https://platformio.org) and run `pio run -d firmware`.
The result is `firmware/.pio/build/supermini/firmware.uf2`.

## Use

Pair it like any Bluetooth keyboard; it is called `Buzzer` plus four characters.
By default it types **Space**, once per press.

- **Sleep:** after 10 minutes without a press. It stays awake while plugged into a computer.
- **Wake:** press any configured button. That first press only wakes it and is not sent as a key;
  reconnecting should take a few seconds. Have everybody press once before a round.
- **iPhone keyboard** (optional, off by default): iPhones may hide the on-screen keyboard while the
  buzzer is connected. Turn the option on for any button in the configurator, then hold that button
  for 2 seconds to show or hide it. The button's own key is typed first, unless it is set to
  "No key". Works over Bluetooth only.
- **Turn off** (optional, off by default): turn the option on in the configurator, then hold
  button 1 for 10 seconds. The LED blinks fast after 5 seconds and goes dark at
  10; then let go. Any configured button turns it on again.
- **LED** (visible through the USB opening): short flash every 2 s = waiting for a computer;
  fast blinking = Bluetooth setup is open.

SuperMini boards made before April 2024 are reported to draw about 0.7 mA even when asleep, which
empties this battery in about five days.

## Configure

Open **<https://malpacos.github.io/quiz-buzzer/>** in Chrome or Edge.

To use it offline, open [`web/index.html`](web/index.html) from your computer. If the browser refuses
because it is a local file, run `python3 -m http.server -d web` and open <http://localhost:8000>.
After changing anything in `web/`, run the *publish configurator* workflow to update the online page.

- **USB (WebUSB):** plug in and connect. If Linux says "Access denied", copy
  [`firmware/70-quiz-buzzer.rules`](firmware/70-quiz-buzzer.rules) to `/etc/udev/rules.d/`, run
  `sudo udevadm control --reload-rules`, and replug the buzzer.
- **Bluetooth (Web Bluetooth):** hold button 1 for 5 seconds until the LED blinks fast, let go, then
  connect within 3 minutes. Firmware before 1.4 needs 10 seconds. The hold keeps strangers in the room from changing your buzzers.
  If a computer that already uses the buzzer as a keyboard does not list it, use an Android
  phone or another computer. Safari, Firefox and iPhones do not support this.

You can set the name, sleep time, debounce, output, the pins for buttons and grounds, and for
each button its key, modifiers, and whether it types once or is held.

<img src="docs/configurator.png" alt="Configurator" width="500">

## Development

```
case/       OpenSCAD model, STL files, build and collision check
firmware/   PlatformIO project; src/core.* is the hardware-independent logic
web/        configurator, no build step or dependencies
```

Tests:

```bash
g++ -std=c++11 -Ifirmware/src firmware/test/test_core.cpp firmware/src/core.cpp -o /tmp/t && /tmp/t
```

```bash
node web/test_protocol.js
```

The USB ID 1209:0001 is a pid.codes test ID: fine for private use, get your own before
distributing devices.

Hardware details come from the
[nrfmicro wiki](https://github.com/joric/nrfmicro/wiki/Alternatives#supermini-nrf52840) and the
[nice!nano pinout](https://nicekeyboards.com/docs/nice-nano/pinout-schematic).
