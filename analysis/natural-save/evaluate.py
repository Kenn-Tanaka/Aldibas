"""Optional Unsplash photo evaluation; no network and no product dependencies.
Usage: python evaluate.py natural_save_test.exe input-photo.jpg
Reference: decoded JPEG normalized for orientation, Lanczos reduced to long edge 7680.
PSNR full RGB; SSIM 7x7 uniform/population, C1=.01^2 C2=.03^2, 3px border excluded.
No universal quality gate: measured comparison, lossless/ICC/source integrity are exact gates.
"""
import hashlib,json,math,subprocess,sys
from pathlib import Path
import numpy as np
from PIL import Image,ImageOps,ImageDraw
HERE=Path(__file__).resolve().parent

def box(a):
    s=np.pad(a,((1,0),(1,0),(0,0))).cumsum(0).cumsum(1)
    return (s[7:,7:]-s[:-7,7:]-s[7:,:-7]+s[:-7,:-7])/49

def metrics(a,b):
    height,width=a.shape[:2];squared=0.;bias=np.zeros(3);ssim_sum=0.;count=0
    for y in range(0,height,64):
        x=a[y:y+64].astype(float)/255;z=b[y:y+64].astype(float)/255
        squared+=np.sum((x-z)**2);bias+=np.sum(z-x,axis=(0,1))
    for y in range(0,height-6,64):
        end=min(y+64,height-6);x=a[y:end+6].astype(float)/255;z=b[y:end+6].astype(float)/255
        ma=box(x);mb=box(z);va=np.maximum(0,box(x*x)-ma*ma);vb=np.maximum(0,box(z*z)-mb*mb);cov=box(x*z)-ma*mb
        values=(2*ma*mb+.01**2)*(2*cov+.03**2)/((ma*ma+mb*mb+.01**2)*(va+vb+.03**2));ssim_sum+=np.sum(values);count+=values.size
    mse=squared/a.size
    return dict(psnr_db=10*math.log10(1/mse) if mse else None,ssim=float(ssim_sum/count),mean_rgb_bias=(bias/(height*width)).tolist())

if __name__=='__main__':
    original=Path(sys.argv[2]);output=HERE/'output';output.mkdir(exist_ok=True)
    with Image.open(original) as opened:
        size=opened.size;profile=opened.info.get('icc_profile',b'');image=ImageOps.exif_transpose(opened).convert('RGB');image.thumbnail((7680,7680),Image.Resampling.LANCZOS)
    assert profile,'explicit source ICC required'
    reference=output/'reference.png';image.save(reference,icc_profile=profile);a=np.asarray(image);rows=[];montage=Image.new('RGB',(5*256,3*280),'white');draw=ImageDraw.Draw(montage)
    crops=[(400,220),(2800,1600),(6400,2700)]
    for col,(fmt,quality,lossless) in enumerate([('png',100,False),('jpeg',90,False),('webp',60,False),('webp',80,False),('webp',90,False),('webp',80,True)]):
        if fmt=='png':actual=image;label='Reference';record=dict(format='reference',bytes=reference.stat().st_size)
        else:
            path=output/f'{fmt}-{quality}-{int(lossless)}.{"jpg" if fmt=="jpeg" else "webp"}'
            run=subprocess.run([sys.argv[1],str(reference),str(path),str(quality),'4',str(int(lossless))],capture_output=True,text=True,check=True,timeout=240);record=json.loads(run.stdout);actual=Image.open(path);actual.load();assert actual.info.get('icc_profile')==profile
            b=np.asarray(actual.convert('RGB'));assert a.shape==b.shape
            if lossless:assert np.array_equal(a,b)
            record.update(format=fmt,quality=quality,method=4 if fmt=='webp' else None,lossless=lossless,**metrics(a,b));rows.append(record);label=f'{fmt} q{quality}'+(' lossless' if lossless else '')
        # Lossless is identical, so montage shows reference + four lossy outputs at 1:1.
        if col<5:
            for row,(x,y) in enumerate(crops):montage.paste(actual.crop((x,y,x+256,y+256)),(col*256,row*280+24));draw.text((col*256+4,row*280+4),label,fill='black')
        print(label,record,flush=True)
    receipt=dict(source=str(original.name),source_sha256=hashlib.sha256(original.read_bytes()).hexdigest(),original_size=size,evaluation_size=image.size,icc_sha256=hashlib.sha256(profile).hexdigest(),reference_png_bytes=reference.stat().st_size,crops=crops,results=rows)
    (HERE/'results.json').write_text(json.dumps(receipt,indent=2)+'\n',encoding='utf-8');montage.save(HERE/'comparison.png')
