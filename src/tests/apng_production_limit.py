"""Opt-in Release acceptance check. Writes about 2 GiB to the local temp drive."""

import random
import struct
import subprocess
import sys
import tempfile
from pathlib import Path


def write_noise_gif(path):
    edge = 4096
    rng = random.Random(325)
    pixels = rng.randbytes(edge * edge)
    packed = bytearray()
    accumulator = bits = 0

    def emit(code):
        nonlocal accumulator, bits
        accumulator |= code << bits
        bits += 9
        while bits >= 8:
            packed.append(accumulator & 255)
            accumulator >>= 8
            bits -= 8

    # Keep the dictionary below the 10-bit boundary by clearing every 250 pixels.
    for start in range(0, len(pixels), 250):
        emit(256)
        for index in pixels[start:start + 250]:
            emit(index)
    emit(257)
    if bits:
        packed.append(accumulator & 255)

    with path.open("wb") as output:
        output.write(b"GIF89a" + struct.pack("<HHBBB", edge, edge, 0xF7, 0, 0))
        output.write(rng.randbytes(768))
        output.write(b"\x21\xf9\x04\x04" + struct.pack("<H", 1000) + b"\x00\x00")
        output.write(b"," + struct.pack("<HHHHB", 0, 0, edge, edge, 0) + b"\x08")
        for offset in range(0, len(packed), 255):
            block = packed[offset:offset + 255]
            output.write(bytes([len(block)]) + block)
        output.write(b"\x00\x3b")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="aldibas-production-apng-") as directory:
        fixture = Path(directory) / "noise.gif"
        write_noise_gif(fixture)
        print(f"Generated {fixture.stat().st_size} bytes of deterministic GIF fixture", flush=True)
        subprocess.run([sys.argv[1], "--apng-real-limit", str(fixture)], check=True)
