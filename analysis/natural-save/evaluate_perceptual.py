"""Evaluate perceptual indexed output on a locally supplied photo; no network.
Usage: python evaluate_perceptual.py palette_photo_save_test.exe source.jpg
Full images stay in ignored output/perceptual; metrics are not quality gates.
"""
import hashlib
import json
import subprocess
import sys
from pathlib import Path
import numpy as np
from PIL import Image, ImageDraw, ImageOps
from evaluate import metrics

HERE=Path(__file__).resolve().parent
source=Path(sys.argv[2]); out=HERE/'output'/'perceptual'; out.mkdir(parents=True,exist_ok=True)
source_sha=hashlib.sha256(source.read_bytes()).hexdigest()
with Image.open(source) as im:
    icc=im.info.get('icc_profile',b'')
    reference=ImageOps.exif_transpose(im).convert('RGB')
    reference.thumbnail((1536,1536),Image.Resampling.LANCZOS)
assert icc and min(reference.size)>=256
path=out/'reference.png';reference.save(path,icc_profile=icc)
ref_sha=hashlib.sha256(path.read_bytes()).hexdigest()
run=subprocess.run([sys.argv[1],str(path),str(out)],capture_output=True,text=True,check=True,timeout=180)
assert hashlib.sha256(source.read_bytes()).hexdigest()==source_sha
assert hashlib.sha256(path.read_bytes()).hexdigest()==ref_sha
r=np.asarray(reference);w,h=reference.size
positions=[(w//12,h//8),(w//3,h//2),(w-286,h-286)]
montage=Image.new('RGB',(4*256,3*280),'white');draw=ImageDraw.Draw(montage)
records=[]
for colors in (16,64,256):
    for strength in (0,100):
        decoded=[]
        for ext in ('png','gif'):
            p=out/f'{colors}-{strength}.{ext}'
            with Image.open(p) as im:
                assert im.mode=='P' and im.size==reference.size and im.n_frames==1
                assert not im.info.get('icc_profile',b'')
                rgb=im.convert('RGB'); a=np.asarray(rgb)
                assert len(np.unique(np.asarray(im)))<=colors
                decoded.append(a.copy())
                records.append({'colors':colors,'strength':strength,'format':ext,'bytes':p.stat().st_size,
                                **metrics(r,a)})
                if ext=='png' and strength==100:
                    for row,(x,y) in enumerate(positions):montage.paste(rgb.crop((x,y,x+256,y+256)),(((16,64,256).index(colors)+1)*256,row*280+24))
        different=float(np.mean(np.any(decoded[0]!=decoded[1],axis=2)))
        records[-2]["different_from_other_format_fraction"]=different
        records[-1]["different_from_other_format_fraction"]=different
for row,(x,y) in enumerate(positions):
    montage.paste(reference.crop((x,y,x+256,y+256)),(0,row*280+24))
    for col,label in enumerate(('Reference','16 colors','64 colors','256 colors')):draw.text((col*256+4,row*280+4),label,fill='black')
receipt={'source':source.name,'source_sha256':source_sha,'reference_sha256':ref_sha,'size':reference.size,
         'icc_sha256':hashlib.sha256(icc).hexdigest(),'crops':positions,'save_seconds_log':run.stdout.strip().splitlines(),'outputs':records}
(HERE/'perceptual-results.json').write_text(json.dumps(receipt,indent=2)+'\n',encoding='utf-8')
montage.save(HERE/'perceptual-comparison.png')
print(json.dumps(receipt,indent=2))
