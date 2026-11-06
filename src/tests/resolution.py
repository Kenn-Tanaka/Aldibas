"""Independent input fixtures and output metadata checks (Pillow + raw chunks)."""
import math
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import zlib
from PIL import Image, TiffImagePlugin

exe = sys.argv[1]

def run(*args):
    subprocess.run([exe, *map(str, args)], check=True)

def phys(path, x, y, unit):
    data = path.read_bytes()
    pos = 8
    chunks = []
    while pos < len(data):
        n = int.from_bytes(data[pos:pos+4], 'big')
        block = data[pos:pos+n+12]
        if block[4:8] != b'pHYs':
            chunks.append(block)
        pos += n+12
    payload = b'pHYs'+struct.pack('>IIB', x, y, unit)
    chunks.insert(1, struct.pack('>I', 9)+payload+struct.pack('>I', zlib.crc32(payload)))
    path.write_bytes(data[:8]+b''.join(chunks))

def exif(x, y, unit=2, orientation=1):
    result = Image.Exif()
    result[282] = TiffImagePlugin.IFDRational(x)
    result[283] = TiffImagePlugin.IFDRational(y)
    result[296] = unit
    result[274] = orientation
    return result

with tempfile.TemporaryDirectory(prefix='aldibas-resolution-', dir=os.environ.get('TEMP')) as tmp:
    root = Path(tmp)
    image = Image.new('RGB', (13, 7), (91, 162, 33))
    checked = 0
    for suffix in ('png', 'tif', 'jpg', 'bmp', 'webp'):
        src, dst = root/f'input.{suffix}', root/f'output.{suffix}'
        kwargs = {'exif': exif(299.75, 149.25)} if suffix in ('jpg', 'webp') else {'dpi': (299.75, 149.25)}
        image.save(src, **kwargs)
        run(src, 299.75, 149.25)
        run(src, dst)
        with Image.open(dst) as out:
            if suffix in ('jpg', 'webp'):
                tags = out.getexif()
                actual = float(tags[282]), float(tags[283])
                assert tags[296] == 2 and tags.get(274, 1) == 1
            else:
                actual = out.info['dpi']
            assert all(abs(a-b) < .04 for a,b in zip(actual, (299.75,149.25))), (suffix, actual)
        checked += 1
    # No tag, relative units, a zero axis: none means physical dpi.
    path = root/'physical.png'
    image.save(path)
    run(path, 0, 0)
    for x,y,unit in ((300,150,0), (0,5906,1), (11811,0,1), (11811,5906,1)):
        phys(path,x,y,unit)
        run(path, 300 if unit and x and y else 0, 150 if unit and x and y else 0)
        checked += 1
    for suffix in ('jpg','tif','webp'):
        for unit in (1,2,3):
            for orientation in (1,6,8):
                path = root/f'rotated.{suffix}'
                tags = exif(120,60,unit,orientation)
                kwargs = {'tiffinfo': dict(tags)} if suffix=='tif' else {'exif': tags}
                # JPEG also has a relative JFIF; the absolute Exif is authoritative.
                image.save(path, **kwargs)
                x,y = (0,0) if unit==1 else (120*(2.54 if unit==3 else 1),60*(2.54 if unit==3 else 1))
                if orientation>=5:
                    x,y = y,x
                run(path,x,y)
                checked += 1
    path = root/'jfif.jpg'
    image.save(path,dpi=(321,123))
    run(path,321,123)
    checked += 1
    jfif = bytearray(path.read_bytes())
    pos = jfif.index(b'JFIF\0')
    jfif[pos+7] = 2
    jfif[pos+8:pos+12] = struct.pack('>HH',100,50)
    path.write_bytes(jfif)
    run(path,254,127)
    checked += 1
    # Unknown TIFF output must stay unitless, even though WIC creates density fields.
    path = root/'unknown.png'
    image.save(path)
    dst = root/'unknown.tif'
    run(path,dst)
    with Image.open(dst) as out:
        assert out.tag_v2[296] == 1
    run(dst,0,0)
    checked += 1
    print(f'Independent resolution metadata checks passed: {checked} cases')
