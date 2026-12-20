#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace csk::mascot {
struct Segment { double ms, beat, bpm; };
struct Chart {
    int first = 0, last = 0;
    std::vector<Segment> segments;
    std::vector<int> taps;
};
struct Phase { double bpm=0, beat=0; int frame=0; };
inline Phase phase(const Chart& c, double ms, int beats, int frames=8) {
    if (c.segments.empty() || beats<1 || frames<1) return {};
    ms=std::max(0.,ms);
    auto it=std::upper_bound(c.segments.begin(),c.segments.end(),ms,
        [](double t,const Segment& s){return t<s.ms;});
    if (it!=c.segments.begin()) --it;
    const double beat=it->beat+(ms-it->ms)*it->bpm/60000.;
    return {it->bpm,beat,int(std::floor(beat*frames/beats+1e-8))%frames};
}

// Player elapsed time is quantized. Extrapolate only between recent, advancing
// samples. Reject stale voices from the previous chart and a zeroed counter.
struct PlaybackClock {
    uint32_t voice=0,song=0;
    int last=-1;
    double changed=0,origin=0;
    bool locked=false;
    bool update(uint32_t id,uint32_t serial,int ms,double now,double estimate,int end) {
        if (!id || ms<=0 || ms>end+3000 || !std::isfinite(now)) { *this={};return false; }
        if (song!=id || voice!=serial || ms<last || now-changed>300) *this={};
        if (ms==last) return locked;
        const double candidate=now-ms;
        const bool continuous=last>=0 && std::abs((ms-last)-(now-changed))<45;
        if (!continuous) locked=false;
        if (!locked && continuous && (estimate<0 || std::abs(ms-estimate)<600)) {
            locked=true;origin=candidate;
        } else if (locked) {
            origin=std::abs(candidate-origin)>25?candidate:origin+.25*(candidate-origin);
        }
        song=id;voice=serial;last=ms;changed=now;
        return locked;
    }
};

// Prefer a measured rising edge of play_state. Never infer the origin from a
// high flag on late attachment. The fallback remains available on older profiles.
struct Clock {
    uint32_t song=0;
    int diff=-1;
    uint64_t count=0,critical=0;
    double start=0, sampled=0, previous=0;
    bool active=false, anchored=false, sawZero=false, missStart=false;
    unsigned corrections=0;
    bool previousFlag=false, seenIdle=false, fromEdge=false;
    double edgeSample=0, firstResidual=0;
    bool haveResidual=false;
    bool observe(double now, bool play, uint32_t id, int difficulty, uint64_t total,
                 uint64_t jc, uint64_t misses, const Chart* chart, int missDelay, bool flag=false) {
        const bool rise=flag && !previousFlag && seenIdle && now-edgeSample<=250;
        const double edge=now-std::clamp((now-edgeSample)*.5,0.,55.);
        if (!play || (fromEdge && !flag)) {
            *this={}; sawZero=true; seenIdle=true; edgeSample=now; return false;
        }
        bool changed=active && ((id && song && id!=song) || (difficulty>=0 && diff>=0 && difficulty!=diff) || total<count);
        if (changed || rise) { *this={}; sawZero=(total==0); }
        previousFlag=flag; seenIdle=!flag; edgeSample=now;
        if (rise && !total) { start=edge; anchored=true; fromEdge=true; }
        if (id) song=id;
        if (difficulty>=0) diff=difficulty;
        active=true;
        if (!total) sawZero=true;
        if (fromEdge && !haveResidual && total>0 && chart) {
            firstResidual=(previous+now)*.5-start-chart->first-(misses==total?missDelay:0);
            haveResidual=true;
        }
        if (total>count && !anchored && sawZero) {
            missStart=misses==total;
            sampled=now-std::clamp((now-previous)*.5,0.,25.)-(missStart?missDelay:0);
            if (!previous) sampled=now-(missStart?missDelay:0);
        }
        if (sampled && !anchored && chart) {
            start=sampled-chart->first;
            anchored=true;
        } else if (!fromEdge && anchored && chart && total==count+1 && jc==critical+1 && previous && now-previous<50) {
            const double t=(previous+now)*.5-start;
            auto a=std::lower_bound(chart->taps.begin(),chart->taps.end(),t-45);
            if (a!=chart->taps.end() && std::abs(*a-t)<45 &&
                (a+1==chart->taps.end() || *(a+1)>t+45)) {
                start+=std::clamp((t-*a)*.12,-2.,2.);
                ++corrections;
            }
        }
        count=total; critical=jc; previous=now;
        return anchored && chart && now-start<=chart->last+3000;
    }
};
}
