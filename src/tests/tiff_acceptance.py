"""V02a: independently decode every 8/16-bit TIFF sample, all 3 compressions."""
import json,os,struct,subprocess,sys,tempfile,zlib
from pathlib import Path
from PIL import Image
from png_roundtrip import chunk,decode
from tiff_pixels import pixels

def fixture(depth,alpha,profile):
    width,height=257,129;maximum=(1<<depth)-1;rows=[]
    for y in range(height):
        row=bytearray()
        for x in range(width):
            # High entropy + a deterministic ramp exercise code widths and low bits.
            values=[((x*2654435761+y*2246822519+c*3266489917)^(x*y*668265263))&maximum for c in range(3)]
            if alpha:values.append((0,1,maximum//2,maximum//2+1,maximum)[(x+y)%5])
            for v in values:row.extend(v.to_bytes(depth//8,'big'))
        rows.append(bytes(row))
    data=b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',width,height,depth,6 if alpha else 2,0,0,0))
    if profile:data+=chunk(b'iCCP',b'fixture\0\0'+zlib.compress(profile))
    data+=chunk(b'pHYs',struct.pack('>IIB',11811,5906,1))
    return data+chunk(b'IDAT',zlib.compress(b''.join(b'\0'+r for r in rows)))+chunk(b'IEND',b''),rows

def main():
    profile=(Path(os.environ['WINDIR'])/'System32/spool/drivers/color/sRGB Color Space Profile.icm').read_bytes();results=[];all_widths=set()
    with tempfile.TemporaryDirectory(prefix='aldibas-tiff-acceptance-') as temp:
        root=Path(temp);src=root/'input.png';tif=root/'output.tif';png=root/'roundtrip.png'
        for depth in (8,16):
            for alpha in (False,True):
                for icc in (False,True):
                    source,expected=fixture(depth,alpha,profile if icc else b'');src.write_bytes(source)
                    for compression in range(3):
                        subprocess.run([sys.argv[1],f'tiff{compression}',src,tif],check=True,timeout=15)
                        w,h,bits,channels,rows,tags,widths=pixels(tif)
                        assert (w,h,bits,channels)==(257,129,depth,4 if alpha else 3)
                        assert rows==expected,('independent pixels',depth,alpha,icc,compression)
                        assert tags.get(34675,b'')==(profile if icc else b'')
                        assert tags[296]==2 and abs(float(tags[282])-11811*.0254)<.001 and abs(float(tags[283])-5906*.0254)<.001
                        assert tags[259] in ((1,),(5,),(8,32946))[compression]
                        if depth==8:
                            with Image.open(tif) as im:assert im.convert('RGBA' if alpha else 'RGB').tobytes()==b''.join(expected)
                        # Also retain the existing product re-import/PNG roundtrip gate.
                        subprocess.run([sys.argv[1],'roundtrip',tif,png],check=True,timeout=15)
                        assert decode(png.read_bytes())==(w,h,depth,6 if alpha else 2,expected,profile if icc else b'')
                        assert src.read_bytes()==source
                        all_widths.update(widths);results.append(dict(depth=depth,alpha=alpha,icc=icc,compression=tags[259],predictor=tags.get(317,1),strips=len(tags[273]),bytes=tif.stat().st_size,lzw_widths=sorted(widths)))
        assert not list(root.glob('*.tmp'))
    assert all_widths=={9,10,11,12},('LZW width coverage',all_widths)
    print(json.dumps(dict(size=[257,129],cases=results),indent=2))

if __name__=='__main__':main()
