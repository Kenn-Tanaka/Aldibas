"""PNG-8 default Save, explicit full-color export and ICC/alpha preservation."""
from pathlib import Path
import os
import struct
import subprocess
import sys
import tempfile
import zlib
from PIL import Image
from png_roundtrip import chunk

with tempfile.TemporaryDirectory() as folder:
    root=Path(folder)
    profile=(Path(os.environ["WINDIR"])/"System32/spool/drivers/color/sRGB Color Space Profile.icm").read_bytes()
    count=0
    for bits in (1,2,4,8):
        for alpha in (False,True):
            for icc in (b"",profile):
                palette=[(23,75,131),(240,13,71),(9,200,31),(128,129,130)][:min(4,1<<bits)]
                rows=[]
                for y in range(3):
                    row=bytearray((7*bits+7)//8)
                    for x in range(7):row[x*bits//8] |= ((x+y)%len(palette)) << (8-bits-x*bits%8)
                    rows.append(b"\0"+row)
                data=b"\x89PNG\r\n\x1a\n"+chunk(b"IHDR",struct.pack(">IIBBBBB",7,3,bits,3,0,0,0))
                if icc:data+=chunk(b"iCCP",b"fixture\0\0"+zlib.compress(icc))
                data+=chunk(b"PLTE",bytes(v for rgb in palette for v in rgb))
                if alpha:data+=chunk(b"tRNS",bytes([0]+[255]*(len(palette)-1)))
                data+=chunk(b"IDAT",zlib.compress(b"".join(rows)))+chunk(b"IEND",b"")
                source=root/"source.png";source.write_bytes(data)
                with Image.open(source) as image:expected=image.convert("RGBA").copy()
                subprocess.run([sys.argv[1],source,root],check=True,timeout=20)
                for filename,indexed in [("source.png",True),("normal.png",True),("full.png",False),("full-again.png",False)]:
                    path=root/filename
                    assert (path.read_bytes()[25]==3)==indexed,(bits,alpha,filename)
                    with Image.open(path) as image:
                        assert image.size==(7,3) and image.info.get("icc_profile",b"")==icc
                        rgba=image.convert("RGBA")
                        assert rgba.getchannel("A").tobytes()==expected.getchannel("A").tobytes()
                        for y in range(3):
                            for x in range(7):
                                a,b=rgba.getpixel((x,y)),expected.getpixel((x,y))
                                if b[3]:assert max(abs(a[c]-b[c]) for c in range(3))<=4
                    count+=1
    print(f"Indexed defaults, settings, failure and GUI Save: {count} outputs passed")
