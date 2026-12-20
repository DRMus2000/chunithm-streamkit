#pragma once
#include <map>
#include "mascot_render.h"
#include "mascot_audio_probe.h"
#include "state.h"
#include "log.h"

namespace csk::mascot {
// Gameplay-only state for the animated mascot/BPM readout. Score and judgment
// counters remain sticky on the result screen, so they must not keep the
// song clock alive. Scenes 12..14 are the result flow.
inline bool GameplayActive(const Snapshot& s) {
    const bool resultScene=s.flow_ok && s.flow_index>=12 && s.flow_index<=14;
    return s.in_game && s.chart_active && !resultScene;
}

struct Live {
    Clock clock;
    AudioProbe audio;
    PlaybackClock player;
    std::string skinDir,skinName;
    std::shared_ptr<Skin> skin;
    int overrideBeats=0;
    std::map<uint64_t,Chart> charts;
    std::string ini;
    bool ready=false,connected=false,debug=false,enabled=true;
    DWORD nextCheck=0,report=0;
    int offset=0,beats=2,missDelay=120;
    void open(const std::string& bin) {
        const auto root=bin+"\\..\\..";
        const auto portable=root+"\\ChunithmStreamkit\\native-mascot\\";
        const auto legacy=root+"\\AvatarBackup\\Native-act05-v4\\";
        const auto dir=GetFileAttributesA((portable+"charts.bin").c_str())!=INVALID_FILE_ATTRIBUTES?portable:legacy;
        ini=dir+"live.ini";
        skinDir=dir+"skins\\";
        std::ifstream input(dir+"charts.bin",std::ios::binary);
        if(!input)return;
        uint32_t header[2];
        if(!input.read((char*)header,sizeof header)||header[0]!=0x344b5343||header[1]>50000)return;
        for(unsigned i=0;i<header[1];i++){
            uint32_t a[6];
            if(!input.read((char*)a,sizeof a)||a[1]>9||a[2]>a[3]||a[3]>3600000||!a[4]||a[4]>65536||a[5]>65536)return;
            auto& c=charts[uint64_t(a[0])*16+a[1]];
            c.first=int(a[2]);c.last=int(a[3]);c.segments.resize(a[4]);c.taps.resize(a[5]);
            static_assert(sizeof(Segment)==24);
            if(!input.read((char*)c.segments.data(),a[4]*24))return;
            if(a[5]&&!input.read((char*)c.taps.data(),a[5]*4))return;
            // Some gimmick charts jump above 100,000 BPM for a fraction of a beat.
            for(const auto& s:c.segments)if(!(s.bpm>0 && s.bpm<1e8 && s.ms>=0 && s.beat>=0 && s.beat<10000000)){
                charts.erase(uint64_t(a[0])*16+a[1]);break;
            }
        }
        ready=loadAtlas(bin+"\\..\\data\\surfboard\\texture\\CHU_UI_CSK_Live_act05.dds");
        L().Info("mascot: charts=%u atlas=%d",unsigned(charts.size()),ready);
        if (ready) L().Info("clock-probe: compatible=%d",int(audio.detect()));
    }
    void update(const Snapshot& s) {
        if(!ready)return;
        const auto now=GetTickCount64();
        // chart_active is the gameplay flag; score/judgment counters stay
        // sticky on the result screen. Also treat flow scenes 12..14 as
        // result so a late-sticky play flag cannot keep the song BPM alive.
        const bool playing=GameplayActive(s);
        if(!nextCheck || LONG(DWORD(now)-nextCheck)>=0){
            nextCheck=DWORD(now)+750;
            auto opt=[&](const char* key,int fallback){return int(GetPrivateProfileIntA("mascot",key,fallback,ini.c_str()));};
            enabled=opt("enabled",1)!=0;
            debug=opt("debug",0)!=0;
            offset=std::clamp(opt("offset_ms",0),-2000,2000);
            char name[64]{};
            GetPrivateProfileStringA("mascot","skin","amiya01",name,sizeof name,ini.c_str());
            const auto wanted=canonicalSkinName(name);
            if(skinName!=wanted){
                // Re-read on every change, not only on the first load. The old
                // branch passed an empty pointer after startup, which made the
                // launcher's "应用到游戏" write live.ini without ever showing
                // the newly selected skin until the game was restarted.
                auto candidate=readSkin(skinDir,wanted);
                if(candidate){
                    skin=std::move(candidate);skinName=wanted;
                    L().Info("mascot: skin=%s frames=%u beats=%u",wanted.c_str(),unsigned(skin->ends.size()),skin->beats);
                }
            }
            overrideBeats=std::clamp(opt("loop_beats",0),0,16);
            beats=overrideBeats?overrideBeats:(skin?int(skin->beats):2);
            missDelay=std::clamp(opt("miss_ms",120),0,500);
            if(enabled && !connected && now>5000 && connect()){
                connected=true;L().Info("mascot: Cg device connected");
            }
        }
        auto id=s.music_id?s.music_id:clock.song;
        auto diff=s.difficulty>=0?s.difficulty:clock.diff;
        auto it=charts.find(uint64_t(id)*16+unsigned(diff));
        const Chart* c=diff>=0 && it!=charts.end()?&it->second:nullptr;
        auto n=s.jc+s.ju+s.at+s.mi;
        const double sampleMs=nowMs();
        const bool hadResidual=clock.haveResidual;
        bool timed=clock.observe(sampleMs,playing,s.music_id,s.difficulty,n,s.jc,s.mi,c,missDelay,playing);
        if (!hadResidual && clock.haveResidual)
            L().Info("mascot: song=%u first residual=%.2f ms miss=%d (diagnostic only)",id,clock.firstResidual,int(s.mi==n));
        const double estimate=timed?sampleMs-clock.start:-1.;
        auto counter=audio.sample(sampleMs,enabled && playing,id,diff,n,estimate);
        bool native=c && playing && player.update(id,counter.serial,counter.value,sampleMs,estimate,c->last);
        if(!playing || !c)player={};
        if (s.chart_active && counter.valid() && counter.value==0 && n>0)timed=false;
        const double origin=(native?player.origin:clock.start)-offset;
        const double ms=sampleMs-origin;
        auto target=(skin && (native || timed))?phase(*c,ms,beats,int(skin->ends.size())):Phase{};
        publish(enabled && connected?target:Phase{},debug,native?(c):nullptr,origin,beats,skin,native);
        if(s.in_game && (!report || LONG(DWORD(now)-report)>=0)) {
            report=DWORD(now)+2000;
            L().Info("mascot: song=%u diff=%d clock=%s ms=%.1f bpm=%.3f frame=%d corrections=%u device=%d binds=%u swaps=%u errors=%u[create=%u lock=%u unlock=%u] stale=%u mismatch=%u noskin=%u fallback=%u uploads=%llu bytes=%llu cacheFrames=%u cacheSkins=%u cacheBuilt=%llu cacheBytes=%llu hits=%llu misses=%llu lockP95=%.0fus copyP95=%.0fus unlockP95=%.0fus uploadP95=%.0fus uploadMax=%.0fus",
                     id,diff,native?"ADX47":timed?(clock.fromEdge?"EST-PLAY":clock.missStart?"EST-MISS":"EST-JUDGE"):(c?"WAIT":"NO-CHART"),(native||timed)?ms:0.,target.bpm,target.frame+1,
                     clock.corrections,connected,bindings.load(),changes.load(),failures.load(),
                     createFails.load(),lockFails.load(),unlockFails.load(),
                     staleBinds.load(),descMismatch.load(),noSkins.load(),fallbacks.load(),
                     (unsigned long long)uploads.load(),(unsigned long long)uploadBytes.load(),
                     unsigned(device.residentBytes/Device::FrameBytes), unsigned(device.caches.size()),
                     (unsigned long long)device.built, (unsigned long long)device.residentBytes,
                     (unsigned long long)device.cacheHits, (unsigned long long)device.cacheMisses,
                     lockHist.pct(.95)/1000.,copyHist.pct(.95)/1000.,unlockHist.pct(.95)/1000.,
                     uploadHist.pct(.95)/1000.,double(uploadHist.maxNs())/1000.);
        }
    }
};
}
