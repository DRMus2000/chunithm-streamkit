import configparser
from pathlib import Path
from live_package import switch
from public_skin import apply as public_skin

base=Path(__file__).resolve().parent
ini=base/'live.ini'
while True:
    cfg=configparser.ConfigParser();cfg.read(ini,encoding='ascii');s=cfg['mascot']
    print('\n实时律动 V4  当前设置：',dict(s))
    print('1 显示/隐藏 BPM 测试条   2 时间偏移   3 循环拍数   4 律动/自然播放\n5 退出游戏后恢复 V3 HD    6 退出游戏后启用 V4    0 离开')
    try:
        action=input('选择：').strip()
        if action=='0':break
        if action in ('5','6'):
            game=base.parent.parent/'SDHD - MATE'
            root=game/'data/surfboard'
            if action=='5':
                public_skin(root,base.parent,False)
                switch(game,base,False)
            else:
                switch(game,base,True)
                public_skin(root,base.parent,True)
            continue
        if action in ('1','4'):
            key='debug' if action=='1' else 'enabled';s[key]='0' if s.getboolean(key) else '1'
        elif action=='2':s['offset_ms']=str(max(-2000,min(2000,int(input('毫秒，正值提前，负值延后：')))))
        elif action=='3':s['loop_beats']=str(max(0,min(16,int(input('几拍循环一次（0 自动，1 至 16）：')))))
        else:continue
        temp=ini.with_suffix('.tmp')
        with temp.open('w',encoding='ascii') as out:cfg.write(out,space_around_delimiters=False)
        temp.replace(ini)
    except (ValueError,OSError) as exc:print(exc)
