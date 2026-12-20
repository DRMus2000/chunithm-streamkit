// Offline D3D9 benchmark for the native mascot renderer.
//
// It runs the real SetTexture hook (mascot_render.h) against a real D3D9 or
// D3D9Ex device in a hidden window: a producer thread publishes frames the way
// the plugin's worker does (publish() at publishHz), and a render thread binds
// the 512x4096 atlas several times per frame like the game's UI does, draws and
// presents at the requested frame rate. It reports the split counters plus
// per-frame CPU time and LockRect/copy/Unlock/upload histograms.
//
// Usage: mascot_bench.exe <binDir> [--seconds=N] [--hz=120] [--publish-hz=30]
//          [--binds=4] [--ex] [--reset-every=SEC] [--static] [--out=FILE]
#include <windows.h>
#include <mmsystem.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <vector>
#include <string>
#include <algorithm>
#include <atomic>
#include <thread>
#include "mascot_live.h"

using namespace csk::mascot;

struct Stats {
    std::vector<double> work, hook, interval;
};

static double percentile(std::vector<double> v,double p) {
    if(v.empty())return 0.;
    std::sort(v.begin(),v.end());
    const size_t i=std::min(v.size()-1,size_t(p*(double(v.size())-1)+0.5));
    return v[i];
}

struct Options {
    std::string bin;
    int seconds=180;
    int hz=120;
    int publishHz=30;
    int binds=4;
    int resetEvery=0;      // seconds; 0 = never
    int skinHoldMs=2000;   // how long one skin stays on screen inside a song
    int songMs=12000;      // then a short gap (display cleared) like a cut
    bool ex=false;
    bool staticMode=false;
    bool debug=false;       // exercise the BPM/audio readout path
    std::string fixedSkin; // pin one skin (no rotation) to measure steady state
    std::string out;
};

static Options parse(int argc,char** argv) {
    Options o;
    for(int i=1;i<argc;++i){
        const char* a=argv[i];
        if(a[0]!='-'){o.bin=a;continue;}
        auto val=[&](const char* name)->const char*{
            const size_t n=strlen(name);
            if(strncmp(a,name,n)==0 && a[n]=='=')return a+n+1;
            return nullptr;
        };
        if(auto v=val("--seconds"))o.seconds=atoi(v);
        else if(auto v=val("--hz"))o.hz=atoi(v);
        else if(auto v=val("--publish-hz"))o.publishHz=atoi(v);
        else if(auto v=val("--binds"))o.binds=atoi(v);
        else if(auto v=val("--reset-every"))o.resetEvery=atoi(v);
        else if(auto v=val("--skin-hold"))o.skinHoldMs=atoi(v);
        else if(auto v=val("--song-ms"))o.songMs=atoi(v);
        else if(auto v=val("--out"))o.out=v;
        else if(strcmp(a,"--ex")==0)o.ex=true;
        else if(strcmp(a,"--static")==0)o.staticMode=true;
        else if(strcmp(a,"--debug")==0)o.debug=true;
        else if(auto s=val("--skin"))o.fixedSkin=s;
        else {fprintf(stderr,"unknown option %s\n",a);exit(2);}
    }
    if(o.bin.empty()){fprintf(stderr,"usage: mascot_bench <binDir> [options]\n");exit(2);}
    if(o.hz<1||o.hz>1000||o.publishHz<0||o.publishHz>1000||o.binds<1||o.binds>64||o.seconds<1){fprintf(stderr,"bad numbers\n");exit(2);}
    return o;
}

int main(int argc,char** argv) {
    setvbuf(stdout,nullptr,_IONBF,0);
    const Options opt=parse(argc,argv);
    Live live;
    live.open(opt.bin);
    if(!live.ready){fprintf(stderr,"atlas not ready under %s\n",opt.bin.c_str());return 1;}

    struct NamedSkin { const char* name; std::shared_ptr<Skin> skin; };
    std::vector<NamedSkin> skins;
    for(auto n:{"Priestess01","Priestess02","Priestess03","Priestess04","amiya01","amiya02","alice","amiya","kirby"}){
        auto s=readSkin(live.skinDir,n);
        if(!s){fprintf(stderr,"missing skin %s\n",n);return 1;}
        skins.push_back({n,s});
    }
    if(!opt.fixedSkin.empty()){
        std::vector<NamedSkin> keep;
        for(auto& s:skins)if(opt.fixedSkin==s.name)keep.push_back(s);
        if(keep.empty()){fprintf(stderr,"unknown skin %s\n",opt.fixedSkin.c_str());return 1;}
        skins.swap(keep);
    }
    const Chart* songs[2]={&live.charts.at(2966*16+3),&live.charts.at(38*16+3)};

    IDirect3D9Ex* d3dex=nullptr;IDirect3D9* api=nullptr;
    if(opt.ex){
        if(FAILED(Direct3DCreate9Ex(D3D_SDK_VERSION,&d3dex))){fprintf(stderr,"Direct3DCreate9Ex failed\n");return 1;}
        api=d3dex;
    } else {
        api=Direct3DCreate9(D3D_SDK_VERSION);
        if(!api){fprintf(stderr,"Direct3DCreate9 failed\n");return 1;}
    }
    HWND wnd=CreateWindowA("STATIC","CSK-bench",WS_POPUP,0,0,64,64,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!wnd){fprintf(stderr,"CreateWindow failed\n");return 1;}
    D3DPRESENT_PARAMETERS pp{};
    pp.Windowed=TRUE;pp.SwapEffect=D3DSWAPEFFECT_DISCARD;pp.hDeviceWindow=wnd;
    pp.BackBufferWidth=64;pp.BackBufferHeight=64;pp.BackBufferFormat=D3DFMT_UNKNOWN;
    pp.PresentationInterval=D3DPRESENT_INTERVAL_IMMEDIATE;
    IDirect3DDevice9* d=nullptr;IDirect3DDevice9Ex* ex=nullptr;
    HRESULT hr;
    if(opt.ex)hr=d3dex->CreateDeviceEx(0,D3DDEVTYPE_HAL,wnd,D3DCREATE_SOFTWARE_VERTEXPROCESSING,&pp,nullptr,&ex);
    else hr=api->CreateDevice(0,D3DDEVTYPE_HAL,wnd,D3DCREATE_SOFTWARE_VERTEXPROCESSING,&pp,&d);
    if(FAILED(hr)){fprintf(stderr,"CreateDevice%s failed hr=0x%08lx\n",opt.ex?"Ex":"",(unsigned long)hr);return 1;}
    if(opt.ex)d=ex;
    if(!connectDevice(d)){fprintf(stderr,"connectDevice failed\n");return 1;}
    printf("device=%s extended=%d\n",opt.ex?"d3d9ex":"d3d9",int(device.extended));

    IDirect3DTexture9 *tex=nullptr,*other=nullptr;
    auto makeTextures=[&]()->bool{
        if(FAILED(d->CreateTexture(512,4096,1,0,D3DFMT_A8R8G8B8,D3DPOOL_DEFAULT,&tex,nullptr)))return false;
        if(FAILED(d->CreateTexture(512,512,1,0,D3DFMT_A8R8G8B8,D3DPOOL_DEFAULT,&other,nullptr)))return false;
        return true;
    };
    if(!makeTextures()){fprintf(stderr,"texture creation failed\n");return 1;}

    std::atomic<bool> stop{false};
    std::atomic<uint64_t> published{0}, cleared{0}, skips{0};
    std::atomic<int> heldSkin{-1};

    std::thread producer([&]{
        const double t0=nowMs();
        const double endMs=t0+opt.seconds*1000.0;
        if(opt.staticMode){
            // One frame only: measures the hook's bind/lookup overhead with no uploads.
            publish(phase(*songs[0],1000.0,2,8),opt.debug,nullptr,0,2,skins[0].skin);
            ++published;heldSkin=0;
            while(!stop.load() && nowMs()<endMs)Sleep(5);
            return;
        }
        double nextPub=t0,segStart=t0,gapUntil=0;
        int seg=0, skinIdx=-1;
        bool inGap=false;
        // Per-frame time base within the current song (simulated playback ms).
        double songPos=0, lastNow=t0;
        while(!stop.load()){
            const double now=nowMs();
            if(now>=endMs)break;
            if(now<nextPub){Sleep(1);continue;}
            const double dt=now-lastNow;lastNow=now;
            nextPub=now+1000.0/std::max(1,opt.publishHz);
            if(inGap){
                if(now>=gapUntil){inGap=false;segStart=now;songPos=0;++seg;skinIdx=-1;}
                else continue;
            }
            const double inSong=now-segStart;
            if(inSong>=opt.songMs){
                publish({},false);++cleared;inGap=true;gapUntil=now+600;skinIdx=-1;continue;
            }
            songPos+=dt;
            const int want=int(inSong/opt.skinHoldMs)%int(skins.size());
            if(want!=skinIdx){skinIdx=want;heldSkin=skinIdx;}
            const auto& sk=skins[skinIdx];
            const int beats=int(sk.skin->beats), frames=int(sk.skin->ends.size());
            const double ms=std::fmod(songPos,59999.0);
            auto ph=phase(*songs[seg%2],ms,beats,frames);
            publish(ph,opt.debug,nullptr,0,beats,sk.skin);
            ++published;
        }
    });

    timeBeginPeriod(1);
    const double periodNs=1e9/double(opt.hz);
    const uint64_t startNs=nowNs();
    const uint64_t endNs=startNs+uint64_t(opt.seconds)*1000000000ull;
    uint64_t nextReset=opt.resetEvery>0?startNs+uint64_t(opt.resetEvery)*1000000000ull:~0ull;
    uint64_t deadline=startNs;
    uint64_t prevFrameStart=0;
    Stats st;
    uint64_t overruns=0,resets=0,rows=0,placeholderFrames=0,resyncs=0;
    uint64_t rowCounter=0;
    struct V{float x,y,z,w,u,v;};
    bool resetPending=false;
    while(true){
        const uint64_t now=nowNs();
        if(now>=endNs)break;
        if(opt.resetEvery>0 && now>=nextReset && !resetPending){
            resetPending=true;
            // Release game-side resources before Reset, like the game's present path.
            d->SetTexture(0,nullptr);
            tex->Release();tex=nullptr;other->Release();other=nullptr;
            HRESULT rr=opt.ex?ex->ResetEx(&pp,nullptr):d->Reset(&pp);
            if(FAILED(rr)){fprintf(stderr,"reset failed hr=0x%08lx\n",(unsigned long)rr);break;}
            if(!makeTextures()){fprintf(stderr,"texture recreate failed\n");break;}
            ++resets;nextReset+=uint64_t(opt.resetEvery)*1000000000ull;resetPending=false;
        }
        const uint64_t frameStart=nowNs();
        uint64_t hookNs=0;
        d->BeginScene();
        for(int b=0;b<opt.binds;++b){
            // tex, other, tex, tex ... like a UI pass switching textures.
            if(b==1){const uint64_t a=nowNs();d->SetTexture(0,other);hookNs+=nowNs()-a;}
            const uint64_t a=nowNs();
            d->SetTexture(0,tex);
            hookNs+=nowNs()-a;
        }
        const uint32_t val=display.load();
        if(val==0)++placeholderFrames; // display cleared: the original texture is shown
        const int row=int(rowCounter++%8);
        const float y0=float(row)/8.f,y1=float(row+1)/8.f;
        V vertices[]={{0,0,.5f,1,0,y0},{64,0,.5f,1,1,y0},{0,64,.5f,1,0,y1},{64,64,.5f,1,1,y1}};
        d->SetFVF(D3DFVF_XYZRHW|D3DFVF_TEX1);
        d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP,2,vertices,sizeof(V));
        d->EndScene();
        d->Present(nullptr,nullptr,nullptr,nullptr);
        const uint64_t frameEnd=nowNs();
        st.work.push_back(double(frameEnd-frameStart));
        st.hook.push_back(double(hookNs));
        if(prevFrameStart)st.interval.push_back(double(frameStart-prevFrameStart));
        prevFrameStart=frameStart;
        // 120 Hz pacing: sleep while far, then spin.
        deadline+=uint64_t(periodNs+0.5);
        if(deadline<frameEnd){++overruns;deadline=frameEnd;}
        for(;;){
            const uint64_t t=nowNs();
            if(t>=deadline)break;
            if(deadline-t>1500000)Sleep(0);
            else YieldProcessor();
        }
        (void)rows;
    }
    stop.store(true);
    producer.join();
    timeEndPeriod(1);

    const double elapsed=double(nowNs()-startNs)/1e9;
    d->SetTexture(0,nullptr);
    tex->Release();other->Release();
    if(ex)ex->Release();else d->Release();
    api->Release();DestroyWindow(wnd);

    auto p=[&](const std::vector<double>& v,double q){return percentile(v,q);};
    printf("\n== mascot_bench (%s, target %d Hz, publish %d Hz, binds %d, %.1f s) ==\n",opt.ex?"D3D9Ex":"D3D9",opt.hz,opt.publishHz,opt.binds,elapsed);
    printf("frames=%zu actualHz=%.1f overruns(>1 period)=%llu resets=%llu\n",st.work.size(),double(st.work.size())/elapsed,(unsigned long long)overruns,(unsigned long long)resets);
    printf("frameWork(ms)  p50=%.3f p95=%.3f p99=%.3f max=%.3f\n",p(st.work,.5)/1e6,p(st.work,.95)/1e6,p(st.work,.99)/1e6,p(st.work,1.)/1e6);
    printf("hook(ms)       p50=%.4f p95=%.4f p99=%.4f max=%.4f\n",p(st.hook,.5)/1e6,p(st.hook,.95)/1e6,p(st.hook,.99)/1e6,p(st.hook,1.)/1e6);
    printf("interval(ms)   p50=%.3f p95=%.3f p99=%.3f max=%.3f\n",p(st.interval,.5)/1e6,p(st.interval,.95)/1e6,p(st.interval,.99)/1e6,p(st.interval,1.)/1e6);
    printf("counter: binds=%u swaps=%u errors=%u [create=%u lock=%u unlock=%u] stale=%u mismatch=%u noskin=%u fallback=%u uploads=%llu bytes=%llu\n",
        bindings.load(),changes.load(),failures.load(),createFails.load(),lockFails.load(),unlockFails.load(),
        staleBinds.load(),descMismatch.load(),noSkins.load(),fallbacks.load(),
        (unsigned long long)uploads.load(),(unsigned long long)uploadBytes.load());
    printf("cache: built=%llu released=%llu resident=%llu peak=%llu hits=%llu misses=%llu\n",
        (unsigned long long)device.built,(unsigned long long)device.released,(unsigned long long)device.residentBytes,
        (unsigned long long)device.peakBytes,(unsigned long long)device.cacheHits,(unsigned long long)device.cacheMisses);
    printf("upload(us): lock mean=%.1f p95=%.1f max=%.1f | copy mean=%.1f p95=%.1f max=%.1f | unlock mean=%.1f p95=%.1f max=%.1f | total mean=%.1f p95=%.1f max=%.1f\n",
        lockHist.mean()/1000.,lockHist.pct(.95)/1000.,double(lockHist.maxNs())/1000.,
        copyHist.mean()/1000.,copyHist.pct(.95)/1000.,double(copyHist.maxNs())/1000.,
        unlockHist.mean()/1000.,unlockHist.pct(.95)/1000.,double(unlockHist.maxNs())/1000.,
        uploadHist.mean()/1000.,uploadHist.pct(.95)/1000.,double(uploadHist.maxNs())/1000.);
    printf("producer: published=%llu cleared=%llu skins=%zu\n",(unsigned long long)published.load(),(unsigned long long)cleared.load(),skins.size());

    if(!opt.out.empty()){
        FILE* f=fopen(opt.out.c_str(),"w");
        if(f){
            fprintf(f,"{\n");
            fprintf(f,"  \"device\": \"%s\", \"seconds\": %d, \"hz\": %d, \"publishHz\": %d, \"binds\": %d, \"static\": %s, \"debug\": %s,\n",opt.ex?"d3d9ex":"d3d9",opt.seconds,opt.hz,opt.publishHz,opt.binds,opt.staticMode?"true":"false",opt.debug?"true":"false");
            fprintf(f,"  \"frames\": %zu, \"elapsedSec\": %.3f, \"actualHz\": %.2f, \"overruns\": %llu, \"resets\": %llu,\n",st.work.size(),elapsed,double(st.work.size())/elapsed,(unsigned long long)overruns,(unsigned long long)resets);
            fprintf(f,"  \"frameWorkMs\": {\"p50\": %.4f, \"p95\": %.4f, \"p99\": %.4f, \"max\": %.4f},\n",p(st.work,.5)/1e6,p(st.work,.95)/1e6,p(st.work,.99)/1e6,p(st.work,1.)/1e6);
            fprintf(f,"  \"hookMs\": {\"p50\": %.5f, \"p95\": %.5f, \"p99\": %.5f, \"max\": %.5f},\n",p(st.hook,.5)/1e6,p(st.hook,.95)/1e6,p(st.hook,.99)/1e6,p(st.hook,1.)/1e6);
            fprintf(f,"  \"intervalMs\": {\"p50\": %.4f, \"p95\": %.4f, \"p99\": %.4f, \"max\": %.4f},\n",p(st.interval,.5)/1e6,p(st.interval,.95)/1e6,p(st.interval,.99)/1e6,p(st.interval,1.)/1e6);
            fprintf(f,"  \"counters\": {\"binds\": %u, \"swaps\": %u, \"errors\": %u, \"create\": %u, \"lock\": %u, \"unlock\": %u, \"stale\": %u, \"mismatch\": %u, \"noskin\": %u, \"fallback\": %u, \"uploads\": %llu, \"bytes\": %llu},\n",
                bindings.load(),changes.load(),failures.load(),createFails.load(),lockFails.load(),unlockFails.load(),
                staleBinds.load(),descMismatch.load(),noSkins.load(),fallbacks.load(),
                (unsigned long long)uploads.load(),(unsigned long long)uploadBytes.load());
            fprintf(f,"  \"cache\": {\"built\": %llu, \"released\": %llu, \"residentBytes\": %llu, \"peakBytes\": %llu, \"hits\": %llu, \"misses\": %llu, \"skins\": %zu},\n",
                (unsigned long long)device.built,(unsigned long long)device.released,(unsigned long long)device.residentBytes,
                (unsigned long long)device.peakBytes,(unsigned long long)device.cacheHits,(unsigned long long)device.cacheMisses,skins.size());
            fprintf(f,"  \"uploadUs\": {\"lock\": {\"mean\": %.2f, \"p95\": %.2f, \"max\": %.2f}, \"copy\": {\"mean\": %.2f, \"p95\": %.2f, \"max\": %.2f}, \"unlock\": {\"mean\": %.2f, \"p95\": %.2f, \"max\": %.2f}, \"total\": {\"mean\": %.2f, \"p95\": %.2f, \"max\": %.2f}}\n",
                lockHist.mean()/1000.,lockHist.pct(.95)/1000.,double(lockHist.maxNs())/1000.,
                copyHist.mean()/1000.,copyHist.pct(.95)/1000.,double(copyHist.maxNs())/1000.,
                unlockHist.mean()/1000.,unlockHist.pct(.95)/1000.,double(unlockHist.maxNs())/1000.,
                uploadHist.mean()/1000.,uploadHist.pct(.95)/1000.,double(uploadHist.maxNs())/1000.);
            fprintf(f,"}\n");
            fclose(f);
            printf("json: %s\n",opt.out.c_str());
        } else fprintf(stderr,"cannot write %s\n",opt.out.c_str());
    }
    return failures.load()?3:0;
}
