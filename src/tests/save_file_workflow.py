"""Common file/color dialogs, production commands and independent output decoding."""
import io,json,math,os,struct,subprocess,sys,tempfile
from pathlib import Path
from PIL import Image,ImageCms
from gif_color import profile as gamma_profile
from tiff_pixels import pixels
from png_roundtrip import decode

def multipage16(path, profile=b'', varied_alpha=False):
    # Classic little-endian TIFF, two independent uncompressed RGBA strips.
    width,height=64,48; count=11+bool(profile); ifdsize=2+count*12+4
    first_ifd=8; second_ifd=first_ifd+ifdsize; bits=second_ifd+ifdsize
    profile_offset=bits+8; first_pixels=profile_offset+len(profile)+(len(profile)%2); strip_size=width*height*8; second_pixels=first_pixels+strip_size
    def ifd(offset,next_ifd):
        tags=[(256,4,1,width),(257,4,1,height),(258,3,4,bits),(259,3,1,1),
              (262,3,1,2),(273,4,1,offset),(277,3,1,4),(278,4,1,height),
              (279,4,1,strip_size),(284,3,1,1),(338,3,1,2)]
        if profile:tags.append((34675,7,len(profile),profile_offset))
        return struct.pack('<H',len(tags))+b''.join(struct.pack('<HHII',*t) for t in tags)+struct.pack('<I',next_ifd)
    def sample(x,y,c):return (x*997+y*313+c*7141+17)&65535 if c<3 else (0,1,32767,32768,65535)[(x+y)%5] if varied_alpha else 65535
    first=b''.join(struct.pack('<H',sample(x,y,c)) for y in range(height) for x in range(width) for c in range(4))
    second=b''.join(struct.pack('<H',(1234,4321,5555,65535)[c]) for y in range(height) for x in range(width) for c in range(4))
    path.write_bytes(b'II'+struct.pack('<HI',42,first_ifd)+ifd(first_pixels,second_ifd)+ifd(second_pixels,0)+struct.pack('<4H',16,16,16,16)+profile+b'\0'*(len(profile)%2)+first+second)
    return [b''.join(struct.pack('>H',sample(x,y,c)) for x in reversed(range(width)) for c in range(4)) for y in range(height)]
results=[]
with tempfile.TemporaryDirectory(prefix='aldibas-save-file-') as temp:
    folder=Path(temp)/'multipage';folder.mkdir()
    first=Image.new('RGBA',(64,48));first.putdata([((x*3)%256,(y*5)%256,(x+y)%256,255) for y in range(48) for x in range(64)])
    second=Image.new('RGBA',(64,48),(200,20,30,255))
    first.save(folder/'input.tif',save_all=True,append_images=[second])
    original=(folder/'input.tif').read_bytes()
    os.link(folder/'input.tif',folder/'hardlink.tif')
    for linked in (0,1):
        subprocess.run([sys.argv[1],'identity',str(linked),str(folder)],check=True,timeout=40)
        assert (folder/'input.tif').read_bytes()==original and (folder/'hardlink.tif').read_bytes()==original
    (folder/'hardlink.tif').unlink()
    subprocess.run([sys.argv[1],'multi','0',str(folder)],check=True,timeout=40)
    assert (folder/'input.tif').read_bytes()==original
    with Image.open(folder/'alternate.tif') as actual:
        assert actual.n_frames==1 and actual.size==(64,48)
        assert actual.convert('RGBA').tobytes()==first.transpose(Image.Transpose.FLIP_LEFT_RIGHT).tobytes()
    results.append(dict(format='multipage_tiff',cancel=True,settings_cancel=True,same_path_rejected=True,hardlink_rejected=True,save_as=True,original_unchanged=True))
    folder=Path(temp)/'multipage16';folder.mkdir()
    expected=multipage16(folder/'input.tif');original=(folder/'input.tif').read_bytes()
    os.link(folder/'input.tif',folder/'hardlink.tif')
    for linked in (0,1):
        subprocess.run([sys.argv[1],'identity',str(16+linked),str(folder)],check=True,timeout=40)
        assert (folder/'input.tif').read_bytes()==original and (folder/'hardlink.tif').read_bytes()==original
    (folder/'hardlink.tif').unlink()
    subprocess.run([sys.argv[1],'multi','16',str(folder)],check=True,timeout=40)
    assert (folder/'input.tif').read_bytes()==original
    w,h,depth,channels,rows,tags,_=pixels(folder/'alternate.tif')
    assert (w,h,depth,channels)==(64,48,16,4) and rows==expected
    with Image.open(folder/'alternate.tif') as actual:assert actual.n_frames==1
    results.append(dict(format='multipage_tiff',depth=16,cancel=True,settings_cancel=True,same_path_rejected=True,hardlink_rejected=True,save_as=True,all_samples=True))
    folder=Path(temp)/'multipage16-alpha-icc';folder.mkdir()
    profile=(Path(os.environ['WINDIR'])/'System32/spool/drivers/color/sRGB Color Space Profile.icm').read_bytes()
    expected=multipage16(folder/'input.tif',profile,True);original=(folder/'input.tif').read_bytes()
    os.link(folder/'input.tif',folder/'hardlink.tif')
    for linked in (0,1):
        subprocess.run([sys.argv[1],'identity',str(16+linked),str(folder)],check=True,timeout=40)
        assert (folder/'input.tif').read_bytes()==original and (folder/'hardlink.tif').read_bytes()==original
    (folder/'hardlink.tif').unlink()
    subprocess.run([sys.argv[1],'multi','16',str(folder)],check=True,timeout=40)
    assert (folder/'input.tif').read_bytes()==original
    w,h,depth,channels,rows,tags,_=pixels(folder/'alternate.tif')
    assert (w,h,depth,channels)==(64,48,16,4) and rows==expected and tags.get(34675)==profile
    with Image.open(folder/'alternate.tif') as actual:assert actual.n_frames==1
    results.append(dict(format='multipage_tiff',depth=16,alpha='0,1,32767,32768,65535',icc=True,original_unchanged=True,all_samples=True))
    for depth in (8,16):
        for alpha in (True,False):
            folder=Path(temp)/f'bmp-icc-{depth}-{int(alpha)}';folder.mkdir();channels=4 if alpha else 3
            profile=gamma_profile(1.0);(folder/'input.icc').write_bytes(profile)
            subprocess.run([sys.argv[1],str(depth),'4' if alpha else '5',str(folder)],check=True,timeout=40)
            w,h,bit_depth,color,rows,icc=decode((folder/'reference.png').read_bytes())
            assert (w,h,bit_depth,color)==(64,48,depth,6 if alpha else 2) and icc==profile
            values=[]
            for row in rows:
                for x in range(w):
                    p=row[x*channels*(depth//8):(x+1)*channels*(depth//8)]
                    values.append([int.from_bytes(p[c*(depth//8):(c+1)*(depth//8)],'big') for c in range(channels)])
            rgb=Image.new('RGB',(w,h));rgb.putdata([tuple(round(v/257) if depth==16 else v for v in p[:3]) for p in values])
            reference=ImageCms.profileToProfile(rgb,ImageCms.ImageCmsProfile(io.BytesIO(profile)),ImageCms.createProfile('sRGB'),renderingIntent=1)
            data=(folder/'保存テスト 空白.bmp').read_bytes();offset=struct.unpack_from('<I',data,10)[0];stride=(w*channels+3)&~3
            for y in range(h):
                for x in range(w):
                    start=offset+(h-1-y)*stride+x*channels;b,g,r=data[start:start+3];want=reference.getpixel((x,y))
                    assert max(abs(a-b) for a,b in zip((r,g,b),want))<=4,(depth,alpha,x,y,(r,g,b),want)
                    if alpha:assert abs(data[start+3]-(round(values[y*w+x][3]/257) if depth==16 else values[y*w+x][3]))<=1
            results.append(dict(format='bmp',depth=depth,alpha=alpha,icc='linear RGB',cancel=True,all_samples=True))
    for depth in (8,16):
        for alpha in (True,False):
            folder=Path(temp)/f'bmp-{depth}-{int(alpha)}';channels=4 if alpha else 3
            subprocess.run([sys.argv[1],str(depth),'2' if alpha else '3',str(folder)],check=True,timeout=40)
            w,h,bit_depth,color,rows,icc=decode((folder/'reference.png').read_bytes())
            data=(folder/'保存テスト 空白.bmp').read_bytes();offset=struct.unpack_from('<I',data,10)[0]
            assert (w,h,bit_depth,color)==(64,48,depth,6 if alpha else 2) and not icc
            assert struct.unpack_from('<I',data,14)[0]==(124 if alpha else 40)
            stride=(w*channels+3)&~3
            for y in range(h):
                for x in range(w):
                    source=rows[y][x*channels*(depth//8):(x+1)*channels*(depth//8)]
                    expected=[int.from_bytes(source[c*(depth//8):(c+1)*(depth//8)],'big') for c in range(channels)]
                    if depth==16:expected=[round(v/257) for v in expected]
                    start=offset+(h-1-y)*stride+x*channels;b,g,r=data[start:start+3]
                    actual=(r,g,b,data[start+3]) if alpha else (r,g,b)
                    assert all(abs(a-b)<=1 for a,b in zip(actual,expected)),(depth,alpha,x,y,actual,expected)
            assert not list(folder.glob('*.tmp'))
            results.append(dict(format='bmp',depth=depth,alpha=alpha,cancel=True,save_as=True,all_samples=True))
    for depth in (8,16):
        for webp in (False,True):
            folder=Path(temp)/f'{depth}-{int(webp)}'
            subprocess.run([sys.argv[1],str(depth),str(int(webp)),str(folder)],check=True,timeout=40)
            output=folder/('保存テスト 空白.webp' if webp else '保存テスト 空白.jpg')
            with Image.open(output) as actual,Image.open(folder/'reference.png') as reference:
                actual.load();reference.load();assert actual.size==reference.size==(64,48)
                assert actual.info['icc_profile']==reference.info['icc_profile']
                exif=actual.getexif();assert all(abs(float(exif[tag])-dpi)<.001 for tag,dpi in zip((282,283),reference.info['dpi']))
                if webp:assert actual.convert('RGBA').tobytes()==reference.convert('RGBA').tobytes()
                else:
                    assert actual.layer[0][1:3]==(1,1) and actual.info.get('progressive')
                    # Fully transparent source's 16px strip must use the chosen background.
                    # The history fixture flips horizontally before saving.
                    assert reference.getpixel((60,24))==(220,33,90)
                    assert max(abs(a-b) for a,b in zip(actual.getpixel((60,24)),(220,33,90)))<=3
                results.append(dict(depth=depth,format='webp' if webp else 'jpeg',bytes=output.stat().st_size,unicode_path=True,file_cancel=True,settings_cancel=True,color_accept_and_cancel=not webp))
            assert not list(folder.glob('*.tmp'))
            assert len(list(folder.glob('*.jpg')))==(0 if webp else 1),'preview JPEG leaked'
print(json.dumps(results,indent=2))
