"""Verify perceptual edit's ICC roundtrip against independent LittleCMS."""
import io
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path
from PIL import Image, ImageCms
from gif_color import profile
from png_roundtrip import chunk, decode

with tempfile.TemporaryDirectory() as temp:
    root=Path(temp)
    src=root/'source.png'
    srgb=ImageCms.ImageCmsProfile(ImageCms.createProfile('sRGB'))
    for depth in (8,16):
        icc=profile(1.0)
        rows=[]
        for y in range(8):
            row=bytearray()
            for x in range(8):
                values=[(x*29+y*61+c*37)%256 for c in range(3)]+[0 if x==0 else (64 if x<3 else 255)]
                for value in values: row.extend((value*(257 if depth==16 else 1)).to_bytes(depth//8,'big'))
            rows.append(bytes(row))
        raw=(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',8,8,depth,6,0,0,0))+
             chunk(b'iCCP',b'fixture\0\0'+zlib.compress(icc))+
             chunk(b'IDAT',zlib.compress(b''.join(b'\0'+row for row in rows)))+chunk(b'IEND',b''))
        src.write_bytes(raw)
        for gif in (0,1):
            subprocess.run([sys.argv[1],str(depth),'1',str(src),str(root),str(gif)],check=True,timeout=30)
            assert src.read_bytes()==raw
            with Image.open(root/'preview.png') as im:
                preview=im.convert('RGBA')
            expected=ImageCms.profileToProfile(preview.convert('RGB'),srgb,
                ImageCms.ImageCmsProfile(io.BytesIO(icc)),renderingIntent=1)
            w,h,bits,color,actual,actual_icc=decode((root/'edited.png').read_bytes())
            assert (w,h,bits,color,actual_icc)==(8,8,depth,6,icc)
            unit=depth//8
            for y in range(h):
                for x in range(w):
                    off=x*4*unit
                    channels=[int.from_bytes(actual[y][off+c*unit:off+(c+1)*unit],'big') for c in range(4)]
                    want=expected.getpixel((x,y)); pa=preview.getpixel((x,y))[3]
                    assert channels[3]==pa*(257 if depth==16 else 1),(depth,gif,x,y,channels,pa)
                    tolerance=4*(257 if depth==16 else 1)
                    assert all(abs(channels[c]-want[c]*(257 if depth==16 else 1))<=tolerance for c in range(3)),(depth,gif,x,y,channels,want)
