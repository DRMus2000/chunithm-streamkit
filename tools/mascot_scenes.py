"""Build a reversible MATE native sprite test on the game's avatar action clock."""
import argparse
import json
import subprocess
from pathlib import Path
from struct import pack, pack_into, unpack_from
from native_mascot import TARGET, blocks, block, check, digest, replace

COMMON = Path('common/commonAvatar/CHU_UI_Common_Avatar_Position_00.srd')
BASE = '319ca95a1e70352ad7a67d9e67e2d4d83eac3ad361a1dcfb09ac4a5d84a9af8e'
PUBLIC = '4e5983a3f1dbaa48cf3f53a88fcd6f6d74c1349ac22596dee44989934e78942b'
V1 = '786cd51e2fe315ac12914bbdfac6c593287df2c2081b32be07299c8765b1f134'
ATLAS = '9383809478aa65077dcad00d3ab1c5bb69c7f4c53bae3effa0a3342361ee4653'
TEX = Path('texture') / ('CHU_UI_CSK_' + ATLAS[:12] + '.dds')


def sprite_motion(template, idx, duration, cycle):
    # Track 17 is a stepped CREF index. Do not extend any native action.
    frames = [(round(i*cycle/8), i%8) for i in range(1+duration*8//cycle)]
    if frames[-1][0] < duration:
        frames.append((duration, frames[-1][1]))
    track = bytearray(template[56221:56247])
    pack_into('<H',track,6,len(frames))
    pack_into('<I',track,22,duration)
    keys = bytearray()
    for frame,value in frames:
        key = bytearray(template[56263:56291])
        pack_into('<I',key,2,frame)
        pack_into('<I',key,8,value)
        keys += key
    return (block(b'MOT ',1,2,pack('<2sH2sH',b'Q\x05',idx,b'R\x06',1)) +
            block(b'TRK ',1,5,track) + block(b'KEY ',0,len(frames)*5,keys))


def build_model(source, template, v1, common):
    check(digest(source)==(PUBLIC if common else BASE) and digest(template)==BASE and digest(v1)==V1,'Unknown source')
    data = bytearray(source)
    if common:
        data[0x408] = 1
        data[0x3d3] = 0
    else:
        data[0x25a] = 1
        data[0x2c4] = data[0x2f9] = 0
    rec = list(blocks(data))
    start = next(i for i,(_,t,_,_,s) in enumerate(rec) if t==b'LAYR' and s[3:3+s[2]]==b'L_Common_Avatar_00')
    stop = next(i for i in range(start+1,len(rec)) if rec[i][1] in (b'LAYR',b'SCN ',b'TEXL',b'ANMS'))
    texid = next(k for _,t,k,_,_ in rec if t==b'TEXL')
    idx = 189 if common else 185
    last = 187 if common else 1
    out = bytearray(data[:16])
    # V1 contained the already tested CIMG + CREF and atlas definitions.
    test = list(blocks(v1))
    img = bytearray(next(x[4] for x in test if x[0]==853))
    pack_into('<H',img,8,idx)
    for off in (12,18,24,30):
        pack_into('<f',img,off,500. if off<20 else 250.)
    refs = b''.join(pack('<3sHH',b'\x4a\x45\0',texid,i) for i in range(8))
    texture = next(i for i,x in enumerate(test) if x[1]==b'TEX ' and b'CHU_UI_CSK_' in x[4])
    attr = bytearray(template[1189:1300]);pack_into('<H',attr,2,idx)
    pending = b''
    skip = -1
    for i,(pos,t,k,m,s) in enumerate(rec):
        if pending and (i==stop or t in (b'ANIM',b'CATR')):
            out += pending
            pending = b''
        if start <= i < stop:
            if t==b'LAYR':
                check(unpack_from('<H',s,29)[0]==idx,'Layer size')
                pack_into('<H',s,29,idx+1)
            elif t==b'NODE':
                at=2
                for j in range(idx):
                    tail=at+3+s[at+2]
                    if j==last:
                        check(s[tail+22:tail+26]==b'=\x05\xff\xff','Unexpected sibling')
                        pack_into('<H',s,tail+24,idx)
                    at=tail+28
                check(at==len(s),'Node stride')
                s[-2:]=b'\xfe\0\x03\x02\x0aCSK_Mascot'+template[429:453]+b'\xff\xff\xfd\0'
                m+=7
            elif t==b'TRS2':
                for j in {1,last}:
                    s[32+53*j]=0
                # 500 x 0.70 = 350 design pixels. Lift the larger public sprite above the bottom edge.
                new=bytearray(s[2:53]);pack_into('<ff',new,3,0.,-100. if common else -12.)
                s[-2:]=b'\xfe\0'+new+b'\xfd\0'
                m+=9
            elif t==b'DATA':
                k+=1
            elif t==b'CATL':
                out+=block(b'CIMG',1,20,img)+block(b'CREF',0,8,refs)
                k+=1
            elif t==b'ANIM':
                if rec[i-1][1]==b'CATR' and rec[i-1][4].startswith(b'Q\x06'):
                    out+=block(b'CATR',0,4,attr)
                duration=unpack_from('<h',s,6)[0]
                if duration == -1:
                    duration=0
                    for _,sub,_,_,payload in rec[i+1:stop]:
                        if sub in (b'ANIM', b'CATR'):
                            break
                        if sub==b'TRK ':
                            duration=max(duration,unpack_from('<i',payload,22)[0])
                if duration>0:
                    k+=1
                    pack_into('<H',s,2,unpack_from('<H',s,2)[0]+1)
                    pending=sprite_motion(template,idx,duration, 50 if common else 60)
        if t==b'TEXL':
            k+=1
            pack_into('<H',s,len(s)-2,k)
        if t==b'TEX ' and rec[i+2][1]!=b'TEX ':
            out+=block(t,k,m,s)+block(*rec[i+1][1:])
            for entry in test[texture:texture+2]:
                out+=block(*entry[1:])
            skip=i+1
            continue
        if i==skip:
            continue
        out+=block(t,k,m,s)
    return bytes(out)


def generate(root, dest, previous):
    template=(previous/'before.srd').read_bytes()
    v1=(previous/'native.srd').read_bytes()
    check(digest((root/TEX).read_bytes())==ATLAS,'Missing v1 texture')
    dest.mkdir(parents=True,exist_ok=False)
    hashes={}
    for path in (TARGET,COMMON):
        original=(root/path).read_bytes()
        check(digest(original)==(V1 if path==TARGET else PUBLIC),'Unexpected game version')
        result=build_model(template if path==TARGET else original,template,v1,path==COMMON)
        list(blocks(result))
        (dest/('before-'+path.name)).write_bytes(original)
        (dest/path.name).write_bytes(result)
        hashes[path.name]=digest(result)
    (dest/'hashes.json').write_text(json.dumps(hashes),encoding='ascii')
    print(hashes)


def switch(root,dest,enable):
    check(b'chusanapp.exe' not in subprocess.check_output(['tasklist','/FI','IMAGENAME eq chusanApp.exe','/NH']).lower(),'Close the game first')
    hashes=json.loads((dest/'hashes.json').read_text(encoding='ascii'))
    if enable:
        check(digest((root/TEX).read_bytes())==ATLAS,'Missing texture')
    ops=[]
    for path in (TARGET,COMMON):
        old=(dest/('before-'+path.name)).read_bytes()
        new=(dest/path.name).read_bytes()
        check(digest(old)==(V1 if path==TARGET else PUBLIC) and digest(new)==hashes[path.name],'Package changed')
        current=(root/path).read_bytes()
        check(current in (old,new),'Unexpected game resource')
        ops.append((root/path,current,new if enable else old))
    done=[]
    try:
        for p,original,result in ops:
            if original!=result:
                replace(p,original,result)
                done.append((p,original,result))
                check(p.read_bytes()==result,'Readback failed')
    except BaseException:
        for p,original,result in reversed(done):
            replace(p,result,original)
        raise
    print('V2 active' if enable else 'V1 restored')


if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('action',choices=['enable','restore'])
    parser.add_argument('surfboard',type=Path)
    args=parser.parse_args()
    switch(args.surfboard,Path(__file__).resolve().parent,args.action=='enable')
