"""Validate wallpaper color conversion with independent LittleCMS, without setting it."""
from pathlib import Path
import io
import os
import subprocess
import sys
import tempfile
from PIL import Image, ImageCms
from gif_color import profile, fixture

with tempfile.TemporaryDirectory(prefix='aldibas-wallpaper-color-', dir=os.environ.get('TEMP')) as folder:
    root = Path(folder)
    count = 0
    for depth in (8,16):
        for alpha in (False,True):
            for gamma in (1.0,2.2):
                icc = profile(gamma)
                rgb = (64,128,192)
                source, output = root/'source.png', root/'wallpaper.bmp'
                source.write_bytes(fixture(depth,alpha,rgb,icc))
                original = source.read_bytes()
                subprocess.run([sys.argv[1],str(source),str(output)],check=True,timeout=15)
                assert source.read_bytes() == original
                converted = ImageCms.profileToProfile(Image.new('RGB',(1,1),rgb),ImageCms.ImageCmsProfile(io.BytesIO(icc)),ImageCms.createProfile('sRGB'),outputMode='RGB',renderingIntent=1).getpixel((0,0))
                maximum = (1<<depth)-1
                samples = (0,1,maximum//2,maximum//2+1,maximum)
                with Image.open(output) as result:
                    for x in range(result.width):
                        a = samples[x%5]/maximum if alpha else 1
                        expected = tuple(round(v*a+255*(1-a)) for v in converted)
                        actual = result.convert('RGB').getpixel((x,0))
                        assert all(abs(v-e)<=3 for v,e in zip(actual,expected)),(depth,alpha,gamma,x,actual,expected)
                count += 1
    print(f'Wallpaper ICC and alpha independently verified: {count} outputs; system settings untouched')
