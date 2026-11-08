"""Compare monochrome saves on a locally supplied natural photograph.

Usage: python evaluate_monochrome.py gif_color_test.exe photo.jpg
Full images remain in ignored output/monochrome; no network access.
"""
import hashlib
import json
import subprocess
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageOps

HERE = Path(__file__).resolve().parent
source = Path(sys.argv[2])
out = HERE / 'output' / 'monochrome'
out.mkdir(parents=True, exist_ok=True)
source_hash = hashlib.sha256(source.read_bytes()).hexdigest()
with Image.open(source) as image:
    icc = image.info.get('icc_profile', b'')
    reference = ImageOps.exif_transpose(image).convert('RGB')
    reference.thumbnail((1536, 1536), Image.Resampling.LANCZOS)
assert icc and min(reference.size) >= 256
path = out / 'reference.png'
reference.save(path, icc_profile=icc)
reference_hash = hashlib.sha256(path.read_bytes()).hexdigest()
subprocess.run([sys.argv[1], str(path), str(out), 'mono'], check=True, timeout=90)
assert hashlib.sha256(source.read_bytes()).hexdigest() == source_hash
assert hashlib.sha256(path.read_bytes()).hexdigest() == reference_hash
w, h = reference.size
positions = [(w//12, h//8), (w//3, h//2), (w-286, h-286)]
montage = Image.new('RGB', (1024, 840), 'white')
draw = ImageDraw.Draw(montage)
labels = ['Reference', 'Threshold 160', 'Ordered 8x8', 'Error diffusion']
records = []
for method in range(3):
    arrays = []
    for keep in range(2):
        for ext in ('gif', 'png'):
            output = out / f'{method}-{keep}.{ext}'
            with Image.open(output) as encoded:
                assert encoded.mode == 'P' and encoded.size == reference.size and encoded.n_frames == 1
                assert not encoded.info.get('icc_profile', b'')
                if ext == 'png':
                    assert encoded.info.get('srgb') == 0
                actual = encoded.convert('RGB')
                pixels = np.asarray(actual)
                assert np.all((pixels == 0) | (pixels == 255))
                assert np.all(pixels[:, :, 0] == pixels[:, :, 1]) and np.all(pixels[:, :, 1] == pixels[:, :, 2])
                arrays.append(pixels.copy())
                records.append({'method': labels[method+1], 'format': ext, 'keep_transparency': bool(keep),
                                'bytes': output.stat().st_size, 'white_fraction': float(np.mean(pixels[:, :, 0] == 255))})
                if ext == 'png' and keep == 0:
                    for row, (x, y) in enumerate(positions):
                        montage.paste(actual.crop((x, y, x+256, y+256)), ((method+1)*256, row*280+24))
    assert all(np.array_equal(arrays[0], other) for other in arrays[1:]), 'format or transparency option changed opaque output'
for row, (x, y) in enumerate(positions):
    montage.paste(reference.crop((x, y, x+256, y+256)), (0, row*280+24))
    for col, label in enumerate(labels):
        draw.text((col*256+4, row*280+4), label, fill='black')
receipt = {'source': source.name, 'source_sha256': source_hash, 'reference_sha256': reference_hash,
           'size': reference.size, 'icc_sha256': hashlib.sha256(icc).hexdigest(), 'threshold': 160,
           'crops': positions, 'outputs': records}
(HERE / 'monochrome-results.json').write_text(json.dumps(receipt, indent=2)+'\n', encoding='utf-8')
montage.save(HERE / 'monochrome-comparison.png')
print(json.dumps(receipt, indent=2))
