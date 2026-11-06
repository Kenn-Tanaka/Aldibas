"""Independently decode indexed exports and check every output alpha sample."""
from pathlib import Path
import subprocess
import sys
import tempfile
from PIL import Image

with tempfile.TemporaryDirectory() as folder:
    subprocess.run([sys.argv[1], folder], check=True, timeout=60)
    files = list(Path(folder).iterdir())
    assert len(files) == 144, len(files)
    for path in files:
        depth, variant, dither, keep, interlaced = map(int, path.stem.split("-"))
        samples = [0, 1, 126, 127, 128, 129, 254, 255] if depth == 8 else [0, 1, 32766, 32767, 32768, 32769, 65534, 65535]
        expected = []
        for y in range(9):
            for x in range(257):
                a = 0 if variant == 1 else (1 << depth) - 1 if variant == 2 else samples[(x + y) % 8]
                expected.append(0 if keep and variant != 3 and a < (1 << (depth - 1)) else 255)
        with Image.open(path) as image:
            assert image.size == (257, 9) and image.mode == "P", path
            assert image.convert("RGBA").getchannel("A").tobytes() == bytes(expected), path
            if path.suffix == ".png":
                assert path.read_bytes()[25] == 3, path
                assert path.read_bytes()[28] == interlaced, path
            else:
                assert image.n_frames == 1, path
    print(f"Independent indexed transparency checks: {len(files)} exports passed")
