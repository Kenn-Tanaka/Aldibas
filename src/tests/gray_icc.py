"""Independent gray ICC/PNG fixtures exercise native import and RGB export."""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import zlib
from png_roundtrip import chunk, decode


def gray_profile(gamma):
    header = bytearray(128)
    header[8:24] = b"\x02\x10\0\0mntrGRAYXYZ "
    header[24:36] = struct.pack(">6H", 2026, 1, 1, 0, 0, 0)
    header[36:44] = b"acspMSFT"
    header[64:68] = struct.pack(">I", 1)
    white = struct.pack(">3i", 63190, 65536, 54061)
    header[68:80] = white
    text = b"Generated gray ICC fixture\0"
    description = b"desc\0\0\0\0" + struct.pack(">I", len(text)) + text + b"\0"*78
    tags = [(b"desc", description), (b"cprt", b"text\0\0\0\0Public domain fixture\0"),
            (b"wtpt", b"XYZ \0\0\0\0" + white),
            (b"kTRC", b"curv\0\0\0\0" + struct.pack(">IH", 1, round(gamma*256)))]
    table, data = bytearray(), bytearray()
    offset = 128 + 4 + 12*len(tags)
    for name, payload in tags:
        table += name + struct.pack(">II", offset + len(data), len(payload))
        data += payload + b"\0"*((-len(payload)) % 4)
    result = header + struct.pack(">I", len(tags)) + table + data
    result[:4] = struct.pack(">I", len(result))
    return result


def fixture(depth, mode, profile):
    limit = (1 << depth)-1
    samples = [0, limit//16, limit//4, limit//2, limit*3//4, limit]
    if depth == 16:
        samples += [0x1234, 0x1235, 0x4321]
    alphas = [0, 1, limit//2, limit]
    raw = bytearray(b"\0")
    for i, sample in enumerate(samples):
        raw += sample.to_bytes(depth//8, "big")
        if mode == "alpha":
            raw += alphas[i % len(alphas)].to_bytes(depth//8, "big")
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", len(samples), 1, depth, 4 if mode == "alpha" else 0, 0, 0, 0))
    png += chunk(b"iCCP", b"Gray test\0\0" + zlib.compress(profile))
    if mode == "key":
        png += chunk(b"tRNS", struct.pack(">H", samples[2]))
    return png + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""), samples, alphas


def main():
    tool = sys.argv[1]
    with tempfile.TemporaryDirectory(dir=Path(tool).resolve().parent) as folder:
        source, dest, again = [Path(folder)/name for name in ("gray.png", "rgb.png", "again.png")]
        for depth in (8, 16):
            limit, unit = (1 << depth)-1, depth//8
            for gamma in (1.0, 2.2):
                for mode in ("opaque", "alpha", "key"):
                    png, samples, alphas = fixture(depth, mode, gray_profile(gamma))
                    source.write_bytes(png)
                    subprocess.run([tool, "roundtrip", source, dest], check=True, timeout=30)
                    w, h, bits, color, rows, icc = decode(dest.read_bytes())
                    assert (w, h, bits, color) == (len(samples), 1, depth, 2 if mode == "opaque" else 6)
                    assert icc[16:20] == b"RGB "
                    channels = 3 if color == 2 else 4
                    values = [int.from_bytes(rows[0][p:p+unit], "big") for p in range(0, len(rows[0]), unit)]
                    for i, sample in enumerate(samples):
                        pixel = values[i*channels:(i+1)*channels]
                        luminance = (sample/limit)**(round(gamma*256)/256)
                        expected = 12.92*luminance if luminance <= 0.0031308 else 1.055*luminance**(1/2.4)-0.055
                        assert all(abs(v/limit-expected) < 0.025 for v in pixel[:3]), (depth, gamma, mode, sample, pixel, expected)
                        if channels == 4:
                            alpha = alphas[i % len(alphas)] if mode == "alpha" else (0 if i == 2 else limit)
                            assert pixel[3] == alpha, (depth, mode, i, pixel[3], alpha)
                    if depth == 16:
                        assert any(v % 257 for i, v in enumerate(values) if i % channels < 3), "16-bit colors lost lower bits"
                    subprocess.run([tool, "roundtrip", dest, again], check=True, timeout=30)
                    assert decode(again.read_bytes()) == decode(dest.read_bytes()), "RGB reimport changed converted pixels/ICC"
        bad = bytearray(gray_profile(1))
        bad[16:20] = b"RGB "
        source.write_bytes(fixture(8, "opaque", bad)[0])
        proc = subprocess.run([tool, "roundtrip", source, dest], capture_output=True, timeout=30)
        assert proc.returncode != 0, "mismatched gray/RGB ICC must be rejected"
    print("gray ICC: 12 depth/profile/alpha combinations and mismatched ICC passed")


if __name__ == "__main__":
    main()
