"""C2S tempo and a read-only Streamkit /state timing diagnostic. No game writes."""
import argparse
from bisect import bisect_right
import csv
import json
import math
from pathlib import Path
from time import monotonic, sleep
from urllib.request import urlopen


class Chart:
    def __init__(self, path):
        header = {}
        changes = []
        for line in path.read_bytes().splitlines():
            cols = line.split()
            if len(cols) < 2:
                continue
            key = cols[0]
            if key == b'BPM':
                changes.append((int(cols[1]), int(cols[2]), float(cols[3])))
            elif key in (b'RESOLUTION', b'BPM_DEF', b'T_FIRST_MSEC', b'T_FINAL_MSEC', b'T_FIRST_RES', b'T_FINAL_RES'):
                header[key] = float(cols[1])
        self.res = header[b'RESOLUTION']
        if self.res <= 0:
            raise ValueError('Invalid C2S resolution')
        # T_*_RES is on a fixed four-quarter grid; MET is not a rate multiplier.
        points = {0: header[b'BPM_DEF']}
        for bar, tick, bpm in changes:
            points[bar*self.res + tick] = bpm
        self.ms, self.beats, self.bpms = [], [], []
        for tick, bpm in sorted(points.items()):
            if not math.isfinite(bpm) or bpm <= 0 or tick < 0:
                raise ValueError('Invalid tempo')
            beat = tick*4/self.res
            if self.bpms and bpm == self.bpms[-1]:
                continue
            at = self.at_beat(beat) if self.beats else 0
            self.ms.append(at)
            self.beats.append(beat)
            self.bpms.append(bpm)
        self.first = header[b'T_FIRST_MSEC']
        self.last = header[b'T_FINAL_MSEC']
        self.errors = [self.at_beat(header[k+b'_RES']*4/self.res)-header[k+b'_MSEC'] for k in (b'T_FIRST',b'T_FINAL')]

    def at_beat(self, beat):
        i = max(0,bisect_right(self.beats,beat)-1)
        return self.ms[i]+(beat-self.beats[i])*60000/self.bpms[i]

    def sample(self, ms, frames=8, loop=2):
        i = max(0,bisect_right(self.ms,ms)-1)
        beat = self.beats[i]+(ms-self.ms[i])*self.bpms[i]/60000
        return self.bpms[i], beat, math.floor(beat*frames/loop+1e-8)%frames


def catalog(root):
    paths = {}
    for folder in [root/'data/A000', *sorted((root/'bin/option').glob('*'))]:
        for p in (folder/'music').glob('music*/*.c2s'):
            parts = p.stem.split('_')
            if len(parts)==2 and all(x.isdecimal() for x in parts):
                paths[tuple(map(int,parts))] = p
    return paths


def watch(paths, port, offset, out):
    # Estimates are intentionally kept distinct from a native playback timestamp.
    writer = csv.writer(out)
    writer.writerow(['song','diff','source','est_ms','bpm','beat','target_frame','judgments','poll_ms'])
    previous = None
    start = chart = None
    total = None
    last_log = 0
    while True:
        t = monotonic()
        try:
            with urlopen(f'http://127.0.0.1:{port}/state',timeout=0.6) as r:
                game = json.load(r)['game']
        except (OSError, ValueError, KeyError):
            start = total = previous = None
            sleep(.5)
            continue
        now = monotonic()
        key = (game['music_id'],game['difficulty'])
        n = sum(game.get(k,0) for k in ('justice_crit','justice','attack','miss'))
        if not game.get('in_game'):
            start = previous = None
            total = 0
        elif key != previous or (total is not None and n < total):
            previous, start, chart = key, None, None
            if key in paths:
                try:
                    chart = Chart(paths[key])
                    if max(map(abs,chart.errors)) > 2:
                        chart = None
                except (KeyError,ValueError,OSError,IndexError):
                    chart = None
            print('\n',key,'waiting for first judgment' if chart else 'chart unavailable')
        if game.get('in_game'):
            if chart and total==0 and n>0:
                start = (t+now)/2-chart.first/1000
                source = 'EST-MISS' if game.get('miss') else 'EST-JUDGE'
            if chart and start is not None and now-last_log >= .05:
                ms=(now-start)*1000+offset
                bpm,beat,frame=chart.sample(ms)
                print(f'\r{source}  {ms/1000:7.3f}s  BPM {bpm:7.3f}  beat {beat:8.3f}  target {frame+1}/8  ',end='',flush=True)
                writer.writerow([*key,source,round(ms,2),bpm,round(beat,4),frame+1,n,round((now-t)*1000,2)])
                last_log=now
                out.flush()
            total=n
        sleep(.032)


if __name__=='__main__':
    ap=argparse.ArgumentParser()
    ap.add_argument('game',type=Path)
    ap.add_argument('--port',type=int,default=8770)
    ap.add_argument('--offset',type=float,default=0)
    ap.add_argument('--log',type=Path,required=True)
    args=ap.parse_args()
    print('Streamkit BPM diagnostic: estimated from first judgment. Ctrl+C to stop.')
    with args.log.open('x',newline='',encoding='utf8') as f:
        try:
            watch(catalog(args.game),args.port,args.offset,f)
        except KeyboardInterrupt:
            pass
