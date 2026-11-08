"""Compare indexed export on the locally supplied photo; no network access.

Usage: python evaluate_indexed.py gif_color_test.exe input-photo.jpg
Generated full-size outputs stay under ignored output/indexed; the montage and
measurements are retained for review. This is a comparison, not a quality gate.
"""
import hashlib,json,subprocess,sys
from pathlib import Path
import numpy as np
from PIL import Image,ImageDraw,ImageOps
from evaluate import metrics

HERE=Path(__file__).resolve().parent
source=Path(sys.argv[2]); out=HERE/'output'/'indexed';out.mkdir(parents=True,exist_ok=True)
source_bytes=source.read_bytes()
with Image.open(source) as image:
    icc=image.info.get('icc_profile',b'');reference=ImageOps.exif_transpose(image).convert('RGB')
    reference.thumbnail((1536,1536),Image.Resampling.LANCZOS)
assert icc and min(reference.size)>=256
path=out/'reference.png';reference.save(path,icc_profile=icc)
ref_bytes=path.read_bytes();subprocess.run([sys.argv[1],str(path),str(out)],check=True,timeout=90)
assert path.read_bytes()==ref_bytes and source.read_bytes()==source_bytes
a=np.asarray(reference);w,h=reference.size
positions=[(w//12,h//8),(w//3,h//2),(w-256-30,h-256-30)]
montage=Image.new('RGB',(4*256,3*280),'white');draw=ImageDraw.Draw(montage)
labels=['Reference','None','Ordered 8x8','Error diffusion'];outputs=[]
for dither in range(3):
    for ext in ('gif','png'):
        p=out/f'{dither}-0.{ext}'
        with Image.open(p) as encoded:
            assert encoded.mode=='P' and encoded.size==reference.size and encoded.n_frames==1
            assert encoded.info.get('icc_profile',b'')==(icc if ext=='png' else b'')
            actual=encoded.convert('RGB');b=np.asarray(actual)
            record=dict(dither=labels[dither+1],format=ext,bytes=p.stat().st_size,**metrics(a,b));outputs.append(record)
            if ext=='png':
                for row,(x,y) in enumerate(positions):montage.paste(actual.crop((x,y,x+256,y+256)),((dither+1)*256,row*280+24))
for row,(x,y) in enumerate(positions):
    montage.paste(reference.crop((x,y,x+256,y+256)),(0,row*280+24))
    for col,label in enumerate(labels):draw.text((col*256+4,row*280+4),label,fill='black')
receipt=dict(source=source.name,source_sha256=hashlib.sha256(source_bytes).hexdigest(),size=reference.size,icc_sha256=hashlib.sha256(icc).hexdigest(),crops=positions,outputs=outputs)
(HERE/'indexed-results.json').write_text(json.dumps(receipt,indent=2)+'\n',encoding='utf-8')
montage.save(HERE/'indexed-comparison.png')
print(json.dumps(receipt,indent=2))
