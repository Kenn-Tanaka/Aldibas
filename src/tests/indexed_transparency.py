"""Independently decode indexed exports and check every output alpha sample."""
from pathlib import Path
import subprocess
import sys
import tempfile
from PIL import Image

with tempfile.TemporaryDirectory() as folder:
    subprocess.run([sys.argv[1], folder], check=True, timeout=60)
    files = list(Path(folder).iterdir())
    assert len(files) == 144, len(files)
    for path in files:
        depth, variant, dither, keep, interlaced = map(int, path.stem.split("-"))
        samples = [0, 1, 126, 127, 128, 129, 254, 255] if depth == 8 else [0, 1, 32766, 32767, 32768, 32769, 65534, 65535]
        expected = []
        for y in range(9):
            for x in range(257):
                a = 0 if variant == 1 else (1 << depth) - 1 if variant == 2 else samples[(x + y) % 8]
                expected.append(0 if keep and variant != 3 and a < (1 << (depth - 1)) else 255)
        with Image.open(path) as image:
            assert image.size == (257, 9) and image.mode == "P", path
            assert image.convert("RGBA").getchannel("A").tobytes() == bytes(expected), path
            if path.suffix == ".png":
                assert path.read_bytes()[25] == 3, path
                assert path.read_bytes()[28] == interlaced, path
            else:
                assert image.n_frames == 1, path
    print(f"Independent indexed transparency checks: {len(files)} exports passed")
    mono=Path(folder)/'mono';mono.mkdir()
    subprocess.run([sys.argv[1],mono,'mono'],check=True,timeout=60)
    files=list(mono.iterdir());assert len(files)==72,len(files)
    bayer=((0,48,12,60,3,51,15,63),(32,16,44,28,35,19,47,31),(8,56,4,52,11,59,7,55),(40,24,36,20,43,27,39,23),(2,50,14,62,1,49,13,61),(34,18,46,30,33,17,45,29),(10,58,6,54,9,57,5,53),(42,26,38,22,41,25,37,21))
    for path in files:
        depth,method,threshold,keep=map(int,path.stem.split('-'));expected=[];current=[0.0]*19
        for y in range(9):
            next_error=[0.0]*19
            for x in range(17):
                alpha=([0,1,127,128,255] if depth==8 else [0,1,32767,32768,65535])[(x+y)%5]
                if keep and alpha < (1<<(depth-1)):expected.append((0,0,0,0));continue
                r=(x*31+y*47)%256;g=(x*7+y*13+60)%256;b=(x*3+y*19+120)%256
                gray=(299*r+587*g+114*b)/1000.0
                if method==2:gray=max(0.0,min(255.0,gray+current[x+1]))
                boundary=threshold if method==0 else (bayer[y%8][x%8]+0.5)*255/64 if method==1 else 127.5
                white=gray>=boundary;v=255 if white else 0;expected.append((v,v,v,255))
                if method==2:
                    err=gray-v;current[x+2]+=err*7/16;next_error[x]+=err*3/16;next_error[x+1]+=err*5/16;next_error[x+2]+=err/16
            current=next_error
        with Image.open(path) as image:
            assert image.size==(17,9) and image.mode=='P'
            actual=image.convert('RGBA').tobytes()
            for i,want in enumerate(expected):
                got=tuple(actual[i*4:i*4+4]);assert got[3]==want[3] and (got[3]==0 or got==want),(path.name,i,got,want)
    print(f"Independent monochrome threshold and dither checks: {len(files)} exports passed")
