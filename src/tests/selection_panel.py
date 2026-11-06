"""Run the production modeless panel with 8/16-bit opaque and alpha PNGs."""
from pathlib import Path
import os
import struct
import subprocess
import sys
import tempfile
import zlib
from png_roundtrip import chunk

tool = Path(sys.argv[1]).resolve()
profile = (Path(os.environ["WINDIR"])/"System32/spool/drivers/color/sRGB Color Space Profile.icm").read_bytes()
with tempfile.TemporaryDirectory(dir=tool.parent) as folder:
    source = Path(folder)/"panel-source.png"
    for depth in (8, 16):
        for alpha in (False, True):
            maximum = (1 << depth)-1
            raw = bytearray()
            for y in range(9):
                raw.append(0)
                for x in range(9):
                    samples = [(x*37+y*17+c*61+31)*123 % maximum for c in range(3)]
                    if alpha:
                        samples.append(((x+y) % 3)*maximum//2)
                    for sample in samples:
                        raw.extend(sample.to_bytes(depth//8, "big"))
            image = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 9, 9, depth, 6 if alpha else 2, 0, 0, 0))
            image += chunk(b"iCCP", b"sRGB\0\0" + zlib.compress(profile))
            image += chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b"")
            source.write_bytes(image)
            subprocess.run([tool, source, str(depth)], check=True, timeout=25)
            assert source.read_bytes() == image, "panel operation changed the source file"
print("selection panel: 8/16-bit opaque/alpha workflows passed")
