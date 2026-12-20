"""V3: independent image tracks on the outer layout, with optional chart rehearsal."""
import argparse
import json
from pathlib import Path
from struct import pack, pack_into, unpack_from
from native_mascot import TARGET, blocks, block, check, digest
from mascot_scenes import COMMON, BASE, ATLAS, PUBLIC, V1, TEX, sprite_motion
from mascot_clock import Chart


def track(template, keys, loop=True):
    s = bytearray(template[56221:56247])
    pack_into('<H', s, 6, len(keys))
    pack_into('<I', s, 10, 0x123 if loop else 0x23)
    pack_into('<I', s, 22, keys[-1][0])
    values = bytearray()
    for tick, image in keys:
        k = bytearray(template[56263:56291])
        pack_into('<I',k,2,tick)
        pack_into('<I',k,8,image)
        values += k
    return block(b'TRK ',1,5,s)+block(b'KEY ',0,len(keys)*5,values)


def song_keys(chart, shift_ms=0):
    # Calibration only: assumes a 60 Hz animation clock. Never label it live data.
    length = min(32000,round((chart.last+4000-shift_ms)*.06))
    keys=[]
    rates = sorted(set(chart.bpms))
    for tick in range(length+1):
        bpm,_,frame=chart.sample(max(0,tick*1000/60+shift_ms))
        frame += 8*rates.index(bpm)
        if not keys or frame!=keys[-1][1] or tick==length:
            keys.append((tick,frame))
    check(1<len(keys)<13000,'Chart duration out of range')
    return keys


def gameplay(v1, template, chart=None, shift_ms=0, debug=None):
    # V1 used the floor sprite, which is never targeted by reactions or judgment events.
    data=bytearray(v1)
    pack_into('<ff',data,681,8.,-5.)
    out=bytearray(data[:16])
    keys=song_keys(chart,shift_ms) if chart else [(i*6,i%8) for i in range(9)]
    anim=mot=tr=None
    for pos,t,k,m,s in blocks(data):
        if pos==853:
            for at,size in [(12,350),(18,406 if chart else 350),(24,175),(30,231 if chart else 175)]:
                pack_into('<f',s,at,size)
            if chart:pack_into('<H',s,81,len(debug['rects']))
        if t==b'CREF' and pos==976 and chart:
            m=len(debug['rects'])
            s=b''.join(pack('<3sHH',b'JE\0',37,i) for i in range(m))
        if t==b'LAYR' and pos!=168:
            if chart:
                rest=list(blocks(data))
                i=next(i for i,r in enumerate(rest) if r[1]==b'TEX ' and b'CHU_UI_CSK_' in r[4])
                off,_,_,_,tex=rest[i]
                tex[9:9+tex[8]]=debug['name'].encode('ascii')
                pack_into('<H2xH2xH',tex,len(tex)-10,debug['size'],debug['size'],len(debug['rects']))
                crops=b''.join(pack('<3s4H',b'eE\x02',*rect) for rect in debug['rects'])
                out+=data[pos:off]+block(b'TEX ',1,5,tex)+block(b'CROP',0,len(debug['rects']),crops)+data[rest[i+2][0]:]
            else:
                out+=data[pos:]
            break
        if t==b'ANIM':
            anim=s[11:11+s[10]]
            if anim==b'A_Avatar_loop':
                pack_into('<h',s,6,keys[-1][0])
        if t==b'MOT ':mot=s[2]
        if t==b'TRK ':tr=s[2]
        if mot==2 and tr==17 and t in (b'TRK ',b'KEY '):
            if t==b'TRK ':out+=track(template,keys)
            continue
        if t==b'KEY ' and mot==2 and tr==1:
            for offset in range(8,len(s),28):pack_into('<f',s,offset,-5.)
        out+=block(t,k,m,s)
    return bytes(out)


def public(source,template,v1):
    # Add a sibling of REF_Avatar. Its parent carries scene visibility; speech and
    # counters stay in their original branch. No new tracks in L_Common_Avatar_00.
    data=bytearray(source)
    data[0x3d3]=0
    out=bytearray(data[:16])
    ref=list(blocks(v1))
    img=bytearray(next(s for i,t,k,m,s in ref if i==853))
    pack_into('<H',img,8,11)
    for off,v in [(12,430),(18,430),(24,215),(30,215)]:pack_into('<f',img,off,v)
    tex=next(i for i,x in enumerate(ref) if x[1]==b'TEX ' and b'CHU_UI_CSK_' in x[4])
    attr=bytearray(template[1189:1300]);pack_into('<H',attr,2,11)
    loops={b'A_loop_Default',b'A_loop_MapSelect',b'A_Continue_loop'}
    anim=None
    for pos,t,k,m,s in blocks(data):
        if pos==190:
            check(s[29:33]==b'!\x06\x0b\x00','Unexpected public node count')
            pack_into('<H',s,31,12)
        elif pos==327:
            sibling=s.index(b'REF_Avatar\x30')+10+24
            check(s[sibling:sibling+2]==b'\xff\xff','Unexpected sibling')
            pack_into('<h',s,sibling,11)
            s[-2:]=b'\xfe\0\x03\x02\x0aCSK_Mascot'+template[429:453]+b'\xff\xff\xfd\0'
            m+=7
        elif pos==825:
            new=bytearray(s[2:53]);pack_into('<ff',new,3,-6.,-76.)
            s[-2:]=b'\xfe\0'+new+b'\xfd\0';m+=9
        elif pos==1426:k+=1
        elif pos==2392:
            out+=block(b'CIMG',1,20,img)+block(b'CREF',0,8,b''.join(pack('<3sHH',b'JE\0',16,j) for j in range(8)))
            k+=1
        elif pos==4660:out+=block(b'CATR',0,4,attr)
        if t==b'ANIM' and pos<21450:
            anim=bytes(s[11:11+s[10]])
            if anim in loops or anim==b'A_Gameover_inout':
                k+=1;pack_into('<H',s,2,k-1)
                if anim in loops:
                    pack_into('<h',s,6,48);s[-4]=1
        if t==b'CATR' and m==3 and pos<21450 and anim in loops|{b'A_Gameover_inout'}:
            duration=48 if anim in loops else 180
            out+=sprite_motion(template,11,duration,48)
        if pos==853078:
            k+=1;pack_into('<H',s,len(s)-2,k)
        if pos==858408:
            for entry in ref[tex:tex+2]:out+=block(*entry[1:])
        out+=block(t,k,m,s)
    return bytes(out)


def debug_atlas(base, dest, chart):
    from PIL import Image, ImageDraw, ImageFont
    rates=sorted(set(chart.bpms))
    check(len(rates)<=32,'Test atlas supports at most 32 unique BPM values')
    size=2048 if len(rates)<=8 else 4096
    cols=size//256
    with Image.open(base/'Native-act05-v1/atlas.dds') as atlas:
        source=atlas.convert('RGBA')
    image=Image.new('RGBA',(size,size));rects=[]
    font=ImageFont.truetype('arialbd.ttf',15)
    for bpm in rates:
        for frame in range(8):
            x,y=frame%4*256+4,frame//4*256+4
            u,v=len(rects)%cols*256+22,len(rects)//cols*256+5
            image.paste(source.crop((x,y,x+248,y+248)).resize((212,212),Image.Resampling.LANCZOS),(u,v+34))
            draw=ImageDraw.Draw(image);draw.rounded_rectangle((u+24,v,u+188,v+31),8,fill=(14,19,30,218))
            draw.text((u+106,v+10),f'TEST   {bpm:g} BPM',font=font,anchor='mm',fill='white')
            for index in range(8):
                a=u+41+index*17
                draw.rounded_rectangle((a,v+22,a+12,v+26),2,fill='#ffdc49' if index==frame else '#536379')
            rects.append((u,v,u+212,v+246))
    file=dest/'debug.dds';image.save(file,pixel_format='DXT5')
    name='CHU_UI_CSK_'+digest(file.read_bytes())[:12]
    return dict(name=name,rects=rects,size=size)


def build(base, dest, chart=None, shift_ms=0):
    template=(base/'Native-act05-v1/before.srd').read_bytes()
    v1=(base/'Native-act05-v1/native.srd').read_bytes()
    common=(base/'Native-act05-v2'/('before-'+COMMON.name)).read_bytes()
    check((digest(template),digest(v1),digest(common))==(BASE,V1,PUBLIC),'Unrecognized original')
    dest.mkdir(exist_ok=False,parents=True)
    debug=debug_atlas(base,dest,chart) if chart else None
    files={TARGET:gameplay(v1,template,chart,shift_ms,debug),COMMON:public(common,template,v1)}
    for p,data in files.items():
        list(blocks(data))
        (dest/p.name).write_bytes(data)
    hashes={p.name:digest(b) for p,b in files.items()}
    if debug:hashes['debug.dds']=digest((dest/'debug.dds').read_bytes())
    (dest/'hashes.json').write_text(json.dumps(hashes),encoding='ascii')


def install(root, package, enabled):
    # Retain the exact V2 files for rollback, independently of V1's own backups.
    from native_mascot import replace
    import subprocess
    check(b'chusanapp.exe' not in subprocess.check_output(['tasklist','/FI','IMAGENAME eq chusanApp.exe','/NH']).lower(),'Exit the game first')
    if enabled:check(digest((root/TEX).read_bytes())==ATLAS,'Missing texture')
    hashes=json.loads((package/'hashes.json').read_text('ascii'))
    ops=[]
    for p,expected in [(TARGET,'748ea433a21696e3648894174e3371558404c4068fdf3f9c1d0f34292ca10b33'),(COMMON,'ac155e43107cd8b42b20e3f82d35b6437cc515955bc407955e3c0acc5ae6675d')]:
        v2=(package.parent/'Native-act05-v2'/p.name).read_bytes()
        v3=(package/p.name).read_bytes()
        current=(root/p).read_bytes()
        check(digest(v2)==expected and digest(v3)==hashes[p.name] and current in (v2,v3),'Unexpected SRD; stopped')
        ops.append((root/p,current,v3 if enabled else v2))
    if 'debug.dds' in hashes:
        tex=(package/'debug.dds').read_bytes()
        check(digest(tex)==hashes['debug.dds'],'Debug atlas mismatch')
        path=root/'texture'/('CHU_UI_CSK_'+digest(tex)[:12]+'.dds')
        if enabled and not path.exists():
            with path.open('xb') as f:f.write(tex)
        if enabled:check(path.read_bytes()==tex,'Texture conflict')
    done=[]
    try:
        for p,old,new in ops:
            if old==new:continue
            replace(p,old,new);done.append((p,old,new))
            check(p.read_bytes()==new,'Readback failed')
    except BaseException:
        for p,old,new in reversed(done):replace(p,new,old)
        raise
    if not enabled and 'debug.dds' in hashes and path.is_file() and path.read_bytes()==tex:path.unlink()
    print('V3 active' if enabled else 'V2 restored')


if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('action',choices=['enable','restore'])
    parser.add_argument('root',type=Path)
    args=parser.parse_args()
    install(args.root,Path(__file__).resolve().parent,args.action=='enable')
