// Offline probe: cost of handing an 8 MB frame (512x4096 A8R8G8B8) to D3D9 by
// different upload paths, while the render thread keeps presenting at 120 Hz.
// Answers one question only: is the jank tied to the DYNAMIC+DISCARD upload
// path, or does every path that ships 8 MB per frame cost the same?
//   mask: --mode=discard|lock|update|managed   --seconds=N   --ex   --publish-hz=30
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d9.h>
#include <mmsystem.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <vector>
#include <algorithm>

static LARGE_INTEGER g_freq;
static double nowUs(){LARGE_INTEGER t;QueryPerformanceCounter(&t);return double(t.QuadPart)*1e6/double(g_freq.QuadPart);}

static const UINT kW=512,kH=4096;

int main(int argc,char**argv){
    QueryPerformanceFrequency(&g_freq);
    const char* mode="discard"; int seconds=10; bool ex=false; int pubHz=30;
    for(int i=1;i<argc;++i){
        if(!strcmp(argv[i],"--ex")) ex=true;
        else if(!strncmp(argv[i],"--mode=",7)) mode=argv[i]+7;
        else if(!strncmp(argv[i],"--seconds=",10)) seconds=atoi(argv[i]+10);
        else if(!strncmp(argv[i],"--publish-hz=",13)) pubHz=atoi(argv[i]+13);
    }
    bool isDiscard=!strcmp(mode,"discard"), isLock=!strcmp(mode,"lock"), isUpdate=!strcmp(mode,"update"), isManaged=!strcmp(mode,"managed");
    if(!isDiscard && !isLock && !isUpdate && !isManaged){printf("unknown mode %s\n",mode);return 2;}
    if(isManaged && ex){printf("managed pool is not available on D3D9Ex\n");return 2;}

    timeBeginPeriod(1);
    WNDCLASSA wc={}; wc.lpfnWndProc=DefWindowProcA; wc.hInstance=GetModuleHandleA(nullptr); wc.lpszClassName="csk_upload_probe";
    RegisterClassA(&wc);
    HWND hwnd=CreateWindowA(wc.lpszClassName,"probe",WS_POPUP,0,0,640,360,nullptr,nullptr,wc.hInstance,nullptr);
    IDirect3D9* d3d=Direct3DCreate9(D3D_SDK_VERSION);
    if(!d3d){printf("no d3d\n");return 1;}
    D3DPRESENT_PARAMETERS pp={}; pp.Windowed=TRUE; pp.SwapEffect=D3DSWAPEFFECT_DISCARD; pp.BackBufferFormat=D3DFMT_X8R8G8B8; pp.BackBufferWidth=640; pp.BackBufferHeight=360; pp.hDeviceWindow=hwnd; pp.PresentationInterval=D3DPRESENT_INTERVAL_ONE;
    IDirect3DDevice9* dev=nullptr;
    HRESULT hr;
    if(ex){IDirect3D9Ex* d3dex=nullptr;IDirect3DDevice9Ex* devex=nullptr;hr=Direct3DCreate9Ex(D3D_SDK_VERSION,&d3dex);if(SUCCEEDED(hr)){hr=d3dex->CreateDeviceEx(D3DADAPTER_DEFAULT,D3DDEVTYPE_HAL,hwnd,D3DCREATE_HARDWARE_VERTEXPROCESSING|D3DCREATE_FPU_PRESERVE,&pp,nullptr,&devex);if(SUCCEEDED(hr)){dev=devex;d3dex->Release();}}}
    else hr=d3d->CreateDevice(D3DADAPTER_DEFAULT,D3DDEVTYPE_HAL,hwnd,D3DCREATE_HARDWARE_VERTEXPROCESSING|D3DCREATE_FPU_PRESERVE,&pp,&dev);
    if(FAILED(hr)||!dev){printf("CreateDevice hr=0x%08lx\n",(unsigned long)hr);return 1;}
    dev->Clear(0,nullptr,D3DCLEAR_TARGET,0xFF102030,1,0);

    // source pixels: one frame, changed each upload by one byte so nothing is "same data"
    uint8_t* src=(uint8_t*)malloc(kW*kH*4); for(size_t i=0;i<kW*kH*4;++i) src[i]=(uint8_t)(i*7);
    struct TexSlot{ IDirect3DTexture9* dst; IDirect3DTexture9* sys; const char* tag; HRESULT last; };
    std::vector<TexSlot> slots(8,{nullptr,nullptr,"",S_OK});
    auto create=[&](TexSlot& s)->bool{
        if(isManaged){hr=dev->CreateTexture(kW,kH,1,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,&s.dst,nullptr);}
        else if(isUpdate){hr=dev->CreateTexture(kW,kH,1,0,D3DFMT_A8R8G8B8,D3DPOOL_DEFAULT,&s.dst,nullptr);if(SUCCEEDED(hr)){s.dst->AddRef();hr=dev->CreateTexture(kW,kH,1,0,D3DFMT_A8R8G8B8,D3DPOOL_SYSTEMMEM,&s.sys,nullptr);}}
        else{hr=dev->CreateTexture(kW,kH,1,D3DUSAGE_DYNAMIC,D3DFMT_A8R8G8B8,D3DPOOL_DEFAULT,&s.dst,nullptr);}
        return SUCCEEDED(hr);
    };
    for(auto& s:slots){ if(!create(s)){printf("CreateTexture failed hr=0x%08lx mode=%s\n",(unsigned long)hr,mode);return 1;} }

    std::vector<double> hist; hist.reserve(1024);
    unsigned long long frames=0, uploads=0, overruns=0; int lockFails=0;
    LARGE_INTEGER f0,tPrev; QueryPerformanceCounter(&f0); tPrev=f0;
    double periodUs=1e6/120.0, pubPeriodUs=1e6/pubHz, nextPub=nowUs()+pubPeriodUs, nextFrame=nowUs()+periodUs;
    int slot=0; uint8_t ink=0;
    double endAt=nowUs()+seconds*1e6;
    while(nowUs()<endAt){
        // pace at 120 Hz like a game present loop
        double t=nowUs(); if(t<nextFrame){ DWORD ms=(DWORD)((nextFrame-t)/1000); if(ms>0) Sleep(ms); while(nowUs()<nextFrame) SwitchToThread(); }
        nextFrame+=periodUs; if(nowUs()-nextFrame>periodUs*4) nextFrame=nowUs()+periodUs;

        double tu=nowUs();
        if(tu>=nextPub){
            nextPub+=pubPeriodUs; if(nextPub<tu) nextPub=tu+pubPeriodUs;
            TexSlot& s=slots[slot];
            if(isDiscard){D3DLOCKED_RECT lr;
                hr=s.dst->LockRect(0,&lr,nullptr,D3DLOCK_DISCARD);
                if(FAILED(hr)){++lockFails;} else { src[0]^=++ink; uint8_t* o=(uint8_t*)lr.pBits; for(UINT y=0;y<kH;++y) memcpy(o+y*lr.Pitch,src+y*kW*4,kW*4); hr=s.dst->UnlockRect(0); if(FAILED(hr)) ++lockFails; }
            } else if(isLock){D3DLOCKED_RECT lr;
                hr=s.dst->LockRect(0,&lr,nullptr,0);
                if(FAILED(hr)){++lockFails;} else { src[0]^=++ink; uint8_t* o=(uint8_t*)lr.pBits; for(UINT y=0;y<kH;++y) memcpy(o+y*lr.Pitch,src+y*kW*4,kW*4); hr=s.dst->UnlockRect(0); if(FAILED(hr)) ++lockFails; }
            } else if(isUpdate){D3DLOCKED_RECT lr;
                hr=s.sys->LockRect(0,&lr,nullptr,0);
                if(FAILED(hr)){++lockFails;} else { src[0]^=++ink; uint8_t* o=(uint8_t*)lr.pBits; for(UINT y=0;y<kH;++y) memcpy(o+y*lr.Pitch,src+y*kW*4,kW*4); s.sys->UnlockRect(0); hr=dev->UpdateTexture(s.sys,s.dst); if(FAILED(hr)) ++lockFails; }
            } else { D3DLOCKED_RECT lr;
                hr=s.dst->LockRect(0,&lr,nullptr,0);
                if(FAILED(hr)){++lockFails;} else { src[0]^=++ink; uint8_t* o=(uint8_t*)lr.pBits; for(UINT y=0;y<kH;++y) memcpy(o+y*lr.Pitch,src+y*kW*4,kW*4); hr=s.dst->UnlockRect(0); if(FAILED(hr)) ++lockFails; }
            }
            // bind + tiny draw so the texture is actually used by the GPU
            dev->BeginScene();
            dev->SetTexture(0, (isUpdate||isManaged)?s.dst:s.dst);
            struct V{float x,y,z,rhw,u,v;}; V q[4]={{0,0,0,1,0,0},{200,0,0,1,0.2f,0.02f},{0,200,0,1,0.2f,0.02f},{200,200,0,1,0,0.02f}};
            dev->SetTextureStageState(0,D3DTSS_COLOROP,D3DTOP_SELECTARG1); dev->SetTextureStageState(0,D3DTSS_COLORARG1,D3DTA_TEXTURE);
            dev->SetFVF(D3DFVF_XYZRHW|D3DFVF_TEX1); dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP,2,q,sizeof(V));
            dev->EndScene();
            double done=nowUs(); hist.push_back(done-tu); ++uploads; slot=(slot+1)%8;
        }
        dev->Present(nullptr,nullptr,nullptr,nullptr);
        LARGE_INTEGER tn; QueryPerformanceCounter(&tn);
        double dt=double(tn.QuadPart-tPrev.QuadPart)*1e6/double(g_freq.QuadPart); tPrev=tn;
        if(dt>periodUs*1.5) ++overruns; ++frames;
    }
    double secs=double(nowUs()- (double(f0.QuadPart)*1e6/double(g_freq.QuadPart)))/1e6;
    std::sort(hist.begin(),hist.end());
    auto pct=[&](double p)->double{ if(hist.empty()) return 0; size_t i=(size_t)(p*(hist.size()-1)); return hist[i]; };
    double sum=0; for(double v:hist) sum+=v;
    printf("upload-probe mode=%-7s device=%-5s pubHz=%d frames=%llu uploads=%llu lockFails=%d overruns=%llu\n",mode,ex?"D3D9Ex":"D3D9",pubHz,frames,uploads,lockFails,overruns);
    printf("  upload(us) mean=%.1f p50=%.1f p95=%.1f p99=%.1f max=%.1f\n",hist.empty()?0:sum/hist.size(),pct(0.5),pct(0.95),pct(0.99),pct(1.0));
    dev->Release(); d3d->Release(); free(src); timeEndPeriod(1);
    return 0;
}
