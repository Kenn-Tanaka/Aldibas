"""PNG-only paste and file input must produce identical native pixels/ICC."""
from pathlib import Path
import os
import struct
import subprocess
import sys
import tempfile
import zlib
from png_roundtrip import chunk, decode
from gray_icc import gray_profile
from png_animation import fixture as animation_fixture


def fixture(bits, color, transparent, icc):
    width, height = 7, 3
    maximum = (1<<bits)-1
    palette = [(23,75,131),(240,13,71),(9,200,31),(128,129,130)][:min(4,1<<bits)]
    alphas = [0,1,128,255][:len(palette)]
    raw, expected = bytearray(), []
    for y in range(height):
        samples, row = [], []
        for x in range(width):
            value = (x+y) % (min(4,1<<bits) if color==3 else maximum+1)
            if color==3:
                samples.append(value);row.append((*palette[value],alphas[value] if transparent else 255))
            elif color in (0,4):
                samples.append(value)
                a = [0,1,maximum//2,maximum][(x+y)%4] if color==4 else (0 if transparent and value==1 else maximum)
                if color==4:samples.append(a)
                expanded = round(value*255/maximum) if bits<8 else value
                row.append((expanded,expanded,expanded,a if bits>=8 else (0 if a==0 else 255)))
            else:
                rgb = ((x*13+y*7)&maximum,(x*29+y*11)&maximum,(x*37+y*17)&maximum)
                samples.extend(rgb)
                a = [0,1,maximum//2,maximum][(x+y)%4] if color==6 else (0 if transparent and x==0 and y==0 else maximum)
                if color==6:samples.append(a)
                row.append((*rgb,a))
        if bits<8:
            packed=bytearray((len(samples)*bits+7)//8)
            for i,value in enumerate(samples):packed[i*bits//8] |= value << (8-bits-(i*bits%8))
        else:packed=b"".join(v.to_bytes(bits//8,"big") for v in samples)
        raw.extend(b"\0"+packed);expected.append(row)
    png=b"\x89PNG\r\n\x1a\n"+chunk(b"IHDR",struct.pack(">IIBBBBB",width,height,bits,color,0,0,0))
    if icc:png+=chunk(b"iCCP",b"fixture\0\0"+zlib.compress(icc))
    if color==3:png+=chunk(b"PLTE",bytes(v for rgb in palette for v in rgb))
    if transparent:
        if color==3:png+=chunk(b"tRNS",bytes(alphas))
        elif color==0:png+=chunk(b"tRNS",struct.pack(">H",1))
        elif color==2:png+=chunk(b"tRNS",struct.pack(">3H",0,0,0))
    return png+chunk(b"IDAT",zlib.compress(raw))+chunk(b"IEND",b""),expected


def main():
    srgb=(Path(os.environ["WINDIR"])/"System32/spool/drivers/color/sRGB Color Space Profile.icm").read_bytes()
    count=0
    with tempfile.TemporaryDirectory() as folder:
        source, dest = [Path(folder)/name for name in ("input.png","output.png")]
        for color in (0,2,3,4,6):
            for bits in ((1,2,4,8,16) if color==0 else (1,2,4,8) if color==3 else (8,16)):
                for transparent in ((False,True) if color in (0,2,3) else (False,)):
                    for icc in (b"", gray_profile(1) if color in (0,4) else srgb):
                        data,expected=fixture(bits,color,transparent,icc)
                        source.write_bytes(data)
                        subprocess.run([sys.argv[1],"normal",source,dest],check=True,timeout=15)
                        w,h,depth,kind,rows,profile=decode(dest.read_bytes())
                        assert (w,h,depth)==(7,3,max(8,bits))
                        assert profile==icc if color not in (0,4) or not icc else profile[16:20]==b"RGB "
                        channels=4 if kind==6 else 3
                        for y,row in enumerate(expected):
                            for x,pixel in enumerate(row):
                                actual=tuple(int.from_bytes(rows[y][(x*channels+c)*depth//8:(x*channels+c+1)*depth//8],"big") for c in range(channels))
                                want=list(pixel[:channels])
                                if icc and color in (0,4):
                                    maximum=(1<<depth)-1
                                    v=want[0]/maximum
                                    converted=round(maximum*(12.92*v if v<=.0031308 else 1.055*v**(1/2.4)-.055))
                                    want[:3]=[converted]*3
                                tolerance=round(((1<<depth)-1)*.025) if icc and color in (0,4) else 0
                                assert all(abs(actual[c]-want[c])<= (tolerance if c<3 else 0) for c in range(channels)),(bits,color,transparent,x,y,actual,want)
                        assert source.read_bytes()==data
                        count+=1
        # Truncated image, invalid signature and mismatched profile all reject,
        # while the shared clipboard decoder can still use its DIB payloads.
        valid,_=fixture(8,6,False,b"")
        malformed=[valid[:20], valid[:50], b"not a PNG", fixture(8,3,True,gray_profile(1))[0], fixture(4,0,True,srgb)[0], animation_fixture(1,3,True), animation_fixture(4,0,True)]
        for data in malformed:
            source.write_bytes(data)
            subprocess.run([sys.argv[1],"reject",source,dest],check=True,timeout=15)
            assert source.read_bytes()==data
    print(f"PNG file/memory/paste checks: {count} formats plus malformed inputs passed")


if __name__=="__main__":main()

