"""Read-only monitor tests and independent LittleCMS output comparison."""
from pathlib import Path
import io
import os
import subprocess
import sys
import tempfile
from PIL import Image, ImageCms
from gif_color import fixture, profile

def main():
    count = 0
    with tempfile.TemporaryDirectory(prefix='aldibas-monitor-',dir=os.environ.get('TEMP')) as folder:
        root = Path(folder)
        linear, target = profile(1.0), profile(1.8)
        (root/'linear.icc').write_bytes(linear)
        (root/'gamma.icc').write_bytes(target)
        (root/'bad.icc').write_bytes(b'not an ICC')
        gray = bytearray(target)
        gray[16:20] = b'GRAY'
        (root/'gray.icc').write_bytes(gray)
        bad = bytearray(target)
        bad[132:136] = b'fail'
        (root/'bad-tags.icc').write_bytes(bad)
        with (root/'oversized.icc').open('wb') as f:
            f.truncate(16*1024*1024+1)
        subprocess.run([sys.argv[1],'--check',root],check=True,timeout=40)
        for depth in (8,16):
            for alpha in (False,True):
                for embedded in (b'',linear,profile(2.2)):
                    for gamma in (False,True):
                        rgb=(64,128,192)
                        src,out=root/'source.png',root/'display.png'
                        src.write_bytes(fixture(depth,alpha,rgb,embedded))
                        original=src.read_bytes()
                        subprocess.run([sys.argv[1],'--convert',src,root/'gamma.icc',out,str(int(gamma))],check=True,timeout=15)
                        source=ImageCms.ImageCmsProfile(io.BytesIO(embedded)) if embedded else ImageCms.createProfile('sRGB')
                        expected=ImageCms.profileToProfile(Image.new('RGB',(1,1),rgb),source,ImageCms.ImageCmsProfile(io.BytesIO(target)),outputMode='RGB',renderingIntent=1).getpixel((0,0))
                        if gamma:
                            expected=tuple(round((v/255)**(1/g)*255) for v,g in zip(expected,(2,.5,1)))
                        with Image.open(out) as image:
                            actual=image.convert('RGBA').getpixel((4,0))
                            assert all(abs(a-b)<=3 for a,b in zip(actual[:3],expected)),(depth,alpha,gamma,actual,expected)
                            assert actual[3]==255
                        assert src.read_bytes()==original
                        count+=1
        if len(sys.argv)>2:
            for depth in (8,16):
                for alpha in (0,1):
                    subprocess.run([sys.argv[2],root,str(depth),str(alpha)],check=True,timeout=45)
    print(f'Independent ICC monitor destination checks passed: {count}')

if __name__=='__main__':
    main()
