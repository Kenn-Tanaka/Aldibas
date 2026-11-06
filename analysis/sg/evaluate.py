"""Compare production smoothing to independent NumPy correlation and references.
Evaluation-only dependencies: numpy, Pillow; not linked or shipped with Aldibas.
"""
import json,math,struct,subprocess,sys,tempfile
from pathlib import Path
import numpy as np
from PIL import Image,ImageDraw

HERE=Path(__file__).resolve().parent
kernels={r['degree']:np.array(r['double']).reshape(7,7) for r in json.loads((HERE/'coefficients.json').read_text()) if r['dx']==r['dy']==0}
line=np.array([1,6,15,20,15,6,1],dtype=float);kernels[0]=np.outer(line,line)/4096
def correlate(image,kernel):
    padded=np.pad(image,((3,3),(3,3),(0,0)),mode='edge')
    return sum(kernel[y,x]*padded[y:y+96,x:x+96] for y in range(7) for x in range(7))
def box(image):return correlate(image,np.ones((7,7))/49)
def metrics(reference,image):
    error=float(np.mean((reference-image)**2))
    a,b=box(reference),box(image)
    va=box(reference*reference)-a*a;vb=box(image*image)-b*b;cov=box(reference*image)-a*b
    ssim=(2*a*b+.01**2)*(2*cov+.03**2)/((a*a+b*b+.01**2)*(va+vb+.03**2))
    return dict(psnr_db=10*math.log10(1/error) if error else 'infinity',ssim=float(np.mean(ssim[3:-3,3:-3])))
def png(array):return Image.fromarray(np.clip(np.floor(array[...,::-1]*255+.5),0,255).astype('uint8'),'RGB')
if __name__=='__main__':
    yy,xx=np.mgrid[:96,:96];x=(xx-47.5)/47.5;y=(yy-47.5)/47.5
    fixtures={
        'quadratic':np.stack([.3+.12*x+.06*y*y,.45+.10*x*y,.6+.08*x*x-.1*y],axis=-1),
        'edges_texture':np.stack([.2+.55*(xx>47),.3+.35*((xx//3+yy//3)%2),.35+.2*np.sin(xx/2)],axis=-1)}
    results=[];montage=Image.new('RGB',(5*192,2*210),'white');draw=ImageDraw.Draw(montage)
    for row,(name,clean) in enumerate(fixtures.items()):
        noise=np.random.default_rng(20261106).normal(0,10/255,clean.shape)
        for depth in (8,16):
            maximum=2**depth-1;dtype=np.dtype('u1' if depth==8 else '<u2')
            reference=np.floor(clean*maximum+.5)/maximum
            noisy=np.clip(np.floor((clean+noise)*maximum+.5),0,maximum).astype(dtype)
            record=dict(fixture=name,depth=depth,noise_sigma=10/255,input=metrics(reference,noisy/maximum),filters={})
            with tempfile.TemporaryDirectory() as directory:
                d=Path(directory);rgba=np.concatenate([noisy,np.full((96,96,1),maximum,dtype=dtype)],axis=-1)
                (d/'input.raw').write_bytes(struct.pack('<iii',96,96,depth)+rgba.tobytes())
                subprocess.run([sys.argv[1],'--files',str(d/'input.raw'),str(d)],check=True)
                displays=[reference,noisy/maximum]
                for p in (0,2,4):
                    actual=np.frombuffer((d/f'p{p}.raw').read_bytes(),dtype=dtype).reshape(96,96,4)
                    assert np.all(actual[...,3]==maximum)
                    raw=correlate(noisy.astype(float),kernels[p]);expected=np.clip(np.floor(raw+.5),0,maximum)
                    difference=np.abs(actual[...,:3].astype(float)-expected)
                    assert np.max(difference)<=1
                    output=actual[...,:3]/maximum
                    record['filters'][str(p)]=dict(metrics(reference,output),max_reference_lsb_difference=float(np.max(difference)),rounding_tie_pixels=int(np.count_nonzero(difference)),raw_min=float(np.min(raw)/maximum),raw_max=float(np.max(raw)/maximum))
                    displays.append(output)
                if depth==8:
                    for col,(label,array) in enumerate(zip(('reference','noisy','Gaussian7','SG p2','SG p4'),displays)):
                        montage.paste(png(array).resize((192,192),Image.Resampling.NEAREST),(col*192,row*210+18));draw.text((col*192+4,row*210+2),label,fill='black')
            results.append(record)
    step=np.broadcast_to(np.where(xx[...,None]>47,1.,0.),(96,96,3))
    summary={str(p):dict(white_noise_variance_ratio=float(np.sum(kernel*kernel)),step_raw_min=float(np.min(correlate(step,kernel))),step_raw_max=float(np.max(correlate(step,kernel)))) for p,kernel in kernels.items()}
    (HERE/'quality.json').write_text(json.dumps(dict(conditions=dict(size=[96,96],numpy=np.__version__,ssim='uniform 7x7, population covariance, C1=.01^2 C2=.03^2, data_range=1, RGB mean, exclude 3px border'),kernels=summary,results=results),indent=2)+'\n')
    montage.save(HERE/'comparison.png');print(json.dumps(summary,indent=2))
