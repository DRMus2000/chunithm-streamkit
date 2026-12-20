"""Local test kit, launched from AvatarBackup/Native-act05-v3."""
import json
import sys
import time
from pathlib import Path
from mascot_clock import Chart, catalog, watch
from mascot_v3 import TARGET, build, digest, install


def main():
    normal=Path(__file__).resolve().parent
    base=normal.parent
    game=base.parent/'SDHD - MATE'
    root=game/'data/surfboard'
    print('1  V3 自然循环（所有曲目）\n2  指定谱面测试：显示预设 BPM 和 8 帧指示条\n3  只读实时诊断（Streamkit 8770，首判估时）\n4  恢复 V2\n0  退出')
    mode=input('选择：').strip()
    if mode=='3':
        file=normal/time.strftime('clock-%Y%m%d-%H%M%S.csv')
        print('请在第一音之前启动。等待游戏和 Streamkit；首判后开始估算，Ctrl+C 停止。日志：',file)
        with file.open('x',encoding='utf8',newline='') as out:
            watch(catalog(game),8770,0,out)
        return
    if mode not in ('1','2','4'):return
    requested=normal
    if mode=='2':
        print('测试时间从游玩动画开始算，不会自动切歌。换歌前需退出游戏，选 1 恢复自然循环。')
        song=int(input('歌曲 ID（默认 2966 月葬）：') or '2966')
        diff=int(input('难度 0~5（默认 3 MASTER）：') or '3')
        shift=int(input('时间偏移 ms（默认 0，正值提前）：') or '0')
        path=catalog(game).get((song,diff))
        if not path:raise ValueError('未找到对应谱面')
        c=Chart(path)
        if max(map(abs,c.errors))>2:raise ValueError('时间校验未通过')
        requested=base/f'Native-act05-v3-test-{song}-{diff}-{shift}'
        if not requested.exists():
            sys.path.insert(0,str(normal/'py'))
            build(base,requested,c,shift)
        print(path.name, 'BPM:', c.bpms[:10])
    if mode=='4':requested=None
    # Identify the installed variant from actual file bytes, not a saved preference.
    current=digest((root/TARGET).read_bytes())
    active=None
    for folder in [normal,*base.glob('Native-act05-v3-test-*')]:
        if (folder/'hashes.json').exists() and json.loads((folder/'hashes.json').read_text())[TARGET.name]==current:
            active=folder
            break
    if active and active!=requested:install(root,active,False)
    if requested:
        try:install(root,requested,True)
        except Exception:
            if active and active!=requested:install(root,active,True)
            raise
    print('已完成。')


if __name__=='__main__':
    try:main()
    except KeyboardInterrupt:pass
    except Exception as e:print('操作停止：',e);sys.exit(1)
