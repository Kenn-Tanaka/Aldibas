"""Check ICC-tagged transparent gradients and compositing after indexed export."""
import io
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path
from PIL import Image, ImageCms
from gif_color import profile
from png_roundtrip import chunk

W,H=256,8
RGB=(64,128,192)

def linear(v):
    v=v/255.0
    return v/12.92 if v<=0.04045 else ((v+0.055)/1.055)**2.4

def fixture(depth,icc):
    rows=[]
    for y in range(H):
        row=bytearray()
        for x in range(W):
            for value in (*RGB,x):
                sample=value if depth==8 else value*257
                row.extend(sample.to_bytes(depth//8,'big'))
        rows.append(b'\0'+row)
    return (b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',W,H,depth,6,0,0,0))+
            chunk(b'iCCP',b'fixture\0\0'+zlib.compress(icc))+
            chunk(b'IDAT',zlib.compress(b''.join(rows)))+chunk(b'IEND',b''))

with tempfile.TemporaryDirectory() as temp:
    root=Path(temp)
    srgb=ImageCms.ImageCmsProfile(ImageCms.createProfile('sRGB'))
    for depth in (8,16):
        for gamma in (1.0,1.8):
            icc=profile(gamma);source=root/'source.png';raw=fixture(depth,icc);source.write_bytes(raw)
            expected=ImageCms.profileToProfile(Image.new('RGB',(1,1),RGB),
                ImageCms.ImageCmsProfile(io.BytesIO(icc)),srgb,renderingIntent=1).getpixel((0,0))
            subprocess.run([sys.argv[1],str(source),str(root)],check=True,capture_output=True,text=True,timeout=120)
            assert source.read_bytes()==raw
            for colors in (16,64,256):
                for strength in (0,100):
                    for ext in ('png','gif'):
                        with Image.open(root/f'{colors}-{strength}.{ext}') as im:
                            assert im.mode=='P' and im.size==(W,H) and not im.info.get('icc_profile',b'')
                            indices=list(im.getdata());pixels=list(im.convert('RGBA').getdata())
                        assert len(set(indices))<=colors
                        black=white=alpha_error=0.0
                        for y in range(H):
                            for x in range(W):
                                r,g,b,a=pixels[y*W+x]
                                if x==0:assert a==0,(depth,gamma,colors,strength,ext,x,a)
                                if ext=='gif':assert a==(255 if x>=128 else 0),(depth,gamma,colors,strength,x,a)
                                if ext=='png':
                                    alpha_error+=abs(a-x)
                                    for i,c in enumerate((r,g,b)):
                                        ref=linear(expected[i])*x/255
                                        out=linear(c)*a/255
                                        black+=abs(out-ref)
                                        white+=abs((out+1-a/255)-(ref+1-x/255))
                                    # With enough bins and no diffusion, every
                                    # visible palette entry derives from the same RGB.
                                    if colors==256 and strength==0 and x>1:
                                        assert max(abs(c-expected[i]) for i,c in enumerate((r,g,b)))<=4,(depth,gamma,x,(r,g,b),expected)
                        if ext=='png' and depth==8 and gamma==1.0 and colors==256 and strength==0:
                            print('alpha_examples='+' '.join(f'{x}:{pixels[x][3]}' for x in (1,2,15,16,31,32,127,128,240,255)))
                        if ext=='png':
                            print(f'depth={depth} gamma={gamma} colors={colors} strength={strength} alpha_mae={alpha_error/(W*H):.3f} black_mae={black/(W*H*3):.5f} white_mae={white/(W*H*3):.5f}')
