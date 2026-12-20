"""MATE gameplay sprite experiment. Only accepts the two verified input SRDs."""
import argparse
import hashlib
import json
import math
import os
from pathlib import Path
from struct import pack, pack_into, unpack_from
import subprocess
import tempfile

TARGET = Path('play/musicInfoChara/CHU_UI_Playing_01_v10.srd')
KNOWN = {'3424bb064d5fd1f175ead57803de2a10533e03f27fdbc1eef35630989bde3935',
         '319ca95a1e70352ad7a67d9e67e2d4d83eac3ad361a1dcfb09ac4a5d84a9af8e'}


def digest(data):
    return hashlib.sha256(data).hexdigest()


def check(ok, message):
    if not ok:
        raise ValueError(message)


def blocks(data):
    i = 16
    while i < len(data):
        sig, size, tag, children, fields = unpack_from('<4sI4sHH', data, i)
        end = i + size + 8
        check(sig == b'vtc0' and size >= 8 and end <= len(data), f'Invalid block {i:x}')
        yield i, tag, children, fields, data[i+16:end]
        i = end


def block(tag, children, fields, body):
    return pack('<4sI4sHH', b'vtc0', len(body)+8, tag, children, fields) + body


def atlas(meta):
    from PIL import Image
    info = json.loads(meta.read_text(encoding='utf-8-sig'))
    count, w, h = (int(info[k]) for k in ('frames','w','h'))
    check(1 <= count <= 64 and 0 < w <= 4096 and 0 < h <= 4096, 'Unsupported sprite dimensions')
    with Image.open(meta.with_name(info['sheet'])) as sheet:
        check(sheet.size == (count*w,h), 'Expected horizontal filmstrip')
        frames = [sheet.crop((i*w,0,(i+1)*w,h)).convert('RGBA') for i in range(count)]
    # One bounding box across all frames preserves the bounce and pivot.
    boxes = [f.getbbox() for f in frames if f.getbbox()]
    check(boxes, 'Empty animation')
    x,y = min(b[0] for b in boxes),min(b[1] for b in boxes)
    width = max(b[2] for b in boxes)-x
    height = max(b[3] for b in boxes)-y
    size = max(width,height)
    left, top = x-(size-width)//2, y-(size-height)
    cols = 1 << math.ceil(math.log2(math.sqrt(count)))
    rows = 1 << math.ceil(math.log2(math.ceil(count/cols)))
    image = Image.new('RGBA',(cols*256,rows*256))
    rects = []
    for i,frame in enumerate(frames):
        a,b = i%cols*256+4,i//cols*256+4
        cropped = frame.crop((left,top,left+size,top+size)).resize((248,248),Image.Resampling.LANCZOS)
        image.paste(cropped,(a,b))
        rects.append((a,b,a+248,b+248))
    return image, rects


def make_srd(data, name, dimensions, rects, loops):
    check(digest(data) in KNOWN, 'Unsupported SRD; restore the previous test first')
    check(1 <= loops <= 6 and loops*len(rects) <= 120, 'Too many animation frames')
    # Preserve the parent slide/fade. Hide only the mask and original avatar,
    # and reuse node 2 (AvatarTable) as the image. No global texture changes.
    buf = bytearray(data)
    buf[0x25a] = 1
    buf[0x2f9] = buf[0x32e] = 0
    pack_into('<ff',buf,681,0.,16.)
    for offset in (0xb23,0x10ce,0x10ea,0x1106,0x1676):
        pack_into('<f',buf,offset,16.)
    out = bytearray(buf[:16])
    count = len(rects)
    for pos,tag,children,fields,body in blocks(buf):
        if pos == 853:  # CIMG: size, center pivot, number of crop references
            for offset,value in ((12,276.),(18,276.),(24,138.),(30,138.)):
                pack_into('<f',body,offset,value)
            pack_into('<H',body,81,count)
        elif pos == 976:
            fields = count
            body = b''.join(pack('<3sHH',b'\x4a\x45\x00',37,i) for i in range(count))
        elif pos == 4212:  # A_Avatar_loop, AvatarTable MOT
            children = 2
            pack_into('<H',body,6,children)
        elif pos == 861119:  # append texture without renumbering existing slots
            children += 1
            pack_into('<H',body,len(body)-2,children)
        elif pos == 873522:
            tex = b'\x62\x09\x10\x01\x00\x00\x61\x02' + bytes([len(name)]) + name.encode('ascii')
            tex += pack('<2sH2sH2sH',b'@\x06',dimensions[0],b'A\x06',dimensions[1],b'c\x06',count)
            out += block(b'TEX ',1,5,tex)
            out += block(b'CROP',0,count,b''.join(pack('<3s4H',b'eE\x02',*r) for r in rects))
        out += block(tag,children,fields,body)
        if pos == 4278:
            # Track 17 indexes CREF. Use the game's existing cyclic step-track format.
            steps = count*loops
            track = bytearray(data[56205+16:56247])
            pack_into('<H',track,6,steps+1)
            pack_into('<I',track,22,120)
            keys = bytearray()
            for k in range(steps+1):
                key = bytearray(data[56247+16:56247+44])
                pack_into('<I',key,2,round(120*k/steps))
                pack_into('<I',key,8,k%count)
                keys += key
            out += block(b'TRK ',1,5,track)
            out += block(b'KEY ',0,5*(steps+1),keys)
    return bytes(out)


def build(source, meta, dest, loops):
    from PIL import Image
    image,rects = atlas(meta)
    dest.mkdir(parents=True,exist_ok=True)
    tmp = dest/'atlas.dds'
    image.save(tmp,pixel_format='DXT5')
    tex = tmp.read_bytes()
    with Image.open(tmp) as decoded:
        check(decoded.size == image.size and tex[84:88] == b'DXT5','Invalid DDS')
        decoded.crop(rects[0]).resize((164,164)).save(dest/'preview.png')
    texture = 'CHU_UI_CSK_'+digest(tex)[:12]
    original = source.read_bytes()
    result = make_srd(original,texture,image.size,rects,loops)
    records = list(blocks(result))
    check(sum(t==b'TEX ' for _,t,*_ in records)==38,'Texture count mismatch')
    check(result[0x25a]==1 and result[0x32e]==0 and result[0x2f9]==0,'Visibility mismatch')
    check(original[6413:861119] in result and result.endswith(original[873522:]),'Unrelated data changed')
    (dest/'native.srd').write_bytes(result)
    (dest/'before.srd').write_bytes(original)
    manifest = dict(before=digest(original),after=digest(result),texture=digest(tex),frames=len(rects),loops=loops)
    (dest/'manifest.json').write_text(json.dumps(manifest,indent=2),encoding='ascii')
    print(manifest)


def replace(path, old, new):
    with tempfile.NamedTemporaryFile(dir=path.parent,delete=False) as f:
        tmp = Path(f.name)
        f.write(new)
    try:
        check(tmp.read_bytes()==new and path.read_bytes()==old,'File changed; stopped')
        os.replace(tmp,path)
    finally:
        tmp.unlink(missing_ok=True)


def toggle(root, package, enable):
    running = subprocess.check_output(['tasklist','/FI','IMAGENAME eq chusanApp.exe','/NH'])
    check(b'chusanapp.exe' not in running.lower(),'Close the game first')
    m = json.loads((package/'manifest.json').read_text(encoding='ascii'))
    before = (package/'before.srd').read_bytes()
    after = (package/'native.srd').read_bytes()
    dds = (package/'atlas.dds').read_bytes()
    check(digest(before) in KNOWN and digest(before)==m['before'] and digest(after)==m['after'] and digest(dds)==m['texture'],'Package changed')
    texture = root/'texture'/('CHU_UI_CSK_'+digest(dds)[:12]+'.dds')
    path = root/TARGET
    current = path.read_bytes()
    check(current in (before,after), 'Game resource has changed; stopped')
    if enable:
        if not texture.exists():
            with texture.open('xb') as f:
                f.write(dds)
        check(texture.read_bytes()==dds,'Texture mismatch')
    desired = after if enable else before
    if current != desired:
        replace(path,current,desired)
    check(path.read_bytes()==desired,'Readback failed')
    if not enable and texture.is_file() and texture.read_bytes()==dds:
        texture.unlink()
    print('Native mascot enabled' if enable else 'Previous gameplay UI restored', digest(desired))


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('action',choices=['build','enable','restore'])
    p.add_argument('surfboard',type=Path)
    p.add_argument('package',type=Path)
    p.add_argument('--skin',type=Path,default=Path(__file__).resolve().parents[1]/'web/mascot_act05.json')
    p.add_argument('--loops',type=int,default=2)
    a=p.parse_args()
    if a.action=='build':
        build(a.surfboard/TARGET,a.skin,a.package,a.loops)
    else:
        toggle(a.surfboard,a.package,a.action=='enable')
