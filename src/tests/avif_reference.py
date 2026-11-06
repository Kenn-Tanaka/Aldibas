"""Independent Pillow AVIF codec: orientation, straight alpha, RGB ICC and Exif dpi."""
from pathlib import Path
import subprocess
import sys
import tempfile
import struct
from PIL import Image, ImageCms, ImageOps, TiffImagePlugin

with tempfile.TemporaryDirectory(prefix="aldibas-avif-reference-") as temporary:
    folder = Path(temporary)
    image = Image.new("RGBA", (37, 23))
    image.putdata([((x*17+y*3)%256, (x*5+y*19)%256, (x*11+y*7)%256,
                    (0, 96, 192, 255)[(x+y)%4]) for y in range(23) for x in range(37)])
    icc = ImageCms.ImageCmsProfile(ImageCms.createProfile("sRGB")).tobytes()
    for orientation in range(1, 9):
        exif = Image.Exif()
        exif[274] = orientation
        exif[282] = TiffImagePlugin.IFDRational(300)
        exif[283] = TiffImagePlugin.IFDRational(150)
        exif[296] = 2
        exif[65000] = 6  # Same-size tag slot for a deliberately conflicting Exif orientation.
        path = folder / f"{orientation}.avif"
        image.save(path, quality=100, speed=6, subsampling="4:4:4", max_threads=2,
                   exif=exif, icc_profile=icc)
        with Image.open(path) as decoded:
            reference = ImageOps.exif_transpose(decoded)
            reference.save(folder / f"{orientation}.png", icc_profile=icc)
        # Keep container transforms authoritative even if a producer leaves an old
        # Exif Orientation. Offsets and all BMFF box lengths remain unchanged.
        data = bytearray(path.read_bytes())
        offset = data.find(b"MM\x00*")
        assert offset >= 0
        ifd = offset + struct.unpack_from(">I", data, offset+4)[0]
        count = struct.unpack_from(">H", data, ifd)[0]
        found = False
        for index in range(count):
            entry = ifd + 2 + 12*index
            if struct.unpack_from(">H", data, entry)[0] == 65000:
                struct.pack_into(">H", data, entry, 274)
                found = True
        assert found
        path.write_bytes(data)
    subprocess.run([sys.argv[1], "--reference", str(folder)], check=True)
