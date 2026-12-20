"""Build lossless BGRA frame packs from the user's local mascot filmstrips."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import sys

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'build_zig/py'))
from PIL import Image,ImageFilter


def prepare_frames(path):
    meta=json.loads(path.read_bytes())
    w,h,n=(int(meta[k]) for k in ('w','h','frames'))
    beats=int(meta['loopBeats'])
    lengths=[round(ms*meta.get('naturalMul',1)) for ms in meta['durations']]
    if not (1<=n<=64 and 1<=beats<=16 and n==len(lengths) and all(1<=x<=60000 for x in lengths)):
        raise ValueError(path.name)
    with Image.open(path.with_suffix('.webp')) as sheet:
        if sheet.size != (w*n,h):raise ValueError('Invalid sheet: '+path.name)
        frames=[sheet.crop((i*w,0,(i+1)*w,h)).convert('RGBA') for i in range(n)]
        opaque='A' not in sheet.getbands()
    boxes=[f.getbbox() for f in frames if f.getbbox()]
    left,top=min(b[0] for b in boxes),min(b[1] for b in boxes)
    width=max(b[2] for b in boxes)-left
    height=max(b[3] for b in boxes)-top
    side=max(width,height)
    left-=(side-width)//2
    top-=side-height
    result=[]
    for frame in frames:
        # Single crop for the entire strip. No per-frame recentering or alpha threshold.
        im=frame.crop((left,top,left+side,top+side)).resize((504,504),Image.Resampling.LANCZOS)
        rgb=im.convert('RGB').filter(ImageFilter.UnsharpMask(radius=1.1,percent=48,threshold=5))
        rgb.putalpha(im.getchannel('A'))
        tile=Image.new('RGBA',(512,512));tile.paste(rgb,(4,4));result.append(tile)
    return result,beats,lengths,opaque


def build(web,out):
    out.mkdir(parents=True,exist_ok=True)
    names=sorted(p.stem[7:] for p in web.glob('mascot_*.webp') if re.fullmatch(r'mascot_[A-Za-z0-9_-]{1,48}',p.stem))
    preview=Image.new('RGB',(3*224,((len(names)+2)//3)*224),(63,61,77))
    info={}
    for i,name in enumerate(names):
        frames,beats,lengths,opaque=prepare_frames(web/f'mascot_{name}.json')
        n=len(frames)
        path=out/(name+'.csk')
        with path.open('wb') as f:
            f.write(struct.pack('<4sII',b'CSK5',n,beats));f.write(struct.pack(f'<{n}I',*lengths))
            for tile in frames:f.write(tile.tobytes('raw','BGRA'))
        with path.open('rb') as f:
            f.seek(12+4*n)
            for tile in frames:
                read=Image.frombytes('RGBA',(512,512),f.read(512*512*4),'raw','BGRA')
                if read.tobytes()!=tile.tobytes() or not read.getbbox():raise ValueError(name)
        thumb=frames[0].resize((210,210),Image.Resampling.LANCZOS)
        preview.paste(thumb,(i%3*224+7,i//3*224+7),thumb)
        info[name]=dict(frames=n,beats=beats,duration=sum(lengths),opaque=opaque,sha256=hashlib.sha256(path.read_bytes()).hexdigest())
        print(name,n,beats,sum(lengths),opaque)
    preview.save(out/'preview.png')
    (out/'index.json').write_text(json.dumps(info,indent=2),encoding='ascii')


if __name__=='__main__':
    parser=argparse.ArgumentParser();parser.add_argument('web',type=Path);parser.add_argument('output',type=Path)
    args=parser.parse_args();build(args.web,args.output)
