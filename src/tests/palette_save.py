import io
import subprocess
import sys
import tempfile
from pathlib import Path
from PIL import Image, ImageCms
from gif_color import fixture, profile

with tempfile.TemporaryDirectory() as d:
    root=Path(d)
    subprocess.run([sys.argv[1],d],check=True)
    for ext in ('png','gif'):
        with Image.open(root/('perceptual.'+ext)) as im:
            assert im.mode == 'P' and im.size == (4,1)
            rgba=list(im.convert('RGBA').getdata())
            assert [p[3] for p in rgba]==([0,64,128,255] if ext=='png' else [0,0,255,255]),(ext,rgba)
            assert rgba[2][:3]==(0,255,0) and rgba[3][:3]==(0,0,255),(ext,rgba)
    srgb=ImageCms.ImageCmsProfile(ImageCms.createProfile('sRGB'))
    for depth in (8,16):
        for gamma in (1,1.8):
            icc=profile(gamma)
            source=root/'source.png'
            raw=fixture(depth,True,(64,128,192),icc,width=5)
            source.write_bytes(raw)
            subprocess.run([sys.argv[1],d,source],check=True,timeout=30)
            assert source.read_bytes()==raw
            expected=ImageCms.profileToProfile(Image.new('RGB',(1,1),(64,128,192)),
                ImageCms.ImageCmsProfile(io.BytesIO(icc)),srgb,renderingIntent=1).getpixel((0,0))
            for ext in ('png','gif'):
                with Image.open(root/('perceptual.'+ext)) as im:
                    assert im.mode=='P' and not im.info.get('icc_profile',b'')
                    rgba=list(im.convert('RGBA').getdata())
                    expected_alpha=[0,0,127,128,255] if ext=='png' else [0,0,0,255,255]
                    assert [p[3] for p in rgba]==expected_alpha,(depth,gamma,ext,rgba)
                    for p in rgba:
                        if p[3]:
                            assert max(abs(p[c]-expected[c]) for c in range(3))<=4,(depth,gamma,ext,p,expected)
