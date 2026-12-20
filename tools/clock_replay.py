"""Offline clock checks. Reads existing diagnostic files only; no Yume runtime dependency."""
from collections import Counter, defaultdict
from pathlib import Path
import argparse
import json
import math
import re
from statistics import median


def summarize(values):
    if not values:
        return {'n': 0}
    ordered = sorted(abs(v) for v in values)
    return {'n':len(values), 'median':round(median(values),5),
            'p95_abs':round(ordered[math.ceil(.95*len(values))-1],5),
            'max_abs':round(ordered[-1],5)}


def analyze(root):
    stages = Counter()
    samples = defaultdict(list)
    rates = Counter()
    selections = Counter()
    native_offsets = Counter()
    offsets = defaultdict(list)
    for path in sorted(root.glob('practice-*.log')):
        for line in path.read_text(errors='replace').splitlines():
            x = dict(re.findall(r'(\w+)=([^\s]+)',line))
            if x.get('stage') == 'song-entry' and 'nativeA_u' in x:
                native_offsets[x['nativeA_u']] += 1
            if 'clock segment ' in line:
                reason = x['reason']
                stages[reason] += 1
                # Compare anchors across a discontinuity, not across separate songs.
                if reason in ('pause','seek','resume'):
                    offsets[path.name,x['epoch']].append(float(x['S0'])/0.06-float(x['C0']))
            if x.get('stage') == 'resume' and 'C_confirm' in x:
                rate = float(x['rate'])
                rates[rate] += 1
                content = float(x['C_confirm']) - float(x['C_hold'])
                sequence = float(x['S_confirm']) - float(x['S_hold'])
                samples['sequence_vs_content_ms'].append(sequence/.06-content)
                estimate = float(x['queryDelta'])*rate
                samples['resume_query_vs_content_ms'].append(estimate-content)
                source = 'query'
                # Rate transition: the new rate need not have applied to all
                # samples played since the old anchor. Compare both estimates.
                if x.get('sourceHz','unknown')!='unknown' and float(x['sourceHz'])>0:
                    audio_ms=(int(x['inputCount'])-int(x['deduct']))*1000/float(x['sourceHz'])
                    samples['resume_audio_vs_content_ms'].append(audio_ms-content)
                    if x.get('startQ12','unknown')!='unknown' and abs(int(x['startQ12'])/4096-rate)>1e-6:
                        samples['rate_transition_audio_ms'].append(audio_ms-content)
                        estimate, source = audio_ms, 'samples_at_rate_transition'
                # Candidate rule inferred from this log set, not a live clock.
                selections[source] += 1
                samples['candidate_resume_error_ms'].append(estimate-content)
            if x.get('stage') == 'startup' and x.get('phaseSource') == 'cri-step':
                hz = float(x['S_cri_currentHz'])
                if hz > 0:
                    samples['cri_sample_conversion_ms'].append(float(x['S_cri'])*1000/hz-float(x['S_cri_durationMs']))
    # Compare forward prediction with a later observation. Varying collection
    # latency contributes to this residual; this is NOT a speaker latency test.
    for path in sorted((root/'flight').glob('*/events.jsonl')):
        anchor = None
        for line in path.open(encoding='utf-8-sig', errors='replace'):
            try:
                x = json.loads(line)
            except json.JSONDecodeError:
                continue
            if x.get('type') != 'segment':
                continue
            if (anchor and x['epoch']==anchor['epoch'] and x['reasonCode']=='pause'
                    and anchor['reasonCode'] in ('song-content','resume') and anchor['rate']>0):
                elapsed = (x['qpc']-anchor['qpc'])/10000
                if elapsed>0:
                    prediction=anchor['anchorMs']+elapsed*anchor['rate']
                    samples['wall_prediction_to_pause_ms'].append(prediction-x['anchorMs'])
            anchor=x
    ranges=[max(v)-min(v) for v in offsets.values() if len(v)>1]
    return {'stages':dict(stages), 'resume_rates':dict(rates),
            'candidate_sources':dict(selections), 'native_A_units':dict(native_offsets),
            'session_offset_ranges_ms':summarize(ranges),
            **{k:summarize(v) for k,v in samples.items()}}


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('logs',type=Path)
    print(json.dumps(analyze(parser.parse_args().logs),indent=2))
