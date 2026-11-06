"""Evaluate native SG signed output and display images against independent NumPy.
NumPy/Pillow are evaluation tools only, not product dependencies.
"""
import importlib.util,json,math,struct,subprocess,sys,tempfile
from pathlib import Path
import numpy as np
from PIL import Image,ImageDraw

HERE=Path(__file__).resolve().parent
spec=importlib.util.spec_from_file_location('sg_evaluation',HERE.parent/'sg/evaluate.py')
base=importlib.util.module_from_spec(spec);spec.loader.exec_module(base)
rows=json.loads((HERE.parent/'sg/coefficients.json').read_text())
kernels={(r['degree'],r['dx'],r['dy']):np.array(r['double']).reshape(7,7) for r in rows}
def signed(image,kernel):
    p=np.pad(image,((3,3),(3,3),(0,0)),mode='edge')
    return sum(kernel[y,x]*(p[y:y+96,x:x+96]-image) for y in range(7) for x in range(7))
def derivatives(image,degree):
    x,y,xx,yy,xy=[signed(image,kernels[degree,a,b]) for a,b in ((1,0),(0,1),(2,0),(0,2),(1,1))]
    return [x,y,xx,yy,xy,np.hypot(x,y),xx+yy,image-.5*(xx+yy)]
def rmse(a,b):return float(np.sqrt(np.mean((a[4:-4,4:-4]-b[4:-4,4:-4])**2)))
if __name__=='__main__':
    yy,xx=np.mgrid[:96,:96];x=(xx-47.5)/47.5;y=(yy-47.5)/47.5
    tx=np.tanh((xx-47.5)/6);ty=np.tanh((yy-47.5)/9)
    analytic=np.stack([.5+.25*tx,.4+.15*ty,.3-.08*x+.05*y*y],axis=-1)
    dx=np.stack([.25/6*(1-tx*tx),np.zeros_like(x),np.full_like(x,-.08/47.5)],axis=-1)
    dy=np.stack([np.zeros_like(y),.15/9*(1-ty*ty),.1*y/47.5],axis=-1)
    truth=np.hypot(dx,dy)
    textured=np.stack([.2+.55*(xx>47),.3+.35*((xx//3+yy//3)%2),.35+.2*np.sin(xx/2)],axis=-1)
    fixtures={'analytic_clean':(analytic,analytic),'analytic_noisy':(analytic,analytic+np.random.default_rng(20261106).normal(0,4/255,analytic.shape)),
        'blurred_texture':(textured,base.correlate(textured,base.kernels[0])+np.random.default_rng(20261106).normal(0,4/255,textured.shape))}
    results=[];montage=Image.new('RGB',(5*192,3*210),'white');draw=ImageDraw.Draw(montage)
    for row,(name,(clean,signal)) in enumerate(fixtures.items()):
        for depth in (8,16):
            maximum=2**depth-1;dtype=np.dtype('u1' if depth==8 else '<u2')
            reference=np.floor(clean*maximum+.5)/maximum;input=np.clip(np.floor(signal*maximum+.5),0,maximum).astype(dtype);normalized=input.astype(float)/maximum
            record=dict(fixture=name,depth=depth,input_metrics=base.metrics(reference,normalized),degrees={})
            displays=[reference,normalized]
            with tempfile.TemporaryDirectory() as directory:
                d=Path(directory);rgba=np.concatenate([input,np.full((96,96,1),maximum,dtype=dtype)],axis=-1)
                (d/'input.raw').write_bytes(struct.pack('<iii',96,96,depth)+rgba.tobytes())
                subprocess.run([sys.argv[1],'--files',str(d/'input.raw'),str(d)],check=True)
                for degree in (2,4):
                    independent=derivatives(normalized,degree);outputs=[];raws=[];errors=[]
                    for mode in range(8):
                        actual=np.frombuffer((d/f'p{degree}-m{mode}.raw').read_bytes(),dtype=dtype).reshape(96,96,4)
                        raw=np.frombuffer((d/f'p{degree}-m{mode}.double').read_bytes(),dtype='<f8').reshape(96,96,3)
                        raw_error=float(np.max(np.abs(raw-independent[mode])));assert raw_error<1e-12
                        mapped=independent[mode]+(0 if mode in (5,7) else .5)
                        expected=np.clip(np.floor(mapped*maximum+.5),0,maximum);lsb=float(np.max(np.abs(actual[...,:3].astype(float)-expected)))
                        assert np.all(actual[...,3]==maximum) and lsb<=1
                        outputs.append(actual[...,:3]/maximum);raws.append(raw);errors.append(dict(mode=mode,max_raw_error=raw_error,max_display_lsb_error=lsb))
                    chroma=outputs[7]-np.mean(outputs[7],axis=2,keepdims=True);reference_chroma=reference-np.mean(reference,axis=2,keepdims=True)
                    metrics=dict(sharpen=base.metrics(reference,outputs[7]),mean_rgb_bias=np.mean(outputs[7]-reference,axis=(0,1))[::-1].tolist(),encoded_chroma_rmse=float(np.sqrt(np.mean((chroma-reference_chroma)**2))),raw_sharpen_min=float(np.min(raws[7])),raw_sharpen_max=float(np.max(raws[7])),verification=errors)
                    if name.startswith('analytic'):
                        smooth=base.correlate(normalized,base.kernels[0]);gx=(np.roll(smooth,-1,axis=1)-np.roll(smooth,1,axis=1))/2;gy=(np.roll(smooth,-1,axis=0)-np.roll(smooth,1,axis=0))/2
                        cx=(np.roll(normalized,-1,axis=1)-np.roll(normalized,1,axis=1))/2;cy=(np.roll(normalized,-1,axis=0)-np.roll(normalized,1,axis=0))/2
                        metrics.update(x_rmse=rmse(raws[0],dx),y_rmse=rmse(raws[1],dy),gradient_rmse=rmse(raws[5],truth),central_x_rmse=rmse(cx,dx),central_gradient_rmse=rmse(np.hypot(cx,cy),truth),gaussian_central_x_rmse=rmse(gx,dx),gaussian_central_gradient_rmse=rmse(np.hypot(gx,gy),truth),edge_peak_error_px=abs(float(np.argmax(raws[0][48,24:72,0])+24)-47.5),negative_x_mean=float(np.mean(raws[0][4:-4,4:-4,2])))
                    record['degrees'][str(degree)]=metrics
                    if depth==8:displays.append(outputs[7])
                    if depth==8 and degree==4:displays.append(np.clip(raws[5]*12,0,1))
            if depth==8:
                for col,(label,array) in enumerate(zip(('reference','input','sharpen p2','sharpen p4','gradient p4 x12'),displays)):
                    montage.paste(base.png(array).resize((192,192),Image.Resampling.NEAREST),(col*192,row*210+18));draw.text((col*192+4,row*210+2),label,fill='black')
            results.append(record)
    # Ideal step: native fixed kernels, signed ringing before final clipping.
    step=np.broadcast_to(np.where(xx[...,None]>47,1.,0.),(96,96,3))
    extremes={str(p):dict(min=float(np.min(derivatives(step,p)[7])),max=float(np.max(derivatives(step,p)[7]))) for p in (2,4)}
    result=dict(conditions=dict(size=[96,96],color='encoded RGB, opaque',noise_sigma=4/255,seed=20261106,gain=1,strength=.5,hx=1,hy=1,raw_error_roi='4px border excluded for derivative RMSE, full frame for raw verification',ssim='uniform 7x7, population covariance, C1=.01^2 C2=.03^2, data_range=1, RGB mean, exclude 3px border'),step_sharpen_raw=extremes,results=results)
    (HERE/'quality.json').write_text(json.dumps(result,indent=2)+'\n');montage.save(HERE/'comparison.png')
    print('Native signed responses and display outputs verified for 6 inputs x 2 degrees x 8 modes.')
    print('Raw step sharpening ranges:',extremes)
