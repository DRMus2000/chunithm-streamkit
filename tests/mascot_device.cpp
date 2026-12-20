#include <windows.h>
#include <cstdio>
#include <cassert>
#include "mascot_live.h"
using namespace csk::mascot;
int main(int argc,char** argv){
    setvbuf(stdout,nullptr,_IONBF,0);
    assert(argc>=2);
    Live live;
    live.open(argv[1]);
    assert(live.ready);
    {
        // BPM animation is gameplay-only; result/menu must fall back to idle.
        csk::Snapshot s{};s.in_game=true;s.chart_active=true;s.flow_ok=true;s.flow_index=11;
        assert(GameplayActive(s));
        s.flow_index=12;assert(!GameplayActive(s)); // result, even with a sticky play flag
        s.flow_index=13;s.chart_active=false;assert(!GameplayActive(s));
        s.flow_index=5;s.in_game=false;s.chart_active=true;assert(!GameplayActive(s));s.in_game=true;
        s.flow_ok=false;s.flow_index=-1;assert(GameplayActive(s));
        s.in_game=false;assert(!GameplayActive(s));
        puts("gameplay gate OK");
    }
    {
        // The BPM readout sits below the pose. The 512-wide cell keeps the
        // character inside a centred 448 x 448 area (rows 0..447) and reserves
        // rows 452..511 for the bar: transparent separator, dark bar at its
        // top edge, no readout pixel in the artwork area.
        std::vector<uint32_t> tile(Pixels,0xff336699u);
        label(tile.data(),1660,3,8,true);
        for(int y=0;y<448;y++)for(int x=0;x<Side;x++){
            uint32_t p=tile[y*Side+x];
            const bool inside=x>=32 && x<480;
            assert(inside ? p==0xff336699u : p==0u);
            assert(p!=0xdb101b26u && p!=0xffffffffu);
        }
        for(int y=448;y<=451;y++)assert(tile[y*Side+256]==0u);
        assert(tile[452*Side+256]==0xdb101b26u);
        assert(tile[511*Side+256]==0xdb101b26u);
        assert(tile[(452+44+1)*Side+119+3*35]==0xffffd741u);
        puts("BPM readout below pose OK");
    }
    assert(!live.audio.base); // Test host must not be mistaken for SDHD.
    uint32_t head[3]{},a[10]{},b[10]{},voice[48]{};
    head[1]=uintptr_t(a);a[4]=47;a[2]=uintptr_t(b);b[4]=48;b[9]=uintptr_t(voice);
    reinterpret_cast<unsigned char*>(voice)[0xa6]=1;
    voice[46]=10080;voice[47]=7;
    assert(!AudioProbe::slot(uintptr_t(head),47).valid());
    auto counter=AudioProbe::slot(uintptr_t(head),48);
    assert(counter.value==10080 && counter.serial==7);
    voice[47]=UINT32_MAX;
    assert(!AudioProbe::slot(uintptr_t(head),48).valid());
    AudioProbe audio;
    assert(audio.normalize({7,1,7,false},1000,4,true).value==7);
    assert(audio.normalize({3742,1,3742,false},4730,3737).value==3742);
    // Erroring estimate must not erase the audio clock when voice ID stays the same.
    const auto zeroed=audio.normalize({0,1,0,false},4830,30);
    assert(zeroed.value>3742 && zeroed.value<3852);
    const auto voiceChanged=audio.normalize({7,2,7,false},4930,7);
    assert(voiceChanged.value>zeroed.value && voiceChanged.value<zeroed.value+110);
    const auto gap=audio.normalize({},4960,45);
    assert(gap.value>=3955 && gap.value<=4000);
    assert(gap.serial!=voiceChanged.serial);
    // A one-sample missing-value gap bridges; repeated missing data does not freeze forever.
    auto contiguous=audio.normalize({40,2,40,false},5000,3990);
    assert(contiguous.value>=gap.value && contiguous.value<=gap.value+40);
    assert(PlaybackClock{}.last==-1);
    a[2]=uintptr_t(a);
    assert(!AudioProbe::slot(uintptr_t(head),48).valid());
    auto& moon=live.charts.at(2966*16+3);
    auto& variable=live.charts.at(38*16+3);
    assert(phase(variable,64799,2).bpm==200);
    auto beat=phase(variable,64800,2);
    assert(beat.bpm==205.001 && beat.frame==0 && beat.beat==216);
    Clock c;
    auto& aleph=live.charts.at(428*16+3);
    assert(aleph.first==10080);
    assert(!c.observe(1000,false,0,-1,0,0,0,nullptr,120));
    assert(c.observe(1008,true,428,3,0,0,0,&aleph,120,true));
    assert(c.fromEdge && c.start==1004);
    assert(c.observe(11000,true,428,3,0,0,0,&aleph,120,true));
    assert(c.observe(11204,true,428,3,1,0,1,&aleph,120,true));
    assert(c.start==1004 && c.haveResidual);
    assert(!c.observe(150000,false,0,-1,0,0,0,nullptr,120));
    auto moonSkin=readSkin(live.skinDir,"kirby");assert(moonSkin);
    publish(phase(variable,64799,2),true,&variable,0,2,moonSkin);
    auto now=nowMs();
    publish(phase(variable,now,2),true,&variable,now-64799,2,moonSkin,true);
    assert(used>0 && upcoming[0].at>now);
    assert((currentFrame(now+1000)&63)<=14); // kirby has 15 frames: never the old 8-frame atlas
    publish({},false);
    assert(!c.observe(1000,false,0,-1,0,0,0,nullptr,120));
    assert(!c.observe(2000,true,2966,3,0,0,0,&moon,120));
    assert(c.observe(2030,true,2966,3,1,1,0,&moon,120));
    assert(c.start==2015-moon.first);
    assert(!c.observe(2200,true,2966,3,0,0,0,&moon,120));
    assert(c.observe(2230,true,2966,3,1,0,1,&moon,120));
    assert(c.start==2215-moon.first-120);
    assert(!c.observe(5000,true,38,3,0,0,0,&variable,120));
    assert(c.observe(5030,true,38,3,1,1,0,&variable,120));
    printf("Clock OK charts=%u\n",unsigned(live.charts.size()));
    IDirect3D9Ex* extended=nullptr;
    if(argc>2)assert(SUCCEEDED(Direct3DCreate9Ex(D3D_SDK_VERSION,&extended)));
    auto api=extended?static_cast<IDirect3D9*>(extended):Direct3DCreate9(D3D_SDK_VERSION);assert(api);
    HWND wnd=CreateWindowA("STATIC","CSK-test",WS_POPUP,0,0,128,128,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    assert(wnd);
    D3DPRESENT_PARAMETERS pp{};pp.Windowed=TRUE;pp.SwapEffect=D3DSWAPEFFECT_DISCARD;pp.hDeviceWindow=wnd;
    IDirect3DDevice9* d=nullptr;
    IDirect3DDevice9Ex* ex=nullptr;
    if(extended){
        assert(SUCCEEDED(extended->CreateDeviceEx(0,D3DDEVTYPE_HAL,wnd,D3DCREATE_SOFTWARE_VERTEXPROCESSING,&pp,nullptr,&ex)));
        d=ex;
    } else assert(SUCCEEDED(api->CreateDevice(0,D3DDEVTYPE_HAL,wnd,D3DCREATE_SOFTWARE_VERTEXPROCESSING,&pp,&d)));
    puts("device created");
    assert(connectDevice(d));puts("attached");
    IDirect3DTexture9 *tex=nullptr,*other=nullptr;
    auto textures=[&]{
        assert(SUCCEEDED(d->CreateTexture(512,4096,1,0,D3DFMT_A8R8G8B8,D3DPOOL_DEFAULT,&tex,nullptr)));
        assert(SUCCEEDED(d->CreateTexture(512,512,1,0,D3DFMT_A8R8G8B8,D3DPOOL_DEFAULT,&other,nullptr)));
    };
    textures();
    auto test=[&](IDirect3DTexture9* in,bool expect){
        assert(SUCCEEDED(d->SetTexture(0,in)));
        IDirect3DBaseTexture9* bound=nullptr;assert(SUCCEEDED(d->GetTexture(0,&bound)));
        assert(bound && (expect?(device.held && bound==device.held):bound==in));bound->Release();
    };
    // No selected frame yet: a previous-selected texture may remain bound,
    // but we must never use an original texture as a substitute.
    test(tex,false);puts("fallback");
    for(int i=0;i<8;i++){
        assert(SUCCEEDED(d->BeginScene()));
        // Production (non-debug) values take the per-frame texture cache path.
        // Pin one just-due preview so currentFrame() reports exactly frame i
        // (frame 0 alone would otherwise fall into the natural-clock preview).
        const auto ph=phase(moon,60000./190*i/4,2);
        publish(ph,false,nullptr,0,2,moonSkin);
        upcoming[0]={0.,encode(ph,false)};used=1;
        test(other,false);test(tex,true);test(tex,true);
        assert((device.last&7)==unsigned(i));
        assert(device.held!=device.sprite && device.held!=tex && device.held==device.frameTexture(moonSkin.get(),i));
        assert(device.cachedMask(moonSkin.get())==(1u<<(i+1))-1 && device.residentBytes==uint64_t(i+1)*Device::FrameBytes);
        struct V{float x,y,z,w,u,v;};
        const float y=i/8.f;
        V vertices[]={{0,0,.5f,1,0,y},{128,0,.5f,1,1,y},{0,128,.5f,1,0,y+.125f},{128,128,.5f,1,1,y+.125f}};
        assert(SUCCEEDED(d->SetFVF(D3DFVF_XYZRHW|D3DFVF_TEX1)));
        assert(SUCCEEDED(d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP,2,vertices,sizeof(V))));
        assert(SUCCEEDED(d->EndScene()));
        assert(SUCCEEDED(d->Present(nullptr,nullptr,nullptr,nullptr)));
    }
    assert(changes==8 && failures==0 && uploads==8 && device.cacheMisses==8 && device.cacheHits==8);puts("8 frames cached");
    // Re-binding the same frame must be a pure pointer lookup: no new texture.
    const auto* cachedTex=device.held;
    test(tex,true);
    assert(device.held==cachedTex && uploads==8 && device.cacheMisses==8 && device.cacheHits==9);
    PlaybackClock player;
    assert(!player.update(428,1,7,1000,4,132940));
    assert(player.update(428,1,49,1035,39,132940));
    assert(!player.update(428,1,0,1100,104,132940));
    assert(!player.update(2873,2,93761,1200,93900,168313));
    assert(player.update(2873,2,93795,1234,93935,168313));
    assert(!player.update(2873,2,93800,1540,169000,168313)); // gap between samples voids lock
    assert(!player.update(2873,3,13,1500,131,168313));
    int total=0;
    for(auto name:{"Priestess01","Priestess02","Priestess03","Priestess04","amiya01","amiya02","alice","amiya","kirby"}){
        auto skin=readSkin(live.skinDir,name);assert(skin);
        int frames=int(skin->ends.size());
        assert(skin->natural(skin->ends.back())==0);
        for(int f=0;f<frames;f++){
            auto ph=phase(moon,60000./190*(f+.5)*skin->beats/frames,skin->beats,frames);
            assert(ph.frame==f);publish(ph,true,nullptr,0,skin->beats,skin,true);
            test(tex,true);assert((device.last&63)==unsigned(f) && (device.last&256));
            assert((device.last>>9)==unsigned(std::round(ph.bpm*10)));++total;
        }
    }
    assert(total==94 && !failures);puts("9 skins, 94 frames OK");
    // Debug readout (value>>9) uses its own bounded LRU cache of labeled
    // frames: every distinct value is built once, old values are evicted, and
    // replaying a cached value is a pure pointer lookup.
    assert(!device.sprite && device.caches.empty() && !device.labels.empty());
    assert(device.held && device.held!=device.sprite && device.held!=tex);
    assert(device.built==102 && device.labels.size()<=48 &&
           device.residentBytes==uint64_t(device.labels.size())*Device::FrameBytes);
    assert(device.peakBytes==Device::MaxCacheBytes &&
           device.released+device.residentBytes/Device::FrameBytes==device.built);
    const uint64_t upDebug=uploads.load(),hitDebug=device.cacheHits;
    IDirect3DTexture9* labeledTex=device.held;
    test(tex,true);test(tex,true);
    assert(device.held==labeledTex && uploads.load()==upDebug && device.cacheHits==hitDebug+2);
    puts("debug label cache OK");
    // Production cache across all skins: every frame builds exactly one texture,
    // switching back to an already built frame costs nothing. The pool never
    // exceeds MaxCacheBytes; once full, the least recently used other skin goes.
    unsigned builtBefore=(unsigned)device.built, imagesSeen=0, expectedBuilt=builtBefore, evictionsSeen=0;
    uint64_t releasedBefore=device.released;
    for(auto name:{"Priestess01","Priestess02","Priestess03","Priestess04","amiya01","amiya02","alice","amiya","kirby"}){
        auto skin=readSkin(live.skinDir,name);assert(skin);
        int frames=int(skin->ends.size());
        uint64_t uploadsBefore=uploads.load();
        IDirect3DTexture9* pointers[64]{};
        for(int pass=0;pass<2;pass++)for(int f=0;f<frames;f++){
            auto ph=phase(moon,60000./190*(f+.5)*skin->beats/frames,skin->beats,frames);
            assert(ph.frame==f);publish(ph,false,nullptr,0,skin->beats,skin,false);
            upcoming[0]={0.,encode(ph,false)};used=1;
            test(tex,true);
            assert((device.last&63)==unsigned(f));
            if(pass==0){
                assert(device.held==device.frameTexture(skin.get(),f) && device.held!=tex);
                pointers[f]=device.held;
                ++expectedBuilt;
            } else {
                // Second pass over the same skin: cached pointer, zero uploads.
                assert(device.held==pointers[f] && device.held==device.frameTexture(skin.get(),f) && uploads.load()==uploadsBefore+uint64_t(frames));
                assert(device.held!=tex);
            }
        }
        assert(device.cachedMask(skin.get())==(frames==64?~0u:((1u<<frames)-1)));
        assert(device.residentBytes%Device::FrameBytes==0 && device.residentBytes<=Device::MaxCacheBytes);
        // The active skin is always fully resident after its two passes.
        assert(device.residentBytes>=uint64_t(frames)*Device::FrameBytes);
        if(device.released>releasedBefore){evictionsSeen=1;releasedBefore=device.released;}
        ++imagesSeen;
    }
    assert(imagesSeen==9 && device.built==expectedBuilt && evictionsSeen);
    assert(device.residentBytes<=Device::MaxCacheBytes && device.peakBytes==Device::MaxCacheBytes);
    assert(device.released+device.residentBytes/Device::FrameBytes==device.built);
    printf("cache: built=%llu released=%llu resident=%llu peak=%llu hits=%llu misses=%llu\n",
        (unsigned long long)device.built,(unsigned long long)device.released,(unsigned long long)device.residentBytes,
        (unsigned long long)device.peakBytes,(unsigned long long)device.cacheHits,(unsigned long long)device.cacheMisses);
    const uint64_t builtAfterProduction=device.built;
    publish({},false);test(tex,false);d->SetTexture(0,nullptr);
    tex->Release();other->Release();
    assert(SUCCEEDED(ex?ex->ResetEx(&pp,nullptr):d->Reset(&pp)));
    assert(!device.sprite && !device.held && device.caches.empty() && device.labels.empty() && device.residentBytes==0);puts("reset");
    assert(device.labels.empty() && device.built==builtAfterProduction && device.released==device.built);
    textures();
    // Cross-skin revisit: A frames stay cached while B is shown, so returning
    // to A only binds pointers again (zero uploads, identical texture objects).
    auto skinA=readSkin(live.skinDir,"amiya01");auto skinB=readSkin(live.skinDir,"alice");assert(skinA&&skinB);
    const int fa=int(skinA->ends.size()),fb=int(skinB->ends.size());
    IDirect3DTexture9* ptrA[64]{};
    uint64_t up0=uploads.load();
    for(int f=0;f<fa;f++){
        auto ph=phase(moon,60000./190*(f+.5)*skinA->beats/fa,skinA->beats,fa);
        publish(ph,false,nullptr,0,skinA->beats,skinA,false);upcoming[0]={0.,encode(ph,false)};used=1;
        test(tex,true);ptrA[f]=device.held;assert(ptrA[f]&&ptrA[f]!=tex);
    }
    assert(uploads.load()==up0+uint64_t(fa) && device.residentBytes==uint64_t(fa)*Device::FrameBytes);
    for(int f=0;f<fb;f++){
        auto ph=phase(moon,60000./190*(f+.5)*skinB->beats/fb,skinB->beats,fb);
        publish(ph,false,nullptr,0,skinB->beats,skinB,false);upcoming[0]={0.,encode(ph,false)};used=1;
        test(tex,true);assert(device.held&&device.held!=tex);
    }
    assert(uploads.load()==up0+uint64_t(fa+fb) && device.residentBytes==uint64_t(fa+fb)*Device::FrameBytes);
    uint64_t upB=uploads.load(),hitB=device.cacheHits;
    for(int f=0;f<fa;f++){
        auto ph=phase(moon,60000./190*(f+.5)*skinA->beats/fa,skinA->beats,fa);
        publish(ph,false,nullptr,0,skinA->beats,skinA,false);upcoming[0]={0.,encode(ph,false)};used=1;
        test(tex,true);assert(device.held==ptrA[f] && device.held==device.frameTexture(skinA.get(),f));
    }
    assert(uploads.load()==upB && device.cacheHits==hitB+uint64_t(fa));puts("cross-skin revisit OK");
    device.clear();
    assert(device.caches.empty() && device.residentBytes==0 && !device.held);puts("clear releases cache");
    d->SetTexture(0,nullptr);tex->Release();other->Release();d->Release();api->Release();DestroyWindow(wnd);
    puts("D3D9 swap, fallback, reset OK");
    {
        // Regression: the launcher's "应用到游戏" only edits live.ini. A
        // changed skin must be read again while the process is still alive,
        // and pre-rename values must keep resolving to the renamed packs.
        auto write=[&](const char* skin){
            std::ofstream f(live.ini,std::ios::binary|std::ios::trunc);
            f<<"[mascot]\nenabled=1\ndebug=0\nloop_beats=0\nskin="<<skin<<"\n";
        };
        csk::Snapshot s{};
        write("act01");live.nextCheck=0;live.update(s);
        assert(live.skinName=="Priestess01" && live.skin);
        auto first=live.skin;assert(first->ends.size()==8);
        write("act05");live.nextCheck=0;live.update(s);
        assert(live.skinName=="amiya01" && live.skin && live.skin!=first && live.skin->ends.size()==8);
        auto second=live.skin;
        write("act06");live.nextCheck=0;live.update(s);
        assert(live.skinName=="amiya02" && live.skin && live.skin!=second && live.skin->ends.size()==8);
        auto third=live.skin;
        write("amiya");live.nextCheck=0;live.update(s);
        assert(live.skinName=="amiya" && live.skin && live.skin!=third && live.skin->ends.size()==27);
        auto fourth=live.skin;
        write("does-not-exist");live.nextCheck=0;live.update(s);
        assert(live.skinName=="amiya" && live.skin==fourth);
        puts("live.ini hot skin switch OK");
    }
}
