"""APNG rejection across PNG pixel types and the production drop/save workflow."""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import zlib
from png_roundtrip import chunk, decode


def fixture(depth, color, animated):
    channels = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[color]
    width, height = 6, 4
    row_bytes = (width * channels * depth + 7) // 8
    header = struct.pack(">IIBBBBB", width, height, depth, color, 0, 0, 0)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header)
    if color == 3:
        png += chunk(b"PLTE", bytes([23, 75, 131, 255, 255, 255]))
        png += chunk(b"tRNS", bytes([0, 255]))
    compressed = zlib.compress((b"\0" + bytes(row_bytes)) * height)
    control = lambda seq: struct.pack(">IIIIIHHBB", seq, width, height, 0, 0, 1, 10, 0, 0)
    if animated:
        png += chunk(b"acTL", struct.pack(">II", 2, 0)) + chunk(b"fcTL", control(0))
    png += chunk(b"IDAT", compressed)
    if animated:
        png += chunk(b"fcTL", control(1)) + chunk(b"fdAT", struct.pack(">I", 2) + compressed)
    return png + chunk(b"IEND", b"")


def main():
    tool = sys.argv[1]
    cases = [(depth, color) for color in (0, 2, 3, 4, 6)
             for depth in ((1, 2, 4, 8, 16) if color == 0 else (1, 2, 4, 8) if color == 3 else (8, 16))]
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder)
        for depth, color in cases:
            source, animation, output = [root / f"{name}-{color}-{depth}.png" for name in ("static", "animation", "output")]
            static_bytes, animation_bytes = fixture(depth, color, False), fixture(depth, color, True)
            source.write_bytes(static_bytes)
            animation.write_bytes(animation_bytes)
            subprocess.run([tool, "static", source, output], check=True, timeout=15)
            w, h, bits, kind, rows, profile = decode(output.read_bytes())
            assert (w, h, bits) == (6, 4, 16 if depth == 16 else 8)
            # All samples are zero; indexed input explicitly has hidden RGB and A=0.
            if color == 3:
                pixel = bytes([23, 75, 131, 0])
            else:
                pixel = bytes(3 * bits // 8)
                if kind == 6:
                    pixel += bytes([0 if color in (4, 6) else 255]) * (bits // 8)
            assert rows == [pixel * 6] * 4, (depth, color, rows)
            subprocess.run([tool, "reject", animation, output], check=True, timeout=15)
            # Keep an ordinary static document with a live history while dropping APNG.
            active = root / "active.png"
            active.write_bytes(fixture(8, 2, False))
            subprocess.run([tool, "ui", active, animation], check=True, timeout=15)
            assert decode(active.read_bytes())[:4] == (6, 4, 8, 2)
            assert animation.read_bytes() == animation_bytes
            assert source.read_bytes() == static_bytes
    print(f"APNG rejection and static preservation: {len(cases)} pixel formats passed")


if __name__ == "__main__":
    main()
