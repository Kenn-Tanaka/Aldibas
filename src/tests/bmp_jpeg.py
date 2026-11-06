"""Check BMP layout and JPEG input against Pillow."""
import os
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image

with tempfile.TemporaryDirectory() as temp:
    root = Path(temp)
    png, bmp, out = [root / name for name in ("input.png", "image.bmp", "output.png")]
    def convert(source, target):
        subprocess.run([sys.argv[1], "roundtrip", source, target], check=True)

    for mode in ("RGB", "RGBA"):
        pixels = [tuple((i * 19 + c * 29) % 256 for c in range(3)) for i in range(15)]
        if mode == "RGBA":
            pixels = [p + ((0, 1, 128, 255)[i % 4],) for i, p in enumerate(pixels)]
        image = Image.new(mode, (5, 3))
        image.putdata(pixels)
        image.save(png)
        convert(png, bmp)
        data = bmp.read_bytes()
        assert struct.unpack_from("<I", data, 14)[0] == (124 if mode == "RGBA" else 40)
        assert Image.open(bmp).convert(mode).tobytes() == image.tobytes()
        convert(bmp, out)
        assert Image.open(out).mode == mode and Image.open(out).tobytes() == image.tobytes()

    jpeg = root / "photo.jpg"
    profile = (Path(os.environ["WINDIR"]) / "System32/spool/drivers/color/sRGB Color Space Profile.icm").read_bytes()
    Image.new("RGB", (7, 5), (80, 120, 160)).save(jpeg, icc_profile=profile)
    convert(jpeg, out)
    decoded = Image.open(out)
    assert decoded.size == (7, 5) and decoded.mode == "RGB"
    assert decoded.info["icc_profile"] == profile
    assert max(abs(a-b) for a,b in zip(decoded.tobytes(), Image.open(jpeg).tobytes())) <= 1

    rgba = Image.new("RGBA", (96, 64))
    rgba.putdata([(x*11 % 256, y*7 % 256, (x+y)*13 % 256, 0 if x<32 else 128)
                  for y in range(64) for x in range(96)])
    rgba.save(png, icc_profile=profile)
    for sampling in range(3):
        for progressive in (False, True):
            files = []
            for quality in ("h", "l"):
                mode = f"jpeg-{sampling}{'p' if progressive else 's'}{quality}"
                subprocess.run([sys.argv[1], mode, png, jpeg], check=True)
                files.append(jpeg.read_bytes())
                with Image.open(jpeg) as encoded:
                    assert encoded.info["icc_profile"] == profile
                    assert bool(encoded.info.get("progressive")) == progressive
                    assert encoded.layer[0][1:3] == [(1,1), (2,1), (2,2)][sampling]
                    if quality == "h":
                        assert max(abs(a-b) for a,b in zip(encoded.getpixel((8,8)), (23,75,131))) <= 2
            assert len(files[0]) > len(files[1])
