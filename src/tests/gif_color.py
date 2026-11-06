"""Compare GIF sRGB output with independent LittleCMS conversion and PNG-8 ICC."""
from pathlib import Path
import io
import struct
import subprocess
import sys
import tempfile
import zlib
from PIL import Image, ImageCms
from png_roundtrip import chunk


def profile(gamma):
    header = bytearray(128)
    header[8:24] = b"\x02\x10\0\0mntrRGB XYZ "
    header[24:36] = struct.pack(">6H", 2026, 1, 1, 0, 0, 0)
    header[36:44] = b"acspMSFT"
    header[64:68] = struct.pack(">I", 1)
    header[68:80] = struct.pack(">3i",63190,65536,54061)
    tags = []
    for key, values in [(b"rXYZ", (.4360747,.2225045,.0139322)), (b"gXYZ", (.3850649,.7168786,.0971045)), (b"bXYZ", (.1430804,.0606169,.7141733)), (b"wtpt", (.9642,1,.8249))]:
        tags.append((key, b"XYZ " + bytes(4) + struct.pack(">3i", *(round(v*65536) for v in values))))
    for key in (b"rTRC", b"gTRC", b"bTRC"):
        tags.append((key, b"curv" + bytes(4) + struct.pack(">IH", 1, round(gamma*256))))
    text = b"Generated RGB fixture\0"
    tags += [(b"desc", b"desc" + bytes(4) + struct.pack(">I",len(text)) + text + bytes(78)), (b"cprt", b"text" + bytes(4) + b"Public domain fixture\0")]
    table, data = bytearray(), bytearray()
    for key, payload in tags:
        table += key + struct.pack(">II", 132 + 12*len(tags) + len(data), len(payload))
        data += payload + bytes(-len(payload) % 4)
    result = header + struct.pack(">I",len(tags)) + table + data
    result[:4] = struct.pack(">I",len(result))
    return bytes(result)


def fixture(depth, alpha, rgb, icc, width=20, height=1):
    maximum = (1 << depth)-1
    samples = [0, 1, maximum//2, maximum//2+1, maximum]
    row = b"\0"
    for x in range(width):
        for value in rgb:
            row += (value if depth == 8 else value*257).to_bytes(depth//8,"big")
        if alpha:
            row += samples[x%5].to_bytes(depth//8,"big")
    result = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR",struct.pack(">IIBBBBB",width,height,depth,6 if alpha else 2,0,0,0))
    if icc:
        result += chunk(b"iCCP",b"fixture\0\0" + zlib.compress(icc))
    return result + chunk(b"IDAT",zlib.compress(row * height)) + chunk(b"IEND",b"")


def main():
    srgb = ImageCms.ImageCmsProfile(ImageCms.createProfile("sRGB"))
    count = 0
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder)
        for depth in (8,16):
            for alpha in (False,True):
                for rgb in ((128,128,128),(64,128,192)):
                    for icc in (b"", srgb.tobytes(), profile(1), profile(1.8)):
                        source = root / "source.png"
                        original = fixture(depth,alpha,rgb,icc)
                        source.write_bytes(original)
                        subprocess.run([sys.argv[1],source,root],check=True,timeout=15)
                        assert source.read_bytes() == original
                        expected = rgb
                        if icc:
                            expected = ImageCms.profileToProfile(Image.new("RGB",(1,1),rgb),ImageCms.ImageCmsProfile(io.BytesIO(icc)),srgb,renderingIntent=1).getpixel((0,0))
                        for dither in range(3):
                            for keep in (0,1):
                                for ext in ("gif","png"):
                                    with Image.open(root / f"{dither}-{keep}.{ext}") as output:
                                        assert output.mode == "P"
                                        assert output.info.get("icc_profile",b"") == (icc if ext == "png" else b"")
                                        rgba = output.convert("RGBA")
                                        for x in range(20):
                                            a = [0,1,(1<<depth)//2-1,(1<<depth)//2,(1<<depth)-1][x%5]
                                            want_alpha = 0 if alpha and keep and a < (1<<depth)//2 else 255
                                            actual = rgba.getpixel((x,0))
                                            assert actual[3] == want_alpha, (depth,alpha,dither,keep,ext,x,actual)
                                            if want_alpha:
                                                want = expected if ext == "gif" else rgb
                                                assert max(abs(actual[c]-want[c]) for c in range(3)) <= 4, (depth,alpha,dither,keep,ext,x,actual,want)
                                        count += 1
        # Native 16-bit input spans the 4 MiB conversion-band boundary (512 rows).
        large = root / "bands"
        large.mkdir()
        icc, rgb = profile(1), (128,128,128)
        source = large / "source.png"
        source.write_bytes(fixture(16,True,rgb,icc,1024,515))
        subprocess.run([sys.argv[1],source,large],check=True,timeout=30)
        for dither in range(3):
            for keep in (0,1):
                for ext in ("gif","png"):
                    with Image.open(large / f"{dither}-{keep}.{ext}") as image:
                        assert image.size == (1024,515)
                        rgba = image.convert("RGBA")
                        for y in (0,511,512,514):
                            for x in (0,2,3,4,1023):
                                actual = rgba.getpixel((x,y))
                                a = [0,1,32767,32768,65535][x%5]
                                want_alpha = 0 if keep and a < 32768 else 255
                                assert actual[3] == want_alpha
                                if want_alpha:
                                    want = 188 if ext == "gif" else 128
                                    assert max(abs(c-want) for c in actual[:3]) <= 4
                        count += 1
    print(f"GIF/PNG-8 ICC, color and alpha: {count} outputs passed")


if __name__ == "__main__":
    main()
