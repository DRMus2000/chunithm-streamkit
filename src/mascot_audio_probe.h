#pragma once
#include <windows.h>
#include <cstdint>
#include <cstring>
#include "memory.h"
#include "log.h"

namespace csk::mascot {
// SDHD MATE only. Observe two candidate music slots; never call the audio
// engine or retain a raw player pointer between samples. Counters are NOT
// assumed to be presentation timestamps until validated on actual songs.
struct AudioCounter {
    int value = -1;
    uint32_t serial = 0;
    int raw = -1;
    bool reanchored = false;
    bool valid() const { return value >= 0; }
};

struct AudioProbe {
    uintptr_t base = 0;
    bool playing = false;
    uint32_t song = 0;
    double since = 0, next = 0;
    uint64_t lastCount = 0;
    AudioCounter prev[2]{};
    uint32_t rawVoice=0,epoch=0;
    int rawLast=-1,logicalLast=-1;
    double bias=0,lastRead=0;
    double rawChangedAt=0;
    bool bridged=false;
    AudioCounter normalize(AudioCounter raw,double now,double estimate,bool first=false){
        bool reanchor=false;
        if(!raw.valid()){
            if(logicalLast>=0 && now-lastRead<=250){
                const double anchor=std::min(3600000.,double(logicalLast)+now-lastRead);
                if(anchor>logicalLast+2){++epoch;reanchor=true;}
                bias=0.;rawLast=-1;lastRead=now;
                logicalLast=std::max(logicalLast,int(std::min(3600000.,anchor)));
                return {logicalLast,epoch,-1,reanchor};
            }
            return {};
        }
        if(raw.raw==rawLast && rawLast>=0 && raw.serial==rawVoice && now-rawChangedAt>120) {
            const double elapsed=std::max(0.,now-lastRead);
            logicalLast=std::max(logicalLast,int(std::min(3600000.,double(logicalLast)+elapsed)));
            lastRead=now;
            if(!bridged){++epoch;bridged=true;reanchor=true;}
            return {logicalLast,epoch,raw.raw,reanchor};
        }
        const bool reset=first || raw.serial!=rawVoice || (rawLast>=0 && raw.raw<rawLast);
        if(reset){
            // Preserve the accumulated time when the voice is replaced or
            // zeroed. An erroneous estimate must not overwrite that history.
            const double elapsed=lastRead>0?std::max(0.,std::min(110.,now-lastRead)):0.;
            const double continuous=!first && logicalLast>=0?logicalLast+elapsed:raw.raw;
            bias=std::max(0.,continuous-raw.raw);
            ++epoch;rawVoice=raw.serial;reanchor=true;
        }
        if(raw.raw!=rawLast){
            // Drop an occasional stuck sample, but do not let it freeze or
            // move the clock backward. Only a fresh song/voice is a reset.
            if(bridged){
                const double elapsed=std::max(0.,double(raw.raw-rawLast));
                logicalLast=int(std::min(3600000.,logicalLast+elapsed));
                bias=logicalLast-raw.raw;
            }
        }
        logicalLast=std::max(logicalLast,int(std::min(3600000.,raw.raw+bias)));
        rawChangedAt=now;rawLast=raw.raw;lastRead=now;
        return {logicalLast,epoch,raw.raw,reanchor};
    }

    bool detect() {
        const auto module = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        IMAGE_DOS_HEADER dos{};
        IMAGE_NT_HEADERS32 nt{};
        if (sizeof(uintptr_t)!=4 || !SafeReadT(module,dos) || dos.e_magic!=IMAGE_DOS_SIGNATURE ||
            !SafeReadT(module+dos.e_lfanew,nt) || nt.Signature!=IMAGE_NT_SIGNATURE ||
            nt.FileHeader.TimeDateStamp!=0x6a0a7162 || nt.OptionalHeader.SizeOfImage!=0x1e9e000) return false;
        const unsigned char expect[]={0x80,0xb8,0xa6,0,0,0,0,0x74,0xf0,0x8b,0x80,0xb8,0,0,0,0x99};
        unsigned char actual[sizeof expect]{};
        if (!SafeRead(module+0xf2f23f,actual,sizeof actual) || memcmp(actual,expect,sizeof expect)) return false;
        base=module;
        return true;
    }
    static AudioCounter slot(uintptr_t head,uint32_t key) {
        if (!head) return {};
        uintptr_t node=ReadPtr(head+4);
        for (unsigned depth=0;node && node!=head && depth<24;depth++) {
            uint32_t id=0;
            if (!SafeReadT(node+0x10,id)) return {};
            if (id!=key) {node=ReadPtr(node+(id<key?8:0));continue;}
            const uintptr_t player=ReadPtr(node+0x24);
            if (!player) return {};
            uint8_t enabled=0;
            struct Pair {int elapsed;uint32_t voice;};
            Pair pair{};
            if (!SafeReadT(player+0xa6,enabled) || enabled!=1 || !SafeReadT(player+0xb8,pair) ||
                pair.elapsed<0 || pair.elapsed>3600000 || pair.voice==UINT32_MAX ||
                player!=ReadPtr(node+0x24)) return {};
            return {pair.elapsed,pair.voice,pair.elapsed,false};
        }
        return {};
    }
    AudioCounter sample(double now,bool active,uint32_t id,int diff,uint64_t count,double estimated) {
        if (!base) return {};
        if (!active) {playing=false;rawLast=logicalLast=-1;lastRead=0;return {};}
        const bool first=!playing || song!=id || count<lastCount;
        const bool firstJudge=!lastCount && count;
        if (first) {playing=true;song=id;since=now;next=now;prev[0]={};prev[1]={};rawLast=logicalLast=-1;lastRead=0;bias=0;}
        lastCount=count;
        const auto manager=ReadPtr(base+0x18b7378);
        const auto driver=manager?ReadPtr(manager+4):0;
        const bool matched=driver && ReadPtr(driver)==base+0x15a5d78;
        const auto head=matched?ReadPtr(driver+0x1e4):0;
        AudioCounter a=slot(head,47);
        const bool throttled=!firstJudge && now<next;
        if(!throttled)next=now+100;
        AudioCounter b=slot(head,48);
        const bool changedA=a.valid() && (!prev[0].valid() || a.serial!=prev[0].serial);
        const bool changedB=b.valid() && (!prev[1].valid() || b.serial!=prev[1].serial);
        AudioCounter logical=normalize(a,now,estimated,first);
        if(!throttled)L().Info("clock-probe: song=%u diff=%d elapsed=%.3f est=%.3f count=%llu driver=%d raw=%d voice=%u epoch=%u logical=%d bias=%.1f reanchor=%d b=%d",
            id,diff,now-since,estimated,(unsigned long long)count,int(matched),a.raw,a.serial,logical.serial,logical.value,bias,int(logical.reanchored),b.value);
        prev[0]=a;prev[1]=b;
        return logical;
    }
};
}
