"""V01 automated save acceptance. Independent Pillow decoding, fixed synthetic gates.

Lossy quality gates are scoped to this smooth RGB fixture, not arbitrary photos:
JPEG q>=37 >=25 dB; WebP q0 >=18 dB, q15 >=22 dB, q90/100 >=30 dB.
PSNR excludes fully transparent RGB; alpha/ICC/dpi and JPEG tables are separate gates.
"""
import io,json,math,subprocess,sys,tempfile
from pathlib import Path
from PIL import Image

def psnr(reference,actual,alpha):
    errors=[(a-b)**2 for i,(a,b) in enumerate(zip(reference,actual)) if alpha[i//3]]
    mse=sum(errors)/len(errors)
    return 10*math.log10(255**2/mse) if mse else None

results=[]
with tempfile.TemporaryDirectory(prefix='aldibas-save-acceptance-') as temporary:
    root=Path(temporary)
    for depth in (8,16):
        for webp in (False,True):
            folder=root/f'{depth}-{int(webp)}'
            subprocess.run([sys.argv[1],str(depth),str(int(webp)),str(folder)],check=True,timeout=40)
            for item in range(6):
                output=folder/f'{item}.{"webp" if webp else "jpg"}'
                with Image.open(folder/f'{item}-reference.png') as reference,Image.open(output) as actual:
                    reference.load();actual.load()
                    assert actual.size==reference.size==(128,96)
                    assert actual.info['icc_profile']==reference.info['icc_profile']
                    if webp:
                        q,method,lossless=((15,0,False),(90,6,False),(35,0,True),(90,6,True),(0,4,False),(100,4,False))[item]
                        a=actual.convert('RGBA');r=reference.convert('RGBA');alpha=r.getchannel('A').tobytes()
                        assert a.getchannel('A').tobytes()==alpha
                        if lossless:assert a.tobytes()==r.tobytes(),('lossless hidden RGB',depth,item)
                        # libwebp stores density as minimal EXIF rather than Pillow's dpi hint.
                        exif=actual.getexif();assert all(abs(float(exif[tag])-dpi)<.001 for tag,dpi in zip((282,283),reference.info['dpi'])) and exif[296]==2
                        threshold=18 if q==0 else 22 if q==15 else 30
                    else:
                        q=37 if item%2 else 91;method=None;lossless=False;alpha=bytes([255])*(128*96);r=reference.convert('RGB');a=actual.convert('RGB')
                        assert actual.layer[0][1:3]==((1,1),(2,1),(2,2))[item//2]
                        assert bool(actual.info.get('progressive'))==bool(item%2)
                        probe=io.BytesIO();Image.new('RGB',(8,8)).save(probe,format='JPEG',quality=q)
                        with Image.open(io.BytesIO(probe.getvalue())) as expected:
                            tables=expected.quantization
                            # Bundled IJG 9f jcparam.c uses chroma DC base 16;
                            # Pillow/libjpeg-turbo's usual base is 17.
                            scale=5000//q if q<50 else 200-2*q
                            tables[1][0]=min(255,max(1,(16*scale+50)//100))
                            assert actual.quantization==tables,(depth,item,q,'quantization tables')
                        exif=actual.getexif();assert all(abs(float(exif[tag])-dpi)<.001 for tag,dpi in zip((282,283),reference.info['dpi']))
                        threshold=25
                    score=psnr(r.convert('RGB').tobytes(),a.convert('RGB').tobytes(),alpha)
                    assert score is None or score>=threshold,(depth,webp,item,score,threshold)
                    results.append(dict(depth=depth,format='webp' if webp else 'jpeg',item=item,quality=q,method=method,lossless=lossless,bytes=output.stat().st_size,psnr_db=score,minimum_psnr_db=threshold))
            assert len(list(folder.glob('*.jpg' if not webp else '*.webp')))==6,'preview output leaked'
            assert not list(folder.glob('*.tmp')),'temporary output leaked'
print(json.dumps(dict(conditions='128x96 synthetic encoded RGB, alpha 0/128/255, ICC sRGB, dpi 300x150; PSNR visible pixels only',cases=results),indent=2))
