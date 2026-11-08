"""Check BMP layout and JPEG input against Pillow."""
import os
import io
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image, ImageCms
from png_roundtrip import chunk
from gif_color import fixture as color_fixture, profile as gamma_profile
import zlib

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

    # Native 8/16-bit inputs; choose exact 8-bit equivalents for an unambiguous oracle.
    # Odd and even widths exercise all BGR row padding lengths.
    for depth in (8, 16):
        for alpha in (False, True):
            for width in (1, 2, 3, 4, 5):
                height=3; channels=4 if alpha else 3; expected=[]; raw=[]
                for y in range(height):
                    row=bytearray()
                    for x in range(width):
                        pixel=((x*53+y*31+7)%256,(x*17+y*61+19)%256,(x*73+y*11+29)%256)
                        if alpha:pixel+=((0,1,127,128,255)[(x+y)%5],)
                        expected.append(pixel)
                        for v in pixel:row.extend((v if depth==8 else v*257).to_bytes(depth//8,'big'))
                    raw.append(bytes(row))
                header=struct.pack('>IIBBBBB',width,height,depth,6 if alpha else 2,0,0,0)
                original=(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',header)+chunk(b'pHYs',struct.pack('>IIB',11811,5906,1))+
                          chunk(b'IDAT',zlib.compress(b''.join(b'\0'+row for row in raw)))+chunk(b'IEND',b''))
                png.write_bytes(original);convert(png,bmp);data=bmp.read_bytes()
                offset=struct.unpack_from('<I',data,10)[0];header_size=struct.unpack_from('<I',data,14)[0]
                w,h,planes,bits,compression=struct.unpack_from('<iiHHI',data,18)
                assert (w,h,planes,bits,compression,header_size)==(width,height,1,32 if alpha else 24,3 if alpha else 0,124 if alpha else 40)
                assert struct.unpack_from('<ii',data,38)==(11811,5906)
                if alpha:assert struct.unpack_from('<4I',data,54)==(0xff0000,0xff00,0xff,0xff000000)
                stride=(width*channels+3)&~3
                assert len(data)==offset+stride*height and struct.unpack_from('<I',data,2)[0]==len(data)
                for y in range(height):
                    row=data[offset+(height-1-y)*stride:offset+(height-y)*stride]
                    for x in range(width):
                        b,g,r=row[x*channels:x*channels+3];actual=(r,g,b)
                        if alpha:actual+=(row[x*channels+3],)
                        assert actual==expected[y*width+x],(depth,alpha,width,x,y,actual,expected[y*width+x])
                assert png.read_bytes()==original

    # Compare ICC conversion to an independent LittleCMS transform; alpha is not colour-managed.
    srgb = ImageCms.ImageCmsProfile(ImageCms.createProfile('sRGB'))
    for depth in (8,16):
        for alpha in (False,True):
            for gamma in (1.0,1.8):
                icc=gamma_profile(gamma);rgb=(64,128,192)
                original=color_fixture(depth,alpha,rgb,icc,width=5,height=2)
                png.write_bytes(original);convert(png,bmp);assert png.read_bytes()==original
                expected=ImageCms.profileToProfile(Image.new('RGB',(1,1),rgb),ImageCms.ImageCmsProfile(io.BytesIO(icc)),srgb,renderingIntent=1).getpixel((0,0))
                data=bmp.read_bytes();offset=struct.unpack_from('<I',data,10)[0];channels=4 if alpha else 3;stride=(5*channels+3)&~3
                for y in range(2):
                    for x in range(5):
                        start=offset+(1-y)*stride+x*channels;b,g,r=data[start:start+3]
                        assert max(abs(a-b) for a,b in zip((r,g,b),expected))<=4,(depth,alpha,gamma,x,y,(r,g,b),expected)
                        if alpha:
                            value=(0,1,(1<<depth)//2-1,(1<<depth)//2,(1<<depth)-1)[x]
                            assert abs(data[start+3]-round(value*255/((1<<depth)-1)))<=1

    # 16-bit samples around 8-bit quantisation boundaries, with no ICC transform.
    samples=(0,1,127,128,129,255,256,257,258,32767,32768,65406,65534,65535)
    row=b''.join(struct.pack('>4H',v,65535-v,v,v) for v in samples)
    png.write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',len(samples),1,16,6,0,0,0))+chunk(b'IDAT',zlib.compress(b'\0'+row))+chunk(b'IEND',b''))
    original=png.read_bytes();convert(png,bmp);assert png.read_bytes()==original
    data=bmp.read_bytes();offset=struct.unpack_from('<I',data,10)[0]
    for x,v in enumerate(samples):
        actual=data[offset+x*4:offset+x*4+4]
        expected=(round(v/257),round((65535-v)/257),round(v/257),round(v/257))
        assert all(abs(a-b)<=1 for a,b in zip(actual,expected)),(v,tuple(actual),expected)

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
