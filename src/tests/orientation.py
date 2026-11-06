"""Exercise all eight Exif orientations and ensure saved pixels are normalized."""
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

from PIL import Image, ImageOps
from png_roundtrip import decode

profile=(Path(os.environ["WINDIR"])/"System32/spool/drivers/color/sRGB Color Space Profile.icm").read_bytes()
transposes={2:Image.Transpose.FLIP_LEFT_RIGHT,3:Image.Transpose.ROTATE_180,4:Image.Transpose.FLIP_TOP_BOTTOM,
            5:Image.Transpose.TRANSPOSE,6:Image.Transpose.ROTATE_270,7:Image.Transpose.TRANSVERSE,8:Image.Transpose.ROTATE_90}
with tempfile.TemporaryDirectory() as temp:
    root=Path(temp)
    src, out, saved, again=[root/name for name in ("input.jpg","output.png","saved.tif","again.png")]
    def convert(a,b):
        subprocess.run([sys.argv[1],"roundtrip",a,b],check=True)
    for tag in (None,0,1,2,3,4,5,6,7,8,9):
        image=Image.new("RGB",(19,13))
        image.putdata([((x*13)%256,(y*19)%256,((x+y)*9)%256) for y in range(13) for x in range(19)])
        exif=Image.Exif()
        if tag is not None: exif[274]=tag
        image.save(src,quality=100,subsampling=0,exif=exif,icc_profile=profile)
        reference=ImageOps.exif_transpose(Image.open(src)).convert("RGB")
        convert(src,out)
        result=Image.open(out)
        assert result.size==reference.size
        assert max(abs(a-b) for a,b in zip(result.tobytes(),reference.tobytes()))<=2, tag
        assert result.info["icc_profile"]==profile
        convert(out,saved)
        convert(saved,again)
        assert Image.open(again).tobytes()==result.tobytes(), tag

    # Native 16-bit RGBA TIFF fixtures, independent of the production writer.
    for endian in ("<",">"):
        for tag in range(1,9):
            width,height=5,3
            pixels=[(0x1234+x+y*17,0x4321+x*3,0xabcd-y*7,(0,1,32768,65535)[(x+y)%4])
                    for y in range(height) for x in range(width)]
            entries=[]
            extra=bytearray()
            count=13
            start=8+2+count*12+4
            def add(key,kind,values):
                fmt={3:"H",4:"I",7:"B"}[kind]
                raw=struct.pack(endian+fmt*len(values),*values)
                if len(raw)>4:
                    field=struct.pack(endian+"I",start+len(extra))
                    extra.extend(raw)
                    if len(extra)%2: extra.append(0)
                else: field=raw.ljust(4,b"\0")
                entries.append(struct.pack(endian+"HHI",key,kind,len(values))+field)
            add(256,4,[width]); add(257,4,[height]); add(258,3,[16]*4)
            add(259,3,[1]); add(262,3,[2]); add(274,3,[tag])
            add(277,3,[4]); add(278,4,[height]); add(279,4,[width*height*8])
            add(284,3,[1]); add(338,3,[2]); add(34675,7,list(profile))
            add(273,4,[start+len(extra)])
            data=(b"II" if endian=="<" else b"MM")+struct.pack(endian+"HI",42,8)
            data+=struct.pack(endian+"H",count)+b"".join(sorted(entries,key=lambda e:struct.unpack_from(endian+"H",e)[0]))+bytes(4)+extra
            data+=b"".join(struct.pack(endian+"4H",*p) for p in pixels)
            src=root/"input.tif"
            src.write_bytes(data)
            convert(src,out)
            w,h,depth,color,rows,icc=decode(out.read_bytes())
            assert depth==16 and color==6 and icc==profile
            for c in range(4):
                plane=Image.new("I",(width,height))
                plane.putdata([p[c] for p in pixels])
                if tag in transposes: plane=plane.transpose(transposes[tag])
                assert (w,h)==plane.size
                actual=[int.from_bytes(row[x*8+c*2:x*8+c*2+2],"big") for row in rows for x in range(w)]
                assert actual==list(plane.getdata()),(endian,tag,c)
            convert(out,saved); convert(saved,again)
            assert decode(again.read_bytes())==decode(out.read_bytes())
