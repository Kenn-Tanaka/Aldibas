"""Native Hampel/median vs independent full-sort NumPy reference and clean RGB.
Evaluation-only numpy/Pillow; neither is a product dependency.
"""
import importlib.util,json,struct,subprocess,sys,tempfile
from pathlib import Path
import numpy as np
from PIL import Image,ImageDraw
from numpy.lib.stride_tricks import sliding_window_view
HERE=Path(__file__).resolve().parent
spec=importlib.util.spec_from_file_location('sg_metrics',HERE.parent/'sg/evaluate.py');base=importlib.util.module_from_spec(spec);spec.loader.exec_module(base)
def windows(image,side):
    r=side//2;p=np.pad(image,((r,r),(r,r),(0,0)),mode='edge')
    return sliding_window_view(p,(side,side),axis=(0,1)).transpose(0,1,3,4,2).reshape(96,96,side*side,3)
def light(bgr):return .2126*bgr[...,2]+.7152*bgr[...,1]+.0722*bgr[...,0]
def reference(image,w,side,mode,k,minimum,maximum):
    if mode in (0,2):
        med=np.median(w,axis=2)
        if mode==2:return med,None
        mad=np.median(np.abs(w-med[:,:,None,:]),axis=2);outlier=np.abs(image-med)>np.maximum(k*1.4826*mad,minimum*maximum/255)
        return np.where(outlier,med,image),np.any(outlier,axis=2)
    y=light(w);m=np.median(y,axis=2);mad=np.median(np.abs(y-m[:,:,None]),axis=2);outlier=np.abs(light(image)-m)>np.maximum(k*1.4826*mad,minimum*maximum/255)
    difference=np.abs(y-m[:,:,None]);ties=difference==np.min(difference,axis=2,keepdims=True)
    yy,xx=np.mgrid[:96,:96];r=side//2;distance=np.stack([(np.clip(xx+dx,0,95)-xx)**2+(np.clip(yy+dy,0,95)-yy)**2 for dy in range(-r,r+1) for dx in range(-r,r+1)],axis=2)
    best=np.argmin(np.where(ties,distance,999),axis=2)
    candidate=np.take_along_axis(w,best[:,:,None,None],axis=2)[:,:,0,:]
    return np.where(outlier[:,:,None],candidate,image),outlier
if __name__=='__main__':
    yy,xx=np.mgrid[:96,:96];rng=np.random.default_rng(20261106);shape=(96,96,3)
    gradient=np.stack([.2+.2*xx/95,.25+.15*yy/95,.45+.15*(xx>47)],axis=-1)
    fine=np.full(shape,100/255);structure=np.zeros((96,96),bool);structure[32,16:80]=True;structure[12:84,17]=True
    for y,x in ((15,62),(76,52),(20,82)):structure[y,x]=True
    fine[structure]=.9;fine[48:88,36:88,1]+=.08*((xx[48:88,36:88]//2+yy[48:88,36:88]//2)%2)
    palette=np.array([[.85,.1,.1],[.1,.85,.1],[.1,.1,.85]])
    clean_color=palette[(xx//3+yy//3)%3]
    fixtures={}
    for name,clean,rate,features in [('impulses',gradient,.03,np.zeros((96,96),bool)),('fine_structures',fine,.02,structure),('clean_color_texture',clean_color,0,np.ones((96,96),bool))]:
        noise=(rng.random((96,96))<rate)&~features;signal=clean.copy();signal[noise]=rng.integers(0,2,np.count_nonzero(noise))[:,None];fixtures[name]=(clean,signal,noise,features)
    gray=np.full(shape,100/255);noise=rng.random((96,96))<.03;signal=gray.copy();signal[noise]=np.array([153,100,82])/255;fixtures['equal_lightness']=(gray,signal,noise,np.zeros((96,96),bool))
    montage=Image.new('RGB',(5*192,4*210),'white');draw=ImageDraw.Draw(montage);results=[];comparisons=0
    for row,(name,(clean,signal,noise,features)) in enumerate(fixtures.items()):
        for depth in (8,16):
            maximum=2**depth-1;dtype=np.dtype('u1' if depth==8 else '<u2');target=np.floor(clean*maximum+.5).astype(dtype);input=np.floor(signal*maximum+.5).astype(dtype);native=input.astype(float)
            record=dict(fixture=name,depth=depth,known_noise_pixels=int(np.sum(noise)),input=base.metrics(target/maximum,input/maximum),filters=[]);displays=[target/maximum,input/maximum]
            with tempfile.TemporaryDirectory() as folder:
                d=Path(folder);rgba=np.concatenate([input,np.full((96,96,1),maximum,dtype=dtype)],axis=-1);(d/'input.raw').write_bytes(struct.pack('<iii',96,96,depth)+rgba.tobytes());subprocess.run([sys.argv[1],'--files',str(d/'input.raw'),str(d)],check=True)
                for side in (3,5,7):
                    w=windows(native,side)
                    for mode in (0,1,2):
                        for k in (1.5,3.,5.):
                            for minimum in (1,0,4):
                                if (mode==2 and (k!=3 or minimum!=1)) or (minimum!=1 and (side!=3 or k!=3 or mode==2)):continue
                                stem=f'{side}-{mode}-{int(k*10)}-{minimum}';raw=np.frombuffer((d/f'{stem}.raw').read_bytes(),dtype=dtype).reshape(96,96,4);actual=raw[...,:3];expected,detected=reference(native,w,side,mode,k,minimum,maximum);expected=np.floor(expected+.5).astype(dtype)
                                assert np.all(raw[...,3]==maximum) and np.array_equal(actual,expected),(name,depth,stem,'native/reference')
                                comparisons+=1;changed=np.any(actual!=input,axis=2);eligible,nd,nc=map(int,(d/f'{stem}.txt').read_text().split())
                                if mode!=2:assert eligible==96*96 and nd==np.count_nonzero(detected) and nc==np.count_nonzero(changed)
                                novel=~np.any(np.all(w==actual[:,:,None,:],axis=3),axis=2);chroma=actual/maximum-np.mean(actual/maximum,axis=2,keepdims=True);reference_chroma=target/maximum-np.mean(target/maximum,axis=2,keepdims=True)
                                metric=dict(side=side,mode=mode,k=k,minimum=minimum,quality=base.metrics(target/maximum,actual/maximum),detected_pixels=nd if mode!=2 else None,changed_pixels=int(np.sum(changed)),changed_rate=float(np.mean(changed)),non_noise_change_rate=float(np.mean(changed[~noise])),noise_remaining=int(np.count_nonzero(np.any(actual!=target,axis=2)&noise)),structure_changed=int(np.count_nonzero(changed&features)),novel_color_pixels=int(np.sum(novel)),encoded_chroma_rmse=float(np.sqrt(np.mean((chroma-reference_chroma)**2))))
                                if mode==1:assert not np.any(novel)
                                record['filters'].append(metric)
                                if depth==8 and side==3 and k==3 and minimum==1:displays.append(actual/maximum)
            if depth==8:
                for col,(label,image) in enumerate(zip(('reference','input','Hampel RGB','Hampel grouped','Median3'),displays)):
                    montage.paste(base.png(image).resize((192,192),Image.Resampling.NEAREST),(col*192,row*210+18));draw.text((col*192+4,row*210+2),label,fill='black')
            results.append(record)
    conditions=dict(size=[96,96],seed=20261106,amount=100,color='encoded RGB, opaque',median='full NumPy median; native legacy median uses upper for even counts',ssim='uniform 7x7, population covariance, C1=.01^2 C2=.03^2, normalized RGB mean, exclude 3px border')
    (HERE/'quality.json').write_text(json.dumps(dict(conditions=conditions,native_comparisons=comparisons,results=results),indent=2)+'\n');montage.save(HERE/'comparison.png');print(f'{comparisons} native/reference image and diagnostic comparisons passed.')
