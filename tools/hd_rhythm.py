"""Generate and switch a single, chart-specific native rehearsal on top of V3 HD."""
import argparse
import json
import subprocess
import sys
from pathlib import Path
from struct import pack, pack_into

from mascot_clock import Chart, catalog
from mascot_hd import TARGET, blocks, check, digest, replace
from native_mascot import block
from mascot_v3 import track


def schedule(chart, hz, shift, label):
    # Sample absolute beat, never round the duration of each loop individually.
    end = round((chart.last + 5000 - shift)*hz/1000)
    check(0 < end < 32767, '谱面时长超出当前动画范围')
    keys, tiles = [], {}
    for tick in range(end+1):
        bpm, _, frame = chart.sample(max(0, tick*1000/hz+shift))
        key = (frame,bpm if label else None)
        tile = tiles.setdefault(key,len(tiles)) if label else frame
        if not keys or keys[-1][1] != tile or tick==end:
            keys.append((tick,tile))
    check(len(keys)*5 < 65536, '动画关键帧过多')
    check(len(tiles)<=64, '变速段较多，请关闭 BPM 标签再试')
    return keys, tiles


def labelled(pkg, tiles):
    from PIL import Image,ImageDraw,ImageFont
    from io import BytesIO
    width=2048 if len(tiles)<=16 else 4096
    height=1024
    while width*height < len(tiles)*512*512:height*=2
    atlas=Image.new('RGBA',(width,height)); rects=[]
    font=ImageFont.truetype('arialbd.ttf',30)
    with Image.open(pkg/'hd.dds') as im:
        for (frame,bpm),index in tiles.items():
            x,y=4+512*(frame%4),4+512*(frame//4)
            u,v=40+(index*512)%width,4+(index*512//width)*512
            tile=im.crop((x,y,x+504,y+504)).resize((432,432),Image.Resampling.LANCZOS)
            atlas.paste(tile,(u,v+72))
            draw=ImageDraw.Draw(atlas)
            draw.rounded_rectangle((u+42,v,u+390,v+65),16,fill=(14,19,30,224))
            draw.text((u+216,v+22),f'TEST  {bpm:g} BPM',font=font,anchor='mm',fill='white')
            for i in range(8):
                a=u+74+36*i
                draw.rounded_rectangle((a,v+45,a+29,v+55),4,fill='#ffdc49' if i==frame else '#536379')
            rects.append((u,v,u+432,v+504))
    buf=BytesIO();atlas.save(buf,format='DDS')
    return buf.getvalue(),rects,atlas.size


def render(pkg, chart, hz, shift, label):
    data=(pkg/TARGET.name).read_bytes()
    template=(pkg.parent/'Native-act05-v1/before.srd').read_bytes()
    keys, tiles=schedule(chart,hz,shift,label)
    texture=None
    if label:
        texture,rects,size=labelled(pkg,tiles)
    out=bytearray(data[:16]);layer=mot=axis=0;custom=False;changes=0
    for pos,t,k,m,body in blocks(data):
        s=bytearray(body)
        if t==b'LAYR':layer+=1
        if layer==1:
            if t==b'ANIM' and b'A_Avatar_loop' in s:pack_into('<h',s,6,keys[-1][0])
            if t==b'MOT ':mot=s[2]
            if t==b'TRK ':axis=s[2]
            if mot==2 and axis==17 and t in (b'TRK ',b'KEY '):
                if t==b'TRK ':
                    out+=track(template,keys);changes+=1
                continue
            if label and t==b'CIMG':
                pack_into('<f',s,18,350*504/432);pack_into('<f',s,30,175+350*72/432)
                pack_into('<H',s,81,len(tiles))
            if label and t==b'CREF':
                m=len(tiles);s=b''.join(pack('<3sHH',b'JE\0',37,i) for i in range(m))
        if label and t==b'TEX ':
            custom=b'CHU_UI_CSK_' in s
            if custom:
                s[9:9+s[8]]=('CHU_UI_CSK_'+digest(texture)[:12]).encode('ascii')
                pack_into('<H2sH2sH',s,len(s)-10,size[0],b'A\x06',size[1],b'c\x06',len(tiles))
        if label and custom and t==b'CROP':
            m=len(rects);s=b''.join(pack('<3s4H',b'eE\x02',*r) for r in rects);custom=False
        out+=block(t,k,m,s)
    check(changes==1,'Unexpected sprite tracks')
    list(blocks(out))
    return bytes(out),texture


def apply(root, pkg, chart=None, hz=60, shift=0, label=False):
    def idle():
        check(b'chusanapp.exe' not in subprocess.check_output(['tasklist','/FI','IMAGENAME eq chusanApp.exe','/NH']).lower(),'请先退出游戏')
    idle()
    base=(pkg/TARGET.name).read_bytes()
    cfg=json.loads((pkg/'hd.json').read_text('ascii'))
    check(digest(base)==cfg[TARGET.name][1] and digest((pkg/'hd.dds').read_bytes())==cfg['texture'],'高清包校验失败')
    state=pkg/'rehearsal.json'
    current=(root/TARGET).read_bytes()
    prev=json.loads(state.read_text('ascii')) if state.exists() else {}
    check(current==base or digest(current)==prev.get('srd'),'请先启用 V3 HD 自然循环')
    new,tex=render(pkg,chart,hz,shift,label) if chart else (base,None)
    texture_hash=digest(tex) if tex else None
    if tex:
        path=root/'texture'/('CHU_UI_CSK_'+texture_hash[:12]+'.dds')
        if not path.exists():
            with path.open('xb') as f:f.write(tex)
        check(path.read_bytes()==tex,'调试贴图校验失败')
    idle()
    if current!=new:
        replace(root/TARGET,current,new)
        try:
            check((root/TARGET).read_bytes()==new,'动画校验失败')
            temp=state.with_suffix('.tmp')
            temp.write_text(json.dumps({'srd':digest(new),'texture':texture_hash}),encoding='ascii')
            temp.replace(state)
        except BaseException:
            replace(root/TARGET,new,current);raise
    previous=prev.get('texture')
    if previous and previous!=texture_hash and len(previous)==64 and all(c in 'abcdef0123456789' for c in previous):
        path=root/'texture'/('CHU_UI_CSK_'+previous[:12]+'.dds')
        if path.is_file() and digest(path.read_bytes())==previous:path.unlink()


def main():
    pkg=Path(__file__).resolve().parent
    sys.path.insert(0,str(pkg.parent/'Native-act05-v3/py'))
    game=pkg.parent.parent/'SDHD - MATE';root=game/'data/surfboard'
    print('1  恢复高清自然循环\n2  指定谱面律动\n3  指定谱面律动 + BPM 测试条')
    mode=input('选择：').strip()
    if mode=='1':apply(root,pkg);print('已恢复 V3 HD 自然循环');return
    if mode not in ('2','3'):return
    print('仅用于固定曲目测试，不会自动切歌。打完后请退出游戏，选 1 恢复。')
    song=int(input('曲目 ID（默认 2966 月葬；38 天ノ弱）：') or '2966')
    diff=int(input('难度（默认 3 MASTER）：') or '3')
    path=catalog(game).get((song,diff));check(path is not None,'未找到谱面')
    chart=Chart(path);check(max(map(abs,chart.errors))<2,'谱面时间未通过校验')
    shift=int(input('时间偏移 ms（正值提前，默认 0）：') or '0')
    hz=int(input('动画时基（默认 60，若快一倍请试 120）：') or '60')
    check(hz in (30,60,120) and abs(shift)<=5000,'参数超出范围')
    apply(root,pkg,chart,hz,shift,mode=='3')
    print('已启用高清谱面测试',path.name,'起始 BPM',chart.bpms[0],'每两拍循环一次')


if __name__=='__main__':
    try:main()
    except Exception as e:print('已停止：',e);sys.exit(1)
