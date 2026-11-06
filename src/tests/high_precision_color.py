from pathlib import Path
import os
import struct
import subprocess
import sys
import tempfile
import zlib
from gif_color import profile
from png_roundtrip import chunk,decode

with tempfile.TemporaryDirectory(prefix='aldibas-precision-',dir=os.environ.get('TEMP')) as folder:
    root=Path(folder)
    count=0
    for depth in (8,16):
        for alpha in (False,True):
            for source_gamma in (1,2.2):
                for target_gamma in (1,1.8):
                    for manual in (False,True):
                        width=1024;maximum=(1<<depth)-1
                        samples=[];row=bytearray(b'\0')
                        for x in range(width):
                            rgb=tuple((x*(c*13+1)*maximum//(width-1))%(maximum+1) for c in range(3))
                            a=(0,1,maximum//2,maximum)[x%4] if alpha else maximum
                            samples.append((rgb,a))
                            for v in (*rgb,a) if alpha else rgb:row+=v.to_bytes(depth//8,'big')
                        icc=profile(source_gamma);dest=profile(target_gamma)
                        png=b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',width,1,depth,6 if alpha else 2,0,0,0))+chunk(b'iCCP',b'input\0\0'+zlib.compress(icc))+chunk(b'IDAT',zlib.compress(row))+chunk(b'IEND',b'')
                        src,out,target=root/'input.png',root/'output.png',root/'target.icc'
                        src.write_bytes(png);target.write_bytes(dest)
                        subprocess.run([sys.argv[1],'--convert',src,target,out,str(int(manual))],check=True,timeout=15)
                        w,h,bits,color,rows,_=decode(out.read_bytes());assert (w,h,bits,color)==(width,1,16,6)
                        # Fixture gamma tags store u8Fixed8 values, not decimal reals.
                        exponent=(round(source_gamma*256)/256)/(round(target_gamma*256)/256)
                        current=[]
                        for x,(rgb,a) in enumerate(samples):
                            p=struct.unpack_from('>4H',rows[0],x*8)
                            current.append(p)
                            expected=[round((v/maximum)**exponent*65535) for v in rgb]
                            if manual:expected=[round((v/65535)**(1/g)*65535) for v,g in zip(baseline[x][:3],(2,.5,1))]
                            # Windows CMM's sampled TRCs differ slightly from analytic powers.
                            assert max(abs(v-e) for v,e in zip(p,expected))<=(1 if manual else 3*257),(depth,alpha,source_gamma,target_gamma,manual,x,p,expected)
                            assert p[3]==round(a*65535/maximum),(depth,alpha,x,p[3],a)
                        assert src.read_bytes()==png
                        if not manual:baseline=current
                        count+=1
    # Equal profiles must preserve adjacent native codes without a CMM round trip.
    linear=profile(1);width=256
    row=b''.join(b'\0'+b''.join(struct.pack('>3H',y*256+x,y*256+x,y*256+x) for x in range(256)) for y in range(256))
    src.write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',width,256,16,2,0,0,0))+chunk(b'iCCP',b'linear\0\0'+zlib.compress(linear))+chunk(b'IDAT',zlib.compress(row))+chunk(b'IEND',b''))
    target.write_bytes(linear)
    subprocess.run([sys.argv[1],'--convert',src,target,out,'0'],check=True,timeout=20)
    _,_,_,_,rows,_=decode(out.read_bytes())
    values=[struct.unpack_from('>H',rows[y],x*8)[0] for y in range(256) for x in range(256)]
    assert len(set(values))==65536,('ICC identity lost native codes',len(set(values)))
    error=max(abs(v-x) for x,v in enumerate(values))
    assert error==0,('ICC identity error',error,values[:16],values[-16:])
    target.write_bytes(profile(1.8))
    subprocess.run([sys.argv[1],'--convert',src,target,out,'0'],check=True,timeout=20)
    _,_,_,_,rows,_=decode(out.read_bytes())
    nonlinear=[struct.unpack_from('>H',rows[y],x*8)[0] for y in range(256) for x in range(256)]
    assert len(set(nonlinear))>35000,('nonlinear ICC quantized early',len(set(nonlinear)))
    assert sum(v%257!=0 for v in nonlinear)>60000
    print(f'Native 16-bit ICC and analytic gamma checks passed: {count} conditions; identity codes={len(set(values))}, nonlinear ICC codes={len(set(nonlinear))}')
