# Post-build step: wrap firmware.hex into firmware.uf2 for drag-and-drop flashing.
import os
import struct

Import("env")  # noqa: F821  (provided by PlatformIO)

FAMILY_NRF52840 = 0xADA52840
PAGE = 256


def read_hex(path):
    data, base = {}, 0
    with open(path) as f:
        for line in f:
            rec = bytes.fromhex(line.strip()[1:])
            count, addr, kind = rec[0], rec[1] << 8 | rec[2], rec[3]
            payload = rec[4:4 + count]
            if kind == 0:
                for i, b in enumerate(payload):
                    data[base + addr + i] = b
            elif kind == 2:
                base = int.from_bytes(payload, "big") << 4
            elif kind == 4:
                base = int.from_bytes(payload, "big") << 16
    return data


def make_uf2(source, target, env):
    hex_path = str(target[0])
    data = read_hex(hex_path)
    pages = sorted({a // PAGE for a in data})
    out = bytearray()
    for i, page in enumerate(pages):
        chunk = bytes(data.get(page * PAGE + o, 0xFF) for o in range(PAGE))
        out += struct.pack("<8I", 0x0A324655, 0x9E5D5157, 0x2000, page * PAGE,
                           PAGE, i, len(pages), FAMILY_NRF52840)
        out += chunk.ljust(476, b"\0") + struct.pack("<I", 0x0AB16F30)
    uf2_path = os.path.splitext(hex_path)[0] + ".uf2"
    with open(uf2_path, "wb") as f:
        f.write(out)
    print("UF2: %s (%d bytes, starts at 0x%X)" % (uf2_path, len(out), pages[0] * PAGE))


env.AddPostAction("$BUILD_DIR/${PROGNAME}.hex", make_uf2)  # noqa: F821
