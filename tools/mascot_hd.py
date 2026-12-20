"""Upgrade only the two V3 act05 texture references. Keep original V3 files for rollback."""
import argparse
import json
import subprocess
from pathlib import Path
from struct import pack, pack_into

from native_mascot import TARGET, blocks, check, digest, replace
from mascot_scenes import ATLAS, COMMON, TEX

SOURCE = '10c9c01f25496175bb5b412ac408b575988aecd0feae82e1cbfda30a57dcfa38'


def atlas(source, dest):
    from PIL import Image, ImageFilter
    check(digest(source.read_bytes()) == SOURCE, 'Expected the original act05 filmstrip')
    with Image.open(source) as im:
        frames = [im.crop((i*480,0,(i+1)*480,480)).convert('RGBA') for i in range(8)]
    # Same union and pivot as v1. Keep a 4px gutter on all sides of each tile.
    boxes = [f.getbbox() for f in frames]
    left, top = min(b[0] for b in boxes), min(b[1] for b in boxes)
    w = max(b[2] for b in boxes)-left
    h = max(b[3] for b in boxes)-top
    side = max(w,h)
    left -= (side-w)//2
    top -= side-h
    sheet = Image.new('RGBA',(2048,1024))
    for i,f in enumerate(frames):
        tile = f.crop((left,top,left+side,top+side)).resize((504,504),Image.Resampling.LANCZOS)
        # Keep the silhouette intact; sharpen only RGB, never threshold alpha.
        rgb = tile.convert('RGB').filter(ImageFilter.UnsharpMask(radius=1.1,percent=48,threshold=5))
        rgb.putalpha(tile.getchannel('A'))
        sheet.paste(rgb,(i%4*512+4,i//4*512+4))
    sheet.save(dest,format='DDS')  # A8R8G8B8, no DXT block compression
    with Image.open(dest) as verify:
        check(verify.convert('RGBA').tobytes()==sheet.tobytes(),'DDS did not round trip')


def upgrade(before, texname):
    out = bytearray(before)
    records = list(blocks(before))
    matches = [i for i,(_,tag,_,_,s) in enumerate(records) if tag==b'TEX ' and s[9:9+s[8]]==TEX.stem.encode()]
    check(len(matches)==1,'Expected one act05 atlas')
    idx = matches[0]
    at,_,_,_,s = records[idx]
    check(s[-12:]==pack('<2sH2sH2sH',b'@\x06',1024,b'A\x06',512,b'c\x06',8),'Unexpected atlas layout')
    check(len(texname)==s[8], 'Texture name length changed')
    out[at+25:at+25+s[8]] = texname.encode('ascii')
    pack_into('<H2sH',out,at+16+len(s)-10,2048,b'A\x06',1024)
    start,t,_,count,raw = records[idx+1]
    check(t==b'CROP' and count==8 and len(raw)==88,'Unexpected crop table')
    for i in range(8):
        x,y = i%4*512+4,i//4*512+4
        pack_into('<4H',out,start+19+11*i,x,y,x+504,y+504)
    check(len(out)==len(before) and out[:at]==before[:at] and out[start+104:]==before[start+104:], 'Unexpected change')
    return bytes(out)


def build(base, source, dest):
    v3=base/'Native-act05-v3'
    hashes=json.loads((v3/'hashes.json').read_text('ascii'))
    dest.mkdir(exist_ok=False)
    atlas(source,dest/'hd.dds')
    sha=digest((dest/'hd.dds').read_bytes())
    name='CHU_UI_CSK_'+sha[:12]
    manifest={'texture':sha}
    for p in (TARGET,COMMON):
        before=(v3/p.name).read_bytes()
        check(digest(before)==hashes[p.name],'Original package mismatch')
        after=upgrade(before,name)
        (dest/p.name).write_bytes(after)
        manifest[p.name]=[digest(before),digest(after)]
    (dest/'hd.json').write_text(json.dumps(manifest,indent=2),encoding='ascii')


def switch(root, pkg, enabled):
    check(b'chusanapp.exe' not in subprocess.check_output(['tasklist','/FI','IMAGENAME eq chusanApp.exe','/NH']).lower(),'Close CHUNITHM first')
    cfg=json.loads((pkg/'hd.json').read_text('ascii'))
    v3=pkg.parent/'Native-act05-v3'
    tex=(pkg/'hd.dds').read_bytes()
    check(digest(tex)==cfg['texture'] and digest((root/TEX).read_bytes())==ATLAS,'Unexpected texture')
    target=root/'texture'/('CHU_UI_CSK_'+digest(tex)[:12]+'.dds')
    ops=[]
    for p in (TARGET,COMMON):
        old=(v3/p.name).read_bytes()
        new=(pkg/p.name).read_bytes()
        current=(root/p).read_bytes()
        check([digest(old),digest(new)]==cfg[p.name] and current in (old,new),'Restore V3 natural mode before switching')
        ops.append((root/p,current,new if enabled else old))
    if enabled:
        if not target.exists():
            with target.open('xb') as f:f.write(tex)
        check(target.read_bytes()==tex,'Unexpected HD texture')
    done=[]
    try:
        for p,old,new in ops:
            if old==new:continue
            replace(p,old,new);done.append((p,old,new))
            check(p.read_bytes()==new,'Readback failed')
    except BaseException:
        for p,old,new in reversed(done):replace(p,new,old)
        raise
    if not enabled and target.exists() and target.read_bytes()==tex:target.unlink()
    print('V3 HD active' if enabled else 'V3 restored')


if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('mode',choices=['enable','restore'])
    args=parser.parse_args()
    pkg=Path(__file__).resolve().parent
    switch(pkg.parent.parent/'SDHD - MATE/data/surfboard',pkg,args.mode=='enable')
