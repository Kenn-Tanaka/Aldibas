"""Compare Q01 candidates on project icon and a photo with synthetic alpha.
Usage: python evaluate_adaptive_assets.py EXE ICON PHOTO
No network; raw working images are temporary. Metrics are not acceptance gates.
"""
import hashlib
import json
import subprocess
import sys
import tempfile
from pathlib import Path
import numpy as np
from PIL import Image, ImageDraw, ImageOps

HERE=Path(__file__).resolve().parent
exe,icon_path,photo_path=map(Path,sys.argv[1:4])
icon_hash=hashlib.sha256(icon_path.read_bytes()).hexdigest()
photo_hash=hashlib.sha256(photo_path.read_bytes()).hexdigest()
with Image.open(icon_path) as im: icon=im.convert('RGBA')
with Image.open(photo_path) as im:
    photo=ImageOps.exif_transpose(im).convert('RGB');photo.thumbnail((384,384),Image.Resampling.LANCZOS)
photo=np.asarray(photo); h,w=photo.shape[:2]
y,x=np.mgrid[0:h,0:w];radius=np.sqrt(((x-(w-1)/2)/(w*.47))**2+((y-(h-1)/2)/(h*.47))**2)
alpha=np.rint(np.clip((1-radius)/.24,0,1)*255).astype(np.uint8)
photo_rgba=np.dstack((photo,alpha))
inputs=[('project_icon',np.asarray(icon)),('photo_synthetic_alpha',photo_rgba)]

def linear(rgb):
    a=rgb.astype(np.float64)/255
    return np.where(a<=.04045,a/12.92,((a+.055)/1.055)**2.4)
def comp8(rgba,bg):
    rgb=rgba[:,:,:3].astype(np.float64);a=rgba[:,:,3:4].astype(np.float64)/255
    return Image.fromarray(np.rint(rgb*a+bg*(1-a)).clip(0,255).astype(np.uint8),'RGB')

records=[]; thumbnails={}
with tempfile.TemporaryDirectory() as temp:
    path=Path(temp);source=path/'input.rgba';out=path/'output.rgba'
    for name,original in inputs:
        h,w=original.shape[:2];source.write_bytes(original.tobytes());src_hash=hashlib.sha256(source.read_bytes()).hexdigest()
        orig_a=original[:,:,3].astype(np.int16);ref=linear(original[:,:,:3]);af=orig_a[:,:,None]/255.0
        opaque=orig_a==255; transparent=orig_a==0
        for colors in (2,3,16,64,256):
            for strength in (0,50,100):
                for serp in (0,1):
                    for mode in (0,4,5,6):
                        proc=subprocess.run([str(exe),str(source),str(out),str(w),str(h),str(colors),str(strength),str(serp),str(mode)],capture_output=True,text=True,check=True,timeout=60)
                        elapsed,count=proc.stdout.split();raw=out.read_bytes();assert len(raw)==w*h*4
                        decoded=np.frombuffer(raw,dtype=np.uint8).reshape((h,w,4)).copy(); a=decoded[:,:,3].astype(np.int16);actual=linear(decoded[:,:,:3]);bf=a[:,:,None]/255.0
                        assert not np.any(a[transparent]) and (mode==0 or np.all(a[opaque]==255))
                        delta=a-orig_a;black=float(np.abs(actual*bf-ref*af).mean());white=float(np.abs(actual*bf+1-bf-ref*af-1+af).mean())
                        records.append({'asset':name,'colors':colors,'strength':strength,'serpentine':serp,'mode':mode,'palette':int(count),'seconds':float(elapsed),'alpha_mae':float(np.abs(delta).mean()),'alpha_bias':float(delta.mean()),'black_mae':black,'white_mae':white,'opaque_bad':int(np.count_nonzero(a[opaque]!=255)),'opaque_count':int(opaque.sum()),'used_opaque_colors':int(len(np.unique(decoded[a==255],axis=0))),'used_semitransparent_colors':int(len(np.unique(decoded[(a>0)&(a<255)],axis=0)))})
                        if strength==100 and serp==1 and colors in (2,3,16,256) and mode in (0,4,5,6):thumbnails[(name,colors,mode)]=decoded
        assert hashlib.sha256(source.read_bytes()).hexdigest()==src_hash
        for bg in (0,255):
            labels=['Reference']+[f'{colors} {label}' for colors in (2,3,16,256) for label in ('current','capped','minimal','adaptive')]
            tile=160; canvas=Image.new('RGB',(tile*5,(tile+22)*4),'white');draw=ImageDraw.Draw(canvas)
            images=[original]+[thumbnails[(name,colors,mode)] for colors in (2,3,16,256) for mode in (0,4,5,6)]
            for i,(label,im) in enumerate(zip(labels,images)):
                rendered=comp8(im,bg);rendered.thumbnail((tile,tile),Image.Resampling.NEAREST)
                col=i%5;row=i//5;draw.text((col*tile+3,row*(tile+22)+2),label,fill='black');canvas.paste(rendered,(col*tile,row*(tile+22)+22))
            canvas.save(HERE/f'adaptive-asset-{name}-bg{bg}.png')
assert hashlib.sha256(icon_path.read_bytes()).hexdigest()==icon_hash
assert hashlib.sha256(photo_path.read_bytes()).hexdigest()==photo_hash
receipt={'icon_sha256':icon_hash,'photo_sha256':photo_hash,'photo_alpha':'synthetic radial feather',
         'mode_mapping':{'0':'current','1':'multiple opaque, original cache','2':'multiple opaque, exhaustive','3':'multiple opaque, alpha-tagged cache','4':'opaque allocation capped at one quarter, alpha-tagged cache','5':'minimum opaque allocation','6':'adaptive allocation'},'records':records}
(HERE/'adaptive-asset-results.json').write_text(json.dumps(receipt,indent=2)+'\n',encoding='utf-8')
print(f'{len(records)} conditions completed')
