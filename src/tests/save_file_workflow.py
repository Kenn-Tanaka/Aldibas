"""Common file/color dialogs, production commands and independent output decoding."""
import json,math,subprocess,sys,tempfile
from pathlib import Path
from PIL import Image
results=[]
with tempfile.TemporaryDirectory(prefix='aldibas-save-file-') as temp:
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
