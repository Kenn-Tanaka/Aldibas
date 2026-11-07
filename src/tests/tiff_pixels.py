"""Small independent decoder for the strip TIFF subset emitted by Aldibas.
Not a general TIFF library: fail explicitly on unsupported layouts.
Pixel decompression uses only Python/zlib; Pillow supplies IFD metadata.
"""
import struct,zlib
from PIL import Image

def lzw(data,limit):
    table={i:bytes([i]) for i in range(256)};position=0;bits=9;next_code=258;previous=None;out=bytearray();widths=set()
    while position+bits<=len(data)*8:
        widths.add(bits);code=0
        for bit in range(position,position+bits):code=(code<<1)|((data[bit//8]>>(7-bit%8))&1)
        position+=bits
        if code==256:
            table={i:bytes([i]) for i in range(256)};bits=9;next_code=258;previous=None;continue
        if code==257:return bytes(out),widths
        if code in table:value=table[code]
        elif code==next_code and previous is not None:value=previous+previous[:1]
        else:raise AssertionError(('invalid TIFF LZW code',code,next_code))
        out.extend(value);assert len(out)<=limit,'oversized TIFF strip'
        if previous is not None and next_code<4096:
            table[next_code]=previous+value[:1];next_code+=1
            # TIFF's early code-width transition (9 through 12 bits).
            if bits<12 and next_code==(1<<bits)-1:bits+=1
        previous=value
    raise AssertionError('missing TIFF LZW end marker')

def pixels(path):
    data=path.read_bytes();assert data[:2] in (b'II',b'MM');endian='<' if data[:2]==b'II' else '>'
    assert struct.unpack_from(endian+'H',data,2)[0]==42,'classic TIFF only'
    with Image.open(path) as image:tags=dict(image.tag_v2);assert image.n_frames==1
    width,height=tags[256],tags[257];samples=tags[277];depth=tags[258][0];compression=tags[259];predictor=tags.get(317,1)
    assert tags[258]==(depth,)*samples and depth in (8,16) and samples in (3,4)
    assert tags[262]==2 and tags.get(284,1)==1 and predictor==1 and tags.get(266,1)==1
    if samples==4:assert tags[338]==(2,),'unassociated alpha required'
    offsets=tags[273];lengths=tags[279];rows_per_strip=tags[278];assert len(offsets)==len(lengths)
    row_bytes=width*samples*(depth//8);rows=[];widths=set()
    for strip,(offset,length) in enumerate(zip(offsets,lengths)):
        n=min(rows_per_strip,height-strip*rows_per_strip);assert n>0 and offset+length<=len(data)
        packed=data[offset:offset+length];expected=n*row_bytes
        if compression==1:raw=packed
        elif compression==5:raw,used=lzw(packed,expected);widths.update(used)
        elif compression in (8,32946):raw=zlib.decompress(packed)
        else:raise AssertionError(('unsupported compression',compression))
        assert len(raw)==expected
        for y in range(n):
            values=list(struct.unpack(endian+('H' if depth==16 else 'B')*(width*samples),raw[y*row_bytes:(y+1)*row_bytes]))
            rows.append(struct.pack('>'+('H' if depth==16 else 'B')*len(values),*values))
    assert len(rows)==height
    return width,height,depth,samples,rows,tags,widths
