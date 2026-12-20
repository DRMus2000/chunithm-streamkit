"""Compare candidate ADX2 counters against elapsed time and C2S first-note markers."""
import argparse
import re
from pathlib import Path
from statistics import median


def runs(path):
    rows=[]
    with path.open(encoding='utf8',errors='replace') as f:
        for line in f:
            if 'clock-probe: song=' not in line:
                continue
            r={k:float(v) for k,v in re.findall(r'(\w+)=(-?\d+(?:\.\d+)?)',line)}
            if not {'song','diff','elapsed','est','count','driver','a','b','newA','newB'}<=r.keys():
                continue
            if rows and (r['elapsed']<=rows[-1]['elapsed'] or r['song']!=rows[-1]['song']):
                yield rows
                rows=[]
            rows.append(r)
    if rows:yield rows


def metrics(rows,key):
    points=[r for r in rows if r[key]>=0]
    if not points:return {'valid':0}
    changes=sum(r['new'+key.upper()]>0 for r in points[1:])
    deltas=[r[key]-r['est'] for r in points if r['est']>=0]
    pairs=[(p,q) for p,q in zip(points,points[1:]) if not q['new'+key.upper()]]
    wall=sum(q['elapsed']-p['elapsed'] for p,q in pairs)
    advance=sum(q[key]-p[key] for p,q in pairs)
    return dict(valid=len(points),before_judge=sum(p['count']==0 for p in points),
        voice_changes=changes,backwards=sum(q[key]<p[key] for p,q in pairs),
        ratio=round(advance/wall,5) if wall else None,
        median_delta_ms=round(median(deltas),2) if deltas else None,
        first_judgment_counter=next((r[key] for r in points if r['count']>0),None))


if __name__=='__main__':
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('log',type=Path)
    for group in runs(ap.parse_args().log):
        print('song',int(group[0]['song']),'difficulty',int(group[-1]['diff']),
              'driver hits',int(sum(r['driver'] for r in group)),'/',len(group))
        for slot,key in [(47,'a'),(48,'b')]:print(slot,metrics(group,key))
