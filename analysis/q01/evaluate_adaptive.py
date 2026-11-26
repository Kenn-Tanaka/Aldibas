"""Q01 palette allocation stress: synthetic assets; no network or product edits.
Usage: python evaluate_adaptive.py palette_candidate_file_experiment.exe
"""
import hashlib
import json
import subprocess
import sys
import tempfile
from pathlib import Path
import numpy as np
from PIL import Image,ImageDraw

HERE=Path(__file__).resolve().parent
exe=Path(sys.argv[1])
W,H=192,128

def make_asset(opaque_pct,rich_group):
    rng=np.random.default_rng(7158+opaque_pct)
    total=W*H; order=rng.permutation(total); transparent=total//10
    visible=total-transparent; opaque_count=round(visible*opaque_pct/100)
    alpha=np.zeros(total,dtype=np.uint8)
    op=order[transparent:transparent+opaque_count]; semi=order[transparent+opaque_count:]
    alpha[op]=255
    alpha[semi]=rng.integers(2,255,size=len(semi),dtype=np.uint8)
    simple=np.array([[24,60,160],[232,160,30],[50,200,80],[230,60,110]],dtype=np.uint8)
    rgb=simple[np.arange(total)%len(simple)].copy()
    rich=op if rich_group=='opaque' else semi
    rgb[rich]=rng.integers(0,256,size=(len(rich),3),dtype=np.uint8)
    return np.column_stack((rgb,alpha)).reshape(H,W,4)

def linear(rgb):
    x=rgb.astype(np.float64)/255
    return np.where(x<=.04045,x/12.92,((x+.055)/1.055)**2.4)

def comp(image,bg):
    rgb=image[:,:,:3].astype(float);a=image[:,:,3:4].astype(float)/255
    return Image.fromarray(np.rint(rgb*a+bg*(1-a)).clip(0,255).astype(np.uint8),'RGB')

records=[];chosen={}
with tempfile.TemporaryDirectory() as tmp:
    inp=Path(tmp)/'input.rgba';out=Path(tmp)/'output.rgba'
    for percent in (1,10,50,90,99):
        for rich in ('opaque','semi'):
            image=make_asset(percent,rich);inp.write_bytes(image.tobytes());before=hashlib.sha256(inp.read_bytes()).hexdigest()
            a=image[:,:,3].astype(np.int16);op=a==255;sm=(a>0)&(a<255);tr=a==0
            ref=linear(image[:,:,:3]);af=a[:,:,None]/255
            for colors in (16,256):
                for strength in (0,50,100):
                    for serp in (0,1):
                        for mode in (0,4,5,6):
                            run=subprocess.run([str(exe),str(inp),str(out),str(W),str(H),str(colors),str(strength),str(serp),str(mode)],capture_output=True,text=True,check=True,timeout=60)
                            elapsed,count=run.stdout.split();data=out.read_bytes();assert len(data)==W*H*4
                            result=np.frombuffer(data,dtype=np.uint8).reshape(H,W,4).copy();b=result[:,:,3].astype(np.int16);br=linear(result[:,:,:3]);bf=b[:,:,None]/255
                            assert not np.any(b[tr]) and (mode==0 or np.all(b[op]==255))
                            diff=b-a
                            records.append({'opaque_percent':percent,'rich_group':rich,'colors':colors,'strength':strength,'serpentine':serp,'mode':mode,'palette':int(count),'seconds':float(elapsed),'input_sha256':before,'opaque_count':int(op.sum()),'semi_count':int(sm.sum()),'alpha_mae':float(np.abs(diff).mean()),'semi_alpha_mae':float(np.abs(diff[sm]).mean()),'opaque_bad':int(np.count_nonzero(b[op]!=255)), 'opaque_rgb_mae':float(np.abs(br[op]-ref[op]).mean()),'black_mae':float(np.abs(br*bf-ref*af).mean()),'white_mae':float(np.abs(br*bf+1-bf-ref*af-1+af).mean()),'used_opaque_colors':len(np.unique(result[b==255],axis=0)),'used_semi_colors':len(np.unique(result[(b>0)&(b<255)],axis=0))})
                            if percent in (10,90) and rich=='opaque' and colors==16 and strength==100 and serp==1 and mode in (0,4,5,6):chosen[(percent,mode)]=result
            assert hashlib.sha256(inp.read_bytes()).hexdigest()==before
            if percent in (10,90) and rich=='opaque':chosen[(percent,'input')]=image
for percent in (10,90):
    tilew,tileh=W,H;canvas=Image.new('RGB',(tilew*5,(tileh+24)*2),'white');draw=ImageDraw.Draw(canvas)
    for row,bg in enumerate((0,255)):
        for col,(name,key) in enumerate((('Reference','input'),('Current',0),('Quarter cap',4),('Minimal',5),('Adaptive',6))):
            draw.text((col*tilew+3,row*(tileh+24)+3),f'{name} / bg {bg}',fill='black')
            canvas.paste(comp(chosen[(percent,key)],bg),(col*tilew,row*(tileh+24)+24))
    canvas.save(HERE/f'adaptive-distribution-{percent}-opaque.png')
(HERE/'adaptive-distribution-results.json').write_text(json.dumps({'seed':'7158+opaque_pct','mode_mapping':{'0':'current','2':'opaque proportional/exhaustive','3':'opaque proportional/alpha-tag','4':'quarter cap/alpha-tag','5':'minimal promotion/alpha-tag','6':'sampled color-aware promotion/alpha-tag'},'records':records},indent=2)+'\n',encoding='utf-8')
print(f'{len(records)} conditions completed')
