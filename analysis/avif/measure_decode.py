"""Fixed fixtures + generated 4K SDR, first AVIF load in a fresh process, no COM.

Usage: python measure_decode.py avif_test.exe upstream-data work-directory output.json
"""
from pathlib import Path
import hashlib
import json
import subprocess
import sys
from PIL import Image, ImageOps

program, upstream, work, output = sys.argv[1:]
upstream, work = Path(upstream), Path(work)
work.mkdir(parents=True, exist_ok=True)
x = Image.linear_gradient("L").rotate(90).resize((3840, 2160))
y = Image.linear_gradient("L").resize((3840, 2160))
image = Image.merge("RGBA", (x, y, ImageOps.invert(x), y))
generated = work / "generated-4k.avif"
image.save(generated, quality=90, speed=10, subsampling="4:4:4", max_threads=2)
paths = [generated] + [upstream/name for name in (
    "colors_sdr_srgb.avif", "clop_irot_imor.avif", "weld_sato_12B_8B_q0.avif")]
results = []
for path in paths:
    measurements = [json.loads(subprocess.check_output([program, "--measure", str(path)])) for _ in range(3)]
    results.append(dict(file=path.name, bytes=path.stat().st_size,
                        sha256=hashlib.sha256(path.read_bytes()).hexdigest(), runs=measurements))
Path(output).write_text(json.dumps(results, indent=2), encoding="utf-8")
print(json.dumps(results, indent=2))
