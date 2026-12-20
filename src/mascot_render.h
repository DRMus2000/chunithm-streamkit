#pragma once
#include <d3d9.h>
#include <atomic>
#include <cstring>
#include <fstream>
#include <memory>
#include "mascot_clock.h"

namespace csk::mascot {
// Only the gameplay resource has the 512 x 4096 vertical act05 filmstrip.
// The game's own draw, UVs, fade, clipping and positioning remain authoritative.
constexpr int Side=512;
constexpr int Rows=8;
constexpr int Pixels=Side*Side;
inline std::vector<uint32_t> atlas;
struct Skin {
    std::vector<uint32_t> pixels, ends;
    unsigned beats=2;
    int natural(double time) const {
        auto point=uint32_t(std::fmod(time,ends.back()));
        return int(std::upper_bound(ends.begin(),ends.end(),point)-ends.begin());
    }
};
// Display/file names after the Priestess / amiya split. Keep the old names as
// aliases so a live.ini or launcher choice saved by an older build keeps
// resolving after an in-place upgrade.
inline std::string canonicalSkinName(const std::string& name){
    if(name=="act01")return "Priestess01";
    if(name=="act02")return "Priestess02";
    if(name=="act03")return "Priestess03";
    if(name=="act04")return "Priestess04";
    if(name=="act05")return "amiya01";
    if(name=="act06")return "amiya02";
    return name;
}
inline std::shared_ptr<Skin> readSkin(const std::string& dir,const std::string& name){
    const auto canonical=canonicalSkinName(name);
    if(canonical.empty() || canonical.size()>48 || canonical.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=std::string::npos)return {};
    std::ifstream file(dir+canonical+".csk",std::ios::binary|std::ios::ate);
    const auto size=file.tellg();file.seekg(0);
    uint32_t h[3]{};
    if(!file.read((char*)h,12) || h[0]!=0x354b5343 || !h[1] || h[1]>64 || !h[2] || h[2]>16 ||
       size!=std::streamoff(12+h[1]*(4+Pixels*4)))return {};
    auto skin=std::make_shared<Skin>();skin->beats=h[2];
    unsigned total=0;
    for(unsigned i=0;i<h[1];++i){
        uint32_t duration=0;
        if(!file.read((char*)&duration,4) || !duration || duration>60000)return {};
        total+=duration;skin->ends.push_back(total);
    }
    skin->pixels.resize(h[1]*Pixels);
    if(!file.read((char*)skin->pixels.data(),skin->pixels.size()*4))return {};
    return skin;
}
inline std::shared_ptr<Skin> selected;
inline unsigned generation=0;
inline std::atomic<unsigned> bindings{0}, failures{0}, changes{0};
inline std::atomic<uint32_t> display{0};
inline std::atomic<DWORD> validUntil{0};

// Split diagnostics. Before 0.4.4 `failures` mixed together every reason the
// SetTexture hook did not swap the texture, including the display simply being
// older than 350 ms (which happens on every bind while the worker is between
// polls). Only create/lock/unlock errors are real failures now.
inline std::atomic<unsigned> createFails{0}, lockFails{0}, unlockFails{0};
inline std::atomic<unsigned> staleBinds{0};     // diagnostic: display older than 350 ms
inline std::atomic<unsigned> descMismatch{0};   // diagnostic: other texture size/format
inline std::atomic<unsigned> noSkins{0};        // diagnostic: selected skin not loaded yet
inline std::atomic<unsigned> fallbacks{0};      // diagnostic: kept previous custom texture
inline std::atomic<uint64_t> uploads{0}, uploadBytes{0};

// Power-of-two bucket histogram (ns). pct(p) returns the bucket's upper bound,
// which is precise to within a factor of two and enough for jank hunting.
struct Histogram {
    static constexpr int Buckets=48;
    std::atomic<uint64_t> bucket[Buckets]{};
    std::atomic<uint64_t> count{0}, total{0}, max{0};
    void add(uint64_t ns) {
        unsigned b=0; uint64_t v=ns;
        while(v>1 && b<Buckets-1){v>>=1;++b;}
        bucket[b].fetch_add(1,std::memory_order_relaxed);
        count.fetch_add(1,std::memory_order_relaxed);
        total.fetch_add(ns,std::memory_order_relaxed);
        uint64_t m=max.load(std::memory_order_relaxed);
        while(ns>m && !max.compare_exchange_weak(m,ns,std::memory_order_relaxed)){}
    }
    double pct(double p) const {
        const uint64_t n=count.load(std::memory_order_relaxed);
        if(!n)return 0.;
        const uint64_t target=uint64_t(p*n+0.999);
        uint64_t acc=0;
        for(int i=0;i<Buckets;++i){
            acc+=bucket[i].load(std::memory_order_relaxed);
            if(acc>=target)return double(i+1>=Buckets?max.load(std::memory_order_relaxed):(uint64_t(2)<<i));
        }
        return double(max.load(std::memory_order_relaxed));
    }
    double mean() const {
        const auto n=count.load(std::memory_order_relaxed);
        return n?double(total.load(std::memory_order_relaxed))/double(n):0.;
    }
    uint64_t maxNs() const { return max.load(std::memory_order_relaxed); }
    void reset() {
        for(auto& b:bucket)b.store(0,std::memory_order_relaxed);
        count.store(0);total.store(0);max.store(0);
    }
};
inline Histogram lockHist, copyHist, unlockHist, uploadHist;

inline bool loadAtlas(const std::string& path) {
    std::ifstream file(path,std::ios::binary);
    uint32_t h[32]{};
    if (!file.read((char*)h,sizeof h) || h[0]!=0x20534444 || h[3]!=Side*Rows || h[4]!=Side ||
        h[22]!=32 || h[23]!=0xff0000 || h[26]!=0xff000000) return false;
    atlas.resize(Pixels*Rows);
    return bool(file.read((char*)atlas.data(),atlas.size()*4));
}

inline double nowMs() {
    static const double freq=[](){LARGE_INTEGER f{};QueryPerformanceFrequency(&f);return double(f.QuadPart);}();
    LARGE_INTEGER ticks{};
    QueryPerformanceCounter(&ticks);
    return 1000.*double(ticks.QuadPart)/freq;
}
inline uint64_t nowNs() {
    static const double freq=[](){LARGE_INTEGER f{};QueryPerformanceFrequency(&f);return double(f.QuadPart);}();
    LARGE_INTEGER ticks{};
    QueryPerformanceCounter(&ticks);
    return uint64_t(1e9*double(ticks.QuadPart)/freq);
}

inline uint32_t encode(const Phase& p,bool debug,bool audio=false) {
    uint32_t value=0;
    if (p.bpm>0 && p.bpm<9999) {
        value=64u|unsigned(p.frame&63);
        // Keep telemetry above the low nine bits: [0..5] frame, [6] marker,
        // [8] audio-clock flag, [9..] BPM x 10. The readout is value>>9.
        if (debug) value|=(unsigned(std::round(p.bpm*10))<<9)|(audio?256u:0u);
    }
    return value;
}

// Capture imminent frame boundaries without retaining worker-owned chart pointers.
// This keeps the 33 ms telemetry poll from becoming a 33 ms rendering delay.
struct Preview {double at; uint32_t value;};
inline SRWLOCK previewLock=SRWLOCK_INIT;
inline Preview upcoming[12];
inline int used=0;
inline void publish(const Phase& p,bool debug,const Chart* c=nullptr,double start=0,int beats=2,
                    const std::shared_ptr<Skin>& skin={},bool audio=false) {
    Preview next[12];int n=0;
    if(c && p.bpm>0 && p.bpm<10000 && skin){
        const int frames=int(skin->ends.size());
        if(frames<=0){n=0;}
        const double step=frames>0?double(beats)/frames:1.;
        const double first=std::floor(p.beat/step+1e-8)+1;
        for(int j=0;j<12 && frames>0;j++) {
            const double b=(first+j)*step;
            auto it=std::upper_bound(c->segments.begin(),c->segments.end(),b,
                [](double t,const Segment& s){return t<s.beat;});
            if(it!=c->segments.begin())--it;
            double ms=it->ms+(b-it->beat)*60000/it->bpm;
            auto q=phase(*c,ms,beats,frames);
            next[n++]={start+ms,encode(q,debug,audio)};
            if(ms+start>nowMs()+120)break;
        }
    }
    AcquireSRWLockExclusive(&previewLock);
    memcpy(upcoming,next,n*sizeof(Preview));used=n;
    // `generation` tracks skin selection; `changes` counts content swaps only.
    if(skin && selected!=skin){selected=skin;++generation;}
    display.store(p.bpm>0?encode(p,debug,audio):(skin?64u:0u));
    validUntil.store(GetTickCount()+350);
    ReleaseSRWLockExclusive(&previewLock);
}
inline uint32_t currentFrame(double now,std::shared_ptr<Skin>* skin=nullptr,unsigned* version=nullptr) {
    AcquireSRWLockShared(&previewLock);
    uint32_t value=display.load();
    if(skin)*skin=selected;
    if(version)*version=generation;
    if(selected && !used && value==64u)value|=selected->natural(now);
    for(int i=0;i<used && upcoming[i].at<=now;i++)value=upcoming[i].value;
    ReleaseSRWLockShared(&previewLock);
    return value;
}

// Small bitmap readout below the pose. The game draws one 512 x 512 cell, so
// reserve the bottom 60 rows for the readout and fit the pose, centred, into
// the remaining 448 x 448 area. Nothing of the readout is allowed to cover the
// head/body. This only runs when a labeled cache entry is built, never on a
// cache hit.
inline void label(uint32_t* tile, unsigned rate, int frame,int frames,bool audio) {
    static constexpr unsigned bits[]={0x7b6f,0x2492,0x73e7,0x73cf,0x5bc9,0x79cf,0x79ef,0x7249,0x7bef,0x7bcf,
                                      0x6bae,0x6ba4,0x5fed,0x0002,0x79e7,0x7492,0x79cf,0x2bed,0x5b6f,0x6b6e};
    static constexpr int Art=448, Inset=(Side-Art)/2, Top=452;
    thread_local std::vector<uint32_t> source;
    source.resize(Pixels);
    std::memcpy(source.data(),tile,size_t(Pixels)*sizeof(uint32_t));
    std::memset(tile,0,size_t(Pixels)*sizeof(uint32_t));
    // Downscale 512 -> 448 with bilinear filtering in premultiplied-alpha
    // space. Interpolating straight RGBA would create dark fringes at the
    // silhouette of the previously rendered frame.
    for(int y=0;y<Art;y++){
        float fy=(y+0.5f)*float(Side)/float(Art)-0.5f;
        if(fy<0)fy=0;
        int y0=int(fy),y1=y0+1<Side?y0+1:Side-1;float wy=fy-y0;
        for(int x=0;x<Art;x++){
            float fx=(x+0.5f)*float(Side)/float(Art)-0.5f;
            if(fx<0)fx=0;
            int x0=int(fx),x1=x0+1<Side?x0+1:Side-1;float wx=fx-x0;
            const float w00=(1-wx)*(1-wy),w10=wx*(1-wy),w01=(1-wx)*wy,w11=wx*wy;
            const uint32_t p00=source[y0*Side+x0],p10=source[y0*Side+x1],p01=source[y1*Side+x0],p11=source[y1*Side+x1];
            const float wA00=w00*float((p00>>24)&255),wA10=w10*float((p10>>24)&255),
                        wA01=w01*float((p01>>24)&255),wA11=w11*float((p11>>24)&255);
            const float a=wA00+wA10+wA01+wA11;
            if(a<=0.f)continue;
            auto channel=[&](unsigned shift){
                float c=wA00*float((p00>>shift)&255)+wA10*float((p10>>shift)&255)+
                        wA01*float((p01>>shift)&255)+wA11*float((p11>>shift)&255);
                int v=int(c/a+0.5f);return unsigned(v<0?0:v>255?255:v);
            };
            const unsigned b=channel(0),g=channel(8),r=channel(16);
            int av=int(a+0.5f);if(av>255)av=255;
            tile[y*Side+Inset+x]=b|(g<<8)|(r<<16)|(unsigned(av)<<24);
        }
    }
    char buf[32];
    snprintf(buf,sizeof buf,"%s %u.%u BPM",audio?"AUD":"EST",rate/10,rate%10);
    const int x0=256-int(strlen(buf))*14;
    for(int y=Top;y<Top+60;y++) std::fill(tile+y*Side+x0-8,tile+y*Side+512-x0+8,0xdb101b26u);
    for(int j=0;buf[j];j++) {
        char c=buf[j]; if(c==' ')continue;
        int index=c=='B'?10:c=='P'?11:c=='M'?12:c=='.'?13:c=='E'?14:c=='T'?15:c=='S'?16:c=='A'?17:c=='U'?18:c=='D'?19:c-'0';
        for(int y=0;y<35;y++) for(int x=0;x<21;x++)
            if(bits[index]&(1u<<(14-(y/7)*3-x/7)))tile[(Top+3+y)*Side+x0+28*j+x]=0xffffffffu;
    }
    for(int i=0;i<8;i++)for(int y=0;y<9;y++) {
        auto begin=tile+Side*(Top+44+y)+119+i*35;
        std::fill(begin,begin+29,i==frame*8/frames?0xffffd741u:0xff667384u);
    }
}

using Bind=HRESULT (STDMETHODCALLTYPE *)(IDirect3DDevice9*,DWORD,IDirect3DBaseTexture9*);
using Reset=HRESULT (STDMETHODCALLTYPE *)(IDirect3DDevice9*,D3DPRESENT_PARAMETERS*);
using ResetEx=HRESULT (STDMETHODCALLTYPE *)(IDirect3DDevice9Ex*,D3DPRESENT_PARAMETERS*,D3DDISPLAYMODEEX*);
struct Device {
    static constexpr int MaxFrames=64;
    static constexpr uint64_t FrameBytes=uint64_t(Pixels)*Rows*4;
    void** original=nullptr;
    // D3D9's implementation also dispatches private methods past the public Ex
    // interface during Present. Preserve that tail and the RTTI prefix.
    void* table[513]{};
    void** methods=table+1;
    Bind bind=nullptr;
    Reset reset=nullptr;
    ResetEx resetEx=nullptr;
    // Legacy path: one shared 512x4096 texture rewritten on every change. It is
    // now only a fallback when a cached texture cannot be created.
    IDirect3DTexture9* sprite=nullptr;
    // Production path: one immutable texture per animation frame. All eight UV
    // slots show that frame's pose. A frame texture is filled once when first
    // needed and then simply bound by pointer, so the steady state has no
    // lock, copy or upload at all. Textures are cached per skin (a song keeps
    // one skin for minutes) and the pool is bounded by MaxCacheBytes with LRU
    // eviction across skins, so switching skins back and forth stays warm.
    static constexpr uint64_t MaxCacheBytes=uint64_t(48)*FrameBytes;
    struct CacheEntry {
        std::shared_ptr<Skin> skin;   // keeps the cache key alive (no address reuse)
        IDirect3DTexture9* frames[MaxFrames]{};
        uint32_t mask=0;
        unsigned slots=0;
        uint64_t used=0;
    };
    std::vector<CacheEntry> caches;
    // Readout path: when debug is on, value>>9 carries BPM x 10 and bit 8 the
    // audio-clock flag. Those values change frequently, so each distinct
    // (skin, framed value) gets its own immutable labeled texture in a bounded
    // LRU pool. Replaying an already-seen frame is then just a pointer lookup,
    // just like the production per-frame cache.
    struct LabelEntry {
        std::shared_ptr<Skin> skin;
        uint32_t value=0;
        IDirect3DTexture9* tex=nullptr;
        uint64_t used=0;
    };
    std::vector<LabelEntry> labels;
    uint64_t useClock=0;
    IDirect3DTexture9* held=nullptr;   // last texture handed to the game (borrowed)
    uint32_t scratch[Pixels];
    uint32_t last=0,skinVersion=0;
    uint64_t built=0,released=0,cacheHits=0,cacheMisses=0,residentBytes=0,peakBytes=0;
    DWORD retry=0;
    bool extended=false;
    const CacheEntry* findEntry(const Skin* skin) const {
        for(const auto& e:caches)if(e.skin.get()==skin)return &e;
        return nullptr;
    }
    // Texture currently cached for a frame, or null. Used by tests and diagnostics.
    IDirect3DTexture9* frameTexture(const Skin* skin,int frame) const {
        const auto* e=findEntry(skin);
        return e && frame>=0 && unsigned(frame)<e->slots ? e->frames[frame] : nullptr;
    }
    uint32_t cachedMask(const Skin* skin) const {
        const auto* e=findEntry(skin);
        return e?e->mask:0u;
    }
    static bool holds(const CacheEntry& e,const IDirect3DTexture9* t){
        for(unsigned i=0;i<e.slots;i++)if(e.frames[i]==t)return true;
        return false;
    }
    void evictEntry(size_t victim){
        CacheEntry& e=caches[victim];
        for(unsigned i=0;i<e.slots;i++){
            IDirect3DTexture9* t=e.frames[i];
            if(!t)continue;
            if(held==t)held=nullptr;
            t->Release();++released;residentBytes-=FrameBytes;
        }
        caches.erase(caches.begin()+std::ptrdiff_t(victim));
    }
    void releaseCache(){
        for(size_t i=0;i<caches.size();)evictEntry(i);
        caches.clear();
        if(held && held!=sprite)held=nullptr;
    }
    void evictLabel(size_t victim){
        LabelEntry& e=labels[victim];
        if(held==e.tex)held=nullptr;
        e.tex->Release();++released;residentBytes-=FrameBytes;
        labels.erase(labels.begin()+std::ptrdiff_t(victim));
    }
    void releaseLabels(){
        for(auto& e:labels){
            if(held==e.tex)held=nullptr;
            e.tex->Release();++released;residentBytes-=FrameBytes;
        }
        labels.clear();
        if(held && held!=sprite)held=nullptr;
    }
    void clear(){if(sprite)sprite->Release();sprite=nullptr;held=nullptr;releaseCache();releaseLabels();last=0;skinVersion=0;retry=0;useClock=0;}
    template<class Fn> HRESULT resetOnOriginal(IDirect3DDevice9* d,Fn fn){
        // The runtime uses private device methods during reset. Hand it its own
        // dispatch for the entire operation, including resource destruction.
        auto slot=reinterpret_cast<void* volatile*>(d);
        auto was=InterlockedCompareExchangePointer(slot,original,methods);
        clear();
        HRESULT result=fn();
        if(was==methods)InterlockedCompareExchangePointer(slot,methods,original);
        return result;
    }
    bool upload(IDirect3DDevice9* dev,uint32_t value,const std::shared_ptr<Skin>& skin,unsigned version) {
        if (!skin || skin->pixels.empty() || version==0) return false;
        if (sprite && value==last && version==skinVersion) return true;
        const auto& pixels=skin->pixels;
        int frame=value&63, frames=int(pixels.size()/Pixels);
        if(frame>=frames)return false;
        const DWORD tick=GetTickCount();
        if(retry && LONG(tick-retry)<0)return sprite!=nullptr;
        // D3D9Ex does not implement D3DPOOL_MANAGED, so a managed texture makes
        // every CreateTexture on an Ex device fail. DYNAMIC+DEFAULT works on
        // both runtimes; Default-pool resources are released on device loss and
        // our Reset hooks clear `sprite` before forwarding the reset.
        if (!sprite && FAILED(dev->CreateTexture(Side,Side*Rows,1,D3DUSAGE_DYNAMIC,D3DFMT_A8R8G8B8,D3DPOOL_DEFAULT,&sprite,nullptr))){
            ++createFails;++failures;retry=tick+2000;return false;
        }
        const uint64_t t0=nowNs();
        D3DLOCKED_RECT dst{};
        if (FAILED(sprite->LockRect(0,&dst,nullptr,D3DLOCK_DISCARD))){
            ++lockFails;++failures;retry=tick+500;return false;
        }
        const uint64_t t1=nowNs();
        const auto* src=pixels.data()+frame*Pixels;
        auto* out=static_cast<unsigned char*>(dst.pBits);
        if(retry){++changes;retry=0;}
        if(value>>9){
            memcpy(scratch,src,sizeof scratch);
            label(scratch,value>>9,frame,frames,(value&256)!=0);
            src=scratch;
        }
        // All eight UV slots show the requested pose, irrespective of scene time.
        for(int n=0;n<Rows;n++) {
            auto* row=out+n*Side*dst.Pitch;
            if(dst.Pitch==Side*4)memcpy(row,src,Pixels*4);
            else for(int y=0;y<Side;y++)memcpy(row+y*dst.Pitch,src+y*Side,Side*4);
        }
        const uint64_t t2=nowNs();
        if(FAILED(sprite->UnlockRect(0))){
            ++unlockFails;++failures;
            // An unlock failure leaves the texture in an unknown state: drop it
            // and let a later bind recreate it after the backoff.
            sprite->Release();sprite=nullptr;last=0;skinVersion=0;retry=tick+500;return false;
        }
        const uint64_t t3=nowNs();
        lockHist.add(t1-t0);copyHist.add(t2-t1);unlockHist.add(t3-t2);uploadHist.add(t3-t0);
        ++uploads;uploadBytes+=uint64_t(Pixels*Rows*4);
        held=sprite;last=value;skinVersion=version;++changes;return true;
    }
    IDirect3DTexture9* buildFrame(IDirect3DDevice9* dev,const uint32_t* src){
        IDirect3DTexture9* t=nullptr;
        if(FAILED(dev->CreateTexture(Side,Side*Rows,1,D3DUSAGE_DYNAMIC,D3DFMT_A8R8G8B8,D3DPOOL_DEFAULT,&t,nullptr))){
            ++createFails;++failures;retry=GetTickCount()+2000;return nullptr;
        }
        const uint64_t t0=nowNs();
        D3DLOCKED_RECT dst{};
        if(FAILED(t->LockRect(0,&dst,nullptr,D3DLOCK_DISCARD))){
            t->Release();++lockFails;++failures;retry=GetTickCount()+500;return nullptr;
        }
        const uint64_t t1=nowNs();
        auto* out=static_cast<unsigned char*>(dst.pBits);
        // All eight UV slots show the requested pose, irrespective of scene time.
        for(int n=0;n<Rows;n++){
            auto* row=out+n*Side*dst.Pitch;
            if(dst.Pitch==Side*4)memcpy(row,src,Pixels*4);
            else for(int y=0;y<Side;y++)memcpy(row+y*dst.Pitch,src+y*Side,Side*4);
        }
        const uint64_t t2=nowNs();
        if(FAILED(t->UnlockRect(0))){
            t->Release();++unlockFails;++failures;retry=GetTickCount()+500;return nullptr;
        }
        const uint64_t t3=nowNs();
        lockHist.add(t1-t0);copyHist.add(t2-t1);unlockHist.add(t3-t2);uploadHist.add(t3-t0);
        ++built;residentBytes+=FrameBytes;if(residentBytes>peakBytes)peakBytes=residentBytes;
        ++uploads;uploadBytes+=FrameBytes;
        return t;
    }
    // Returns the texture the game should sample for this bind (may be the
    // held one when nothing new can be produced).
    IDirect3DTexture9* present(IDirect3DDevice9* dev,uint32_t value,const std::shared_ptr<Skin>& skin,unsigned version){
        if(!skin || skin->pixels.empty() || version==0)return nullptr;
        const int count=int(skin->pixels.size()/Pixels);
        const int frame=int(value&63);
        if(frame>=count)return held;
        // Debug readout: cache the labeled frame. The normal frame pool and the
        // labeled pool are mutually exclusive, so residentBytes always stays
        // within MaxCacheBytes (384 MiB) without mixing eviction rules.
        if(value>>9){
            if(!caches.empty())releaseCache();
            IDirect3DTexture9* previous=held;
            int hit=-1;
            for(size_t i=0;i<labels.size();i++)
                if(labels[i].skin.get()==skin.get() && labels[i].value==value){hit=int(i);break;}
            IDirect3DTexture9* t=nullptr;
            if(hit>=0){
                labels[size_t(hit)].used=++useClock;
                t=labels[size_t(hit)].tex;
                ++cacheHits;
            } else {
                ++cacheMisses;
                while(residentBytes+FrameBytes>MaxCacheBytes){
                    int victim=-1;uint64_t oldest=~uint64_t(0);
                    for(size_t i=0;i<labels.size();i++){
                        if(labels[i].tex==held)continue;
                        if(labels[i].used<oldest){oldest=labels[i].used;victim=int(i);}
                    }
                    if(victim<0)break;
                    evictLabel(size_t(victim));
                }
                const int count=int(skin->pixels.size()/Pixels);
                memcpy(scratch,skin->pixels.data()+size_t(frame)*Pixels,sizeof scratch);
                label(scratch,value>>9,frame,count,(value&256)!=0);
                t=buildFrame(dev,scratch);
                if(!t){
                    // The legacy texture paints the same label, so it remains a
                    // correct fallback if the cached texture cannot be made.
                    if(upload(dev,value,skin,version))return held=sprite;
                    return held?held:previous;
                }
                labels.push_back({skin,value,t,++useClock});
            }
            if(t!=held || value!=last || version!=skinVersion)++changes;
            held=t;last=value;skinVersion=version;
            return t;
        }
        if(!labels.empty())releaseLabels();
        int cur=-1;
        for(size_t i=0;i<caches.size();i++)if(caches[i].skin.get()==skin.get()){cur=int(i);break;}
        if(cur<0){
            CacheEntry e;e.skin=skin;e.slots=unsigned(std::min(count,MaxFrames));
            caches.push_back(std::move(e));cur=int(caches.size())-1;
        }
        caches[size_t(cur)].used=++useClock;
        IDirect3DTexture9* previous=held;
        IDirect3DTexture9* t=unsigned(frame)<caches[size_t(cur)].slots?caches[size_t(cur)].frames[frame]:nullptr;
        if(t)++cacheHits;
        else {
            ++cacheMisses;
            // Make room first: evict the least recently used other skin. The
            // active skin is never evicted (48 frames > largest 27-frame skin).
            while(residentBytes+FrameBytes>MaxCacheBytes){
                int victim=-1;uint64_t oldest=~uint64_t(0);
                for(size_t i=0;i<caches.size();i++){
                    if(int(i)==cur || holds(caches[i],held))continue;
                    if(caches[i].used<oldest){oldest=caches[i].used;victim=int(i);}
                }
                if(victim<0)break;
                evictEntry(size_t(victim));
                if(victim<cur)--cur;
            }
            t=buildFrame(dev,skin->pixels.data()+size_t(frame)*Pixels);
            if(!t){
                if(upload(dev,value,skin,version))return held=sprite;
                return held?held:previous;
            }
            caches[size_t(cur)].frames[frame]=t;
            caches[size_t(cur)].mask|=1u<<frame;
        }
        if(t!=held || value!=last || version!=skinVersion)++changes;
        held=t;last=value;skinVersion=version;
        return t;
    }
};
inline Device device;
inline HRESULT STDMETHODCALLTYPE setTexture(IDirect3DDevice9* d,DWORD stage,IDirect3DBaseTexture9* tex) {
    const auto value=display.load();
    if(value && tex && stage<8 && tex->GetType()==D3DRTYPE_TEXTURE && tex!=device.sprite && tex!=device.held){
        // Even after the worker has been busy, keep our own texture; never
        // let the game's original placeholder pass through to the presenter.
        if(LONG(validUntil.load()-GetTickCount())<0) ++staleBinds;
        D3DSURFACE_DESC info{};
        const bool target=SUCCEEDED(static_cast<IDirect3DTexture9*>(tex)->GetLevelDesc(0,&info)) &&
            info.Width==Side && info.Height==Side*Rows && info.Format==D3DFMT_A8R8G8B8;
        if(target) {
            ++bindings;
            std::shared_ptr<Skin> skin;unsigned version=0;
            const auto live=currentFrame(nowMs(),&skin,&version);
            if(!skin || skin->pixels.empty()){++noSkins;} // empty renderer: leave original untouched
            else if(live) {
                if(auto* got=device.present(d,live,skin,version))tex=got;
                else if(device.held){++fallbacks;tex=device.held;}
            }
            else if(device.held){++fallbacks;tex=device.held;}
        } else ++descMismatch;
    }
    return device.bind(d,stage,tex);
}
inline HRESULT STDMETHODCALLTYPE resetDevice(IDirect3DDevice9* d,D3DPRESENT_PARAMETERS* p){
    return device.resetOnOriginal(d,[&]{return device.reset(d,p);});
}
inline HRESULT STDMETHODCALLTYPE resetDeviceEx(IDirect3DDevice9Ex* d,D3DPRESENT_PARAMETERS* p,D3DDISPLAYMODEEX* mode){
    return device.resetOnOriginal(d,[&]{return device.resetEx(d,p,mode);});
}

// Local COM dispatch for the single Cg device. Only installed with the V4 asset.
inline bool connectDevice(IDirect3DDevice9* d) {
    if(!d)return false;
    IDirect3DDevice9Ex* ex=nullptr;
    constexpr GUID iid={0xb18b10ce,0x2649,0x405a,{0x87,0x0f,0x95,0xf7,0x77,0xd4,0x31,0x3a}};
    d->QueryInterface(iid,reinterpret_cast<void**>(&ex));
    const bool extended=ex==d;
    if(ex)ex->Release();
    device.extended=extended;
    auto original=*reinterpret_cast<void***>(d);
    device.original=original;
    MEMORY_BASIC_INFORMATION region{};
    if(!VirtualQuery(original,&region,sizeof(region)))return false;
    const auto first=reinterpret_cast<uintptr_t>(region.BaseAddress);
    const auto addr=reinterpret_cast<uintptr_t>(original);
    const auto count=std::min<size_t>(512,(first+region.RegionSize-addr)/sizeof(void*));
    if(count<134 || addr<first+sizeof(void*))return false;
    memcpy(device.table,original-1,(count+1)*sizeof(void*));
    device.bind=reinterpret_cast<Bind>(original[65]);
    device.reset=reinterpret_cast<Reset>(original[16]);
    device.methods[65]=reinterpret_cast<void*>(&setTexture);
    device.methods[16]=reinterpret_cast<void*>(&resetDevice);
    if(extended){
        device.resetEx=reinterpret_cast<ResetEx>(original[132]);
        device.methods[132]=reinterpret_cast<void*>(&resetDeviceEx);
    }
    return InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(d),device.methods,original)==original;
}
inline bool connect() {
    HMODULE cg=GetModuleHandleW(L"cgD3D9.dll");
    if(!cg)return false;
    auto get=reinterpret_cast<IDirect3DDevice9* (__cdecl*)()>(GetProcAddress(cg,"cgD3D9GetDevice"));
    return get && connectDevice(get());
}
}
