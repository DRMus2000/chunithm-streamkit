"""Prepare the real-time act05 test kit from the known HD pack and local C2S files."""
from pathlib import Path
from struct import pack,pack_into
import json, shutil, sys, subprocess, re
from mascot_clock import catalog,Chart
from native_mascot import blocks,digest,check,replace,TARGET

TEX=Path('texture/CHU_UI_CSK_Live_act05.dds')
PLUGIN=Path('bin/chunithm_streamkit.asi')
SRD=Path('data/surfboard')/TARGET
ATLAS=Path('data/surfboard')/TEX


def charts(game,out):
    entries=[]
    for (song,diff),path in sorted(catalog(game).items()):
        try:
            c=Chart(path)
            if max(map(abs,c.errors))>=2 or diff>9 or c.last<c.first or c.first<0:continue
            times=sorted({round(c.at_beat((int(m)*c.res+int(t))*4/c.res)) for m,t in re.findall(
                rb'(?m)^(?:TAP|CHR|XTP)\s+(\d+)\s+(\d+)',path.read_bytes())})
            taps=[t for j,t in enumerate(times) if (not j or t-times[j-1]>110) and (j+1==len(times) or times[j+1]-t>110)]
            entries.append(pack('<6I',song,diff,int(c.first),int(c.last),len(c.ms),len(taps))+
                b''.join(pack('<3d',*v) for v in zip(c.ms,c.beats,c.bpms))+pack(f'<{len(taps)}i',*taps))
        except (OSError,KeyError,ValueError,IndexError):continue
    out.write_bytes(pack('<4sI',b'CSK4',len(entries))+b''.join(entries))
    print('Validated charts:',len(entries))


def prepare(game,folder,plugin):
    hd=folder.parent/'Native-act05-v3-hd'
    folder.mkdir(exist_ok=False)
    original=(game/SRD).read_bytes()
    check(original==(hd/TARGET.name).read_bytes(),'Expected V3 HD')
    check(not (game/ATLAS).exists(),'Live atlas already exists')
    src=(hd/'hd.dds').read_bytes()
    check(digest(src)==json.loads((hd/'hd.json').read_text())['texture'],'Unexpected HD source')
    buf=bytearray(src[:128]);pack_into('<III',buf,12,4096,512,2048)
    for n in range(8):
        for row in range(512):
            start=128+((n//4*512+row)*2048+n%4*512)*4
            buf.extend(src[start:start+2048])
    (folder/TEX.name).write_bytes(buf)
    data=bytearray(original);records=list(blocks(original))
    idx=next(i for i,r in enumerate(records) if r[1]==b'TEX ' and b'CHU_UI_CSK_' in r[4]);off,_,_,_,s=records[idx]
    name=TEX.stem.encode();delta=len(name)-s[8]
    crop=records[idx+1][0]
    for i in range(8):pack_into('<4H',data,crop+19+11*i,4,4+i*512,508,508+i*512)
    pack_into('<H2sH',data,off+16+len(s)-10,512,b'A\x06',4096)
    data[off+24:off+25+s[8]]=bytes([len(name)])+name
    pack_into('<I',data,off+4,len(s)+8+delta)
    check(len(list(blocks(data)))==len(records),'Unexpected resource layout')
    (folder/TARGET.name).write_bytes(data)
    (folder/'live.ini').write_text('[mascot]\nenabled=1\ndebug=1\nloop_beats=2\noffset_ms=0\nmiss_ms=120\n',encoding='ascii')
    charts(game,folder/'charts.bin')
    for file in ['live_package.py','mascot_clock.py','native_mascot.py','live-control.cmd','live_control.py']:
        shutil.copy2(Path(__file__).with_name(file),folder/file)
    shutil.copy2(plugin,folder/PLUGIN.name)
    files={}
    for p in [PLUGIN,SRD]:
        shutil.copy2(game/p,folder/('before-'+p.name))
        files[p.name]=[digest((game/p).read_bytes()),digest((folder/p.name).read_bytes())]
    files[TEX.name]=digest(buf)
    (folder/'files.json').write_text(json.dumps(files,indent=2),encoding='ascii')


def switch(game,folder,enable):
    check(b'chusanapp.exe' not in subprocess.check_output(['tasklist','/FI','IMAGENAME eq chusanApp.exe','/NH']).lower(),'请先退出游戏')
    apply_files(game,folder,enable)


def apply_files(game,folder,enable):
    hashes=json.loads((folder/'files.json').read_text('ascii'));ops=[]
    for p in [PLUGIN,SRD]:
        old=(folder/('before-'+p.name)).read_bytes();new=(folder/p.name).read_bytes();current=(game/p).read_bytes()
        # A launcher-managed plugin stays installed when switching the SRD back to HD.
        if p==PLUGIN and digest(current) in hashes.get('launcher_plugins',[]):
            continue
        check([digest(old),digest(new)]==hashes[p.name] and current in (old,new),'Unexpected version: '+p.name)
        ops.append((game/p,current,new if enable else old))
    texture=(folder/TEX.name).read_bytes();target=game/ATLAS
    check(digest(texture)==hashes[TEX.name],'Invalid DDS')
    if enable:
        if not target.exists():
            with target.open('xb') as f:f.write(texture)
        check(target.read_bytes()==texture,'Texture conflict')
    done=[]
    try:
        for p,current,new in ops:
            if current==new:continue
            replace(p,current,new);done.append((p,current,new));check(p.read_bytes()==new,'Readback failed')
    except BaseException:
        for p,current,new in reversed(done):replace(p,new,current)
        raise
    if not enable and target.exists() and target.read_bytes()==texture:target.unlink()
    print('V4 live' if enable else 'Restored V3 HD and previous ASI')
