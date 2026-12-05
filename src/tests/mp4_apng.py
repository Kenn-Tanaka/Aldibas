"""Independently verify every frame of the H.264 to APNG acceptance fixture."""

import struct
import subprocess
import sys
import tempfile
import zlib
from fractions import Fraction
from pathlib import Path


def chunks(png):
    assert png[:8] == b"\x89PNG\r\n\x1a\n"
    offset = 8
    while offset < len(png):
        length, kind = struct.unpack_from(">I4s", png, offset)
        start = offset + 8
        end = start + length
        assert end + 4 <= len(png)
        assert zlib.crc32(png[offset + 4:end]) == struct.unpack_from(">I", png, end)[0]
        yield kind, png[start:end]
        offset = end + 4
    assert offset == len(png)


def paeth(left, up, corner):
    predicted = left + up - corner
    return min((left, up, corner), key=lambda value: abs(predicted - value))


def bgra_frame(compressed, width, height):
    data = zlib.decompress(compressed)
    stride = width * 4
    assert len(data) == height * (stride + 1)
    above = bytearray(stride)
    result = bytearray()
    for y in range(height):
        start = y * (stride + 1)
        mode = data[start]
        assert mode <= 4
        row = bytearray(data[start + 1:start + 1 + stride])
        for i in range(stride):
            left = row[i - 4] if i >= 4 else 0
            up = above[i]
            corner = above[i - 4] if i >= 4 else 0
            delta = (0, left, up, (left + up) // 2, paeth(left, up, corner))[mode]
            row[i] = (row[i] + delta) & 255
        above = row
        for i in range(0, stride, 4):
            r, g, b, a = row[i:i + 4]
            result.extend((b, g, r, a))
    return result


def verify(directory):
    parts = list(chunks((directory / "actual.png").read_bytes()))
    assert parts[0] == (b"IHDR", struct.pack(">IIBBBBB", 64, 48, 8, 6, 0, 0, 0))
    assert parts[-1] == (b"IEND", b"")
    frames = []
    durations = []
    expected_sequence = 0
    animation = None
    for kind, payload in parts:
        if kind == b"acTL":
            assert animation is None and not frames
            animation = struct.unpack(">II", payload)
        elif kind == b"fcTL":
            sequence, width, height, x, y, num, den, disposal, blend = struct.unpack(">IIIIIHHBB", payload)
            assert animation == (8, 0) and sequence == expected_sequence
            assert (width, height, x, y, disposal, blend) == (64, 48, 0, 0, 0, 0)
            expected_sequence += 1
            durations.append(Fraction(num, den or 100))
            frames.append(bytearray())
        elif kind == b"IDAT":
            assert len(frames) == 1
            frames[-1].extend(payload)
        elif kind == b"fdAT":
            assert len(frames) > 1 and struct.unpack_from(">I", payload)[0] == expected_sequence
            expected_sequence += 1
            frames[-1].extend(payload[4:])

    assert len(frames) == 8
    assert durations == [Fraction(1, 10)] * 8
    actual = b"".join(bgra_frame(frame, 64, 48) for frame in frames)
    assert actual == (directory / "expected.bgra").read_bytes(), "APNG pixels differ from decoded H.264"


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="aldibas-apng-") as temporary:
        folder = Path(temporary)
        subprocess.run([sys.argv[1], "--mp4-apng", str(folder)], check=True, timeout=20)
        verify(folder)
    print("H.264 to APNG: all eight frames, exact BGRA, 800 ms, infinite looping, valid CRCs")
