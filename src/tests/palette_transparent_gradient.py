"""Exercise transparent gradients through perceptual PNG/GIF saving."""
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path
from PIL import Image
from png_roundtrip import chunk

W,H=256,48

def fixture(depth,hidden_variant):
    rows=[]
    mask=(1<<depth)-1
    for y in range(H):
        row=bytearray()
        for x in range(W):
            # Complete transparency occupies a stripe; all other alpha values
            # span the full range, including the GIF threshold.
            a=0 if y<4 else x
            rgb=((x*3+y*5)%256,(x+y*7)%256,(255-x+y*3)%256)
            if (hidden_variant==1 and a==0) or (hidden_variant==2 and a<128): rgb=tuple(255-c for c in rgb)
            for value in (*rgb,a):
                value=value if depth==8 else min(mask,value*257+(0 if value in (0,255) else (y%5)))
                row.extend(value.to_bytes(depth//8,'big'))
        rows.append(b'\0'+row)
    return (b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',W,H,depth,6,0,0,0))+
            chunk(b'IDAT',zlib.compress(b''.join(rows)))+chunk(b'IEND',b''))

with tempfile.TemporaryDirectory() as d:
    root=Path(d)
    for depth in (8,16):
        outputs=[]
        for variant in (0,1,2):
            folder=root/f'{depth}-{variant}';folder.mkdir()
            source=folder/'source.png'; raw=fixture(depth,variant);source.write_bytes(raw)
            subprocess.run([sys.argv[1],str(source),str(folder)],check=True,capture_output=True,text=True,timeout=120)
            assert source.read_bytes()==raw
            outputs.append(folder)
        for colors in (16,64,256):
            for strength in (0,100):
                for ext in ('png','gif'):
                    name=f'{colors}-{strength}.{ext}'
                    images=[]
                    for folder in (outputs if ext=='gif' else outputs[:2]):
                        with Image.open(folder/name) as im:
                            assert im.mode=='P' and im.size==(W,H)
                            assert len(set(im.getdata()))<=colors
                            images.append(list(im.convert('RGBA').getdata()))
                    assert all(images[0]==other for other in images[1:]),(depth,colors,strength,ext,'transparent RGB affected output')
                    alpha_err=0
                    composite_err=0.0
                    for y in range(H):
                        for x in range(W):
                            a=0 if y<4 else x
                            actual=images[0][y*W+x][3]
                            if a==0: assert actual==0,(depth,colors,strength,ext,x,y,actual)
                            if ext=='gif': assert actual==(255 if a>=128 else 0),(depth,colors,strength,x,y,actual)
                            else:
                                alpha_err+=abs(actual-a)
                                rgb=((x*3+y*5)%256,(x+y*7)%256,(255-x+y*3)%256)
                                output=images[0][y*W+x]
                                def linear(v):
                                    v=v/255
                                    return v/12.92 if v<=0.04045 else ((v+0.055)/1.055)**2.4
                                composite_err+=sum(abs(linear(rgb[c])*a/255-linear(output[c])*actual/255) for c in range(3))
                    if ext=='png':print(f'depth={depth} colors={colors} strength={strength} png_alpha_mae={alpha_err/(W*H):.3f} linear_black_mae={composite_err/(W*H*3):.5f}')
