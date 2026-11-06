from pathlib import Path
import io
import os
import subprocess
import sys
import tempfile
from PIL import Image, ImageCms
from gif_color import fixture,profile
with tempfile.TemporaryDirectory(prefix='aldibas-display-color-',dir=os.environ.get('TEMP')) as folder:
    root=Path(folder)
    count=0
    for depth in (8,16):
        for alpha in (False,True):
            for gamma in (1.0,2.2):
                icc=profile(gamma)
                rgb=(64,128,192)
                src,out=root/'source.png',root/'display.png'
                src.write_bytes(fixture(depth,alpha,rgb,icc))
                original=src.read_bytes()
                subprocess.run([sys.argv[1],str(src),str(out)],check=True,timeout=15)
                assert src.read_bytes()==original
                srgb=ImageCms.profileToProfile(Image.new('RGB',(1,1),rgb),ImageCms.ImageCmsProfile(io.BytesIO(icc)),ImageCms.createProfile('sRGB'),outputMode='RGB',renderingIntent=1).getpixel((0,0))
                expected=tuple(round((v/255)**(1/g)*255) for v,g in zip(srgb,(2,.5,1)))
                with Image.open(out) as im:
                    actual=im.convert('RGBA').getpixel((4,0))
                    assert all(abs(a-b)<=3 for a,b in zip(actual[:3],expected)),(depth,alpha,gamma,actual,expected)
                    assert actual[3]==255
                count+=1
    print(f'ICC to sRGB then display gamma independently verified: {count} outputs')
