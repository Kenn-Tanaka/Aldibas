"""TIFF preserves native samples, alpha and ICC across all compression modes."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
from PIL import Image
from png_roundtrip import fixture, decode

with tempfile.TemporaryDirectory() as folder:
    root=Path(folder)
    src, tif, out=[root/name for name in ("input.png","image.tif","output.png")]
    profile=(Path(os.environ["WINDIR"])/"System32/spool/drivers/color/sRGB Color Space Profile.icm").read_bytes()
    for depth in (8,16):
        for alpha in (False,True):
            original, rows=fixture(depth,alpha,profile)
            src.write_bytes(original)
            for compression, tag in enumerate((1,5,8)):
                subprocess.run([sys.argv[1],f"tiff{compression}",src,tif],check=True)
                with Image.open(tif) as image:
                    assert image.tag_v2[258] == (depth,)*(4 if alpha else 3)
                    assert image.tag_v2[259] in ((8,32946) if tag==8 else (tag,))
                    assert image.tag_v2[34675] == profile
                subprocess.run([sys.argv[1],"roundtrip",tif,out],check=True)
                assert decode(out.read_bytes()) == (6,4,depth,6 if alpha else 2,rows,profile), (depth,alpha,compression)
