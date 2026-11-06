"""Exercise the native editor against independent, byte-exact PNG fixtures."""
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import zlib


def chunk(kind, data):
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))


def fixture(depth, alpha, profile):
    width, height = 6, 4
    limit = (1 << depth) - 1
    rows = []
    for y in range(height):
        row = bytearray()
        for x in range(width):
            samples = [(0x1234 + x + 7*y) & limit, (0x1235 + x) & limit, (0xABCD - y) & limit]
            if alpha:
                samples.append([0, 1, limit//2, limit][(x+y) % 4])
            for value in samples:
                row.extend(value.to_bytes(depth//8, "big"))
        rows.append(bytes(row))
    header = struct.pack(">IIBBBBB", width, height, depth, 6 if alpha else 2, 0, 0, 0)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header)
    if profile:
        png += chunk(b"iCCP", b"fixture\0\0" + zlib.compress(profile))
    png += chunk(b"IDAT", zlib.compress(b"".join(b"\0"+row for row in rows))) + chunk(b"IEND", b"")
    return png, rows


def paeth(a, b, c):
    p = a + b - c
    return min((a, b, c), key=lambda value: abs(p-value))


def decode(data):
    offset, compressed, profile = 8, bytearray(), b""
    while offset < len(data):
        length, kind = struct.unpack_from(">I4s", data, offset)
        payload = data[offset+8:offset+8+length]
        assert zlib.crc32(kind+payload) == struct.unpack_from(">I", data, offset+8+length)[0]
        if kind == b"IHDR":
            w, h, depth, color, compression, filtering, interlace = struct.unpack(">IIBBBBB", payload)
            assert color in (2, 6) and (compression, filtering, interlace) == (0, 0, 0)
        elif kind == b"iCCP":
            profile = zlib.decompress(payload.split(b"\0", 1)[1][1:])
        elif kind == b"IDAT":
            compressed.extend(payload)
        offset += length+12
    raw = zlib.decompress(compressed)
    pixel_size = (4 if color == 6 else 3) * depth//8
    stride = w*pixel_size
    assert len(raw) == (stride+1)*h
    rows = []
    previous = bytes(stride)
    for y in range(h):
        start = y*(stride+1)
        method = raw[start]
        row = bytearray(raw[start+1:start+1+stride])
        for i in range(stride):
            left = row[i-pixel_size] if i >= pixel_size else 0
            top_left = previous[i-pixel_size] if i >= pixel_size else 0
            top = previous[i]
            bias = (0, left, top, (left+top)//2, paeth(left, top, top_left))[method]
            row[i] = (row[i]+bias) & 255
        rows.append(bytes(row))
        previous = row
    return w, h, depth, color, rows, profile


def main():
    tool = sys.argv[1]
    icc = (Path(os.environ["WINDIR"])/"System32/spool/drivers/color/sRGB Color Space Profile.icm").read_bytes()
    with tempfile.TemporaryDirectory() as folder:
        source = Path(folder)/"編集元.png"
        dest = Path(folder)/"保存先.png"
        if tool == "--window":
            png, rows = fixture(8, True, icc)
            source.write_bytes(png)
            subprocess.run([sys.argv[2], source], check=True, timeout=30)
            assert decode(source.read_bytes()) == (5, 3, 8, 6, [row[4:] for row in rows[1:]], icc)
            return
        for depth in (8, 16):
            unit = depth // 8
            maximum = (1 << depth) - 1
            for color in (0, 4):
                for keyed in ([False, True] if color == 0 else [False]):
                    header = struct.pack(">IIBBBBB", 7, 5, depth, color, 0, 0, 0)
                    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header)
                    if keyed:
                        png += chunk(b"tRNS", struct.pack(">H", 17))
                    raw, expected = bytearray(), []
                    for y in range(5):
                        raw.append(0)
                        row = bytearray()
                        for x in range(7):
                            gray = (17 + (x+y)*257) & maximum
                            alpha = (0, 1, maximum//2, maximum)[x%4]
                            value = gray.to_bytes(unit, "big")
                            raw += value
                            row += value * 3
                            if color == 4:
                                raw += alpha.to_bytes(unit, "big")
                                row += alpha.to_bytes(unit, "big")
                            elif keyed:
                                row += (0 if gray == 17 else maximum).to_bytes(unit, "big")
                        expected.append(bytes(row))
                    source.write_bytes(png + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))
                    subprocess.run([tool, "adam7", source, dest], check=True, timeout=30)
                    assert dest.read_bytes()[28] == 1
                    subprocess.run([tool, "roundtrip", dest, source], check=True, timeout=30)
                    assert decode(source.read_bytes()) == (7, 5, depth, 6 if color == 4 or keyed else 2, expected, b""), (depth,color,keyed,decode(source.read_bytes())[4][0].hex(),expected[0].hex())
        for depth in (8, 16):
            for alpha in (False, True):
                for profile in (b"", icc):
                    original, rows = fixture(depth, alpha, profile)
                    for mode in ("roundtrip", "crop"):
                        source.write_bytes(original)
                        subprocess.run([tool, mode, source, source], check=True, timeout=30)
                        w, h, d, color, result, tag = decode(source.read_bytes())
                        start = int(mode == "crop")
                        pixel_size = (4 if alpha else 3)*depth//8
                        assert (w, h, d, color) == (6-start, 4-start, depth, 6 if alpha else 2)
                        assert result == [r[start*pixel_size:] for r in rows[start:]]
                        assert tag == profile
        for depth in (8, 16):
            rgb, rows = fixture(depth, False, b"")
            unit = depth//8
            key = rows[0][:3*unit]
            transparent = struct.pack(">HHH", *key) if depth == 8 else key
            source.write_bytes(rgb[:33] + chunk(b"tRNS", transparent) + rgb[33:])
            subprocess.run([tool, "roundtrip", source, dest], check=True, timeout=30)
            expected = []
            for row in rows:
                rgba = bytearray()
                for i in range(0, len(row), 3*unit):
                    pixel = row[i:i+3*unit]
                    rgba.extend(pixel)
                    rgba.extend(bytes([0 if pixel == key else 255])*unit)
                expected.append(bytes(rgba))
            assert decode(dest.read_bytes()) == (6, 4, depth, 6, expected, b"")
        source.write_bytes(original[:16])
        dest.write_bytes(b"existing file")
        assert subprocess.run([tool, "roundtrip", source, dest], timeout=30).returncode != 0
        assert dest.read_bytes() == b"existing file"
        source.write_bytes(original)
        with dest.open("rb"):
            assert subprocess.run([tool, "roundtrip", source, dest], timeout=30).returncode != 0
        assert dest.read_bytes() == b"existing file" and len(list(Path(folder).iterdir())) == 2


if __name__ == "__main__":
    main()
