#pragma once
// EXPERIMENTAL: native air::Sprite atlas path (live.ini [mascot] native_sprite=1).
//
// The game builds its six sprite vertices inside chusanApp.exe+0xC60380
// (air::Sprite::Render). At +0xC609F7 the vertex buffer is complete, EDI is
// the Sprite, and ESI points at the pointer holding the vertex buffer. We
// rewrite only the six (u,v) pairs to address one 512x512 tile of the static
// atlas handed to Cg by mascot_render.h, then replay the overwritten 5 bytes:
//     lea ecx,[edi+8] ; mov eax,[ecx] ; jmp 0x10609FC (call [eax+0x10])
// No pixel upload happens here; the atlas is uploaded once per skin generation.
#include "mascot_render.h"

#if defined(CSK_NATIVE_SPRITE_HOOK)
extern "C" {
extern void* csk_native_sprite_back;
void csk_native_sprite_stub();
void csk_native_sprite_uv_c(void* sprite,void* slot);
}
#endif

namespace csk::mascot::native {
inline std::atomic<bool> enabled{false};
inline std::atomic<uint64_t> calls{0},rewrites{0},otherSprites{0},notReady{0},badFrame{0},badSlot{0};
inline std::atomic<uint64_t> nullWrapper{0},nullInfo{0};
inline bool installed=false,attempted=false;
inline void* target=nullptr;

// Live diagnostic only: which texture sizes actually pass through the hook?
struct SizeSample {
    uint32_t w,h,count,wrapper,info,sprite,mode;
    float sw,sh;
    float uv[12];
};
inline SizeSample sizeSamples[160]{};
inline unsigned sizeSampleCount=0;
inline std::atomic<uint32_t> sizeOverflow{0};
inline volatile LONG sizeLock=0;
inline void recordSize(uint32_t w,uint32_t h,uint32_t wrapper,uint32_t info,const unsigned char* sp,const unsigned char* buf){
    while(InterlockedCompareExchange(&sizeLock,1,0)!=0){}
    unsigned i=0;
    for(;i<sizeSampleCount;++i)if(sizeSamples[i].wrapper==wrapper)break;
    if(i==sizeSampleCount && i<160){
        auto& s=sizeSamples[sizeSampleCount++];
        s.w=w;s.h=h;s.count=0;s.wrapper=wrapper;s.info=info;s.sprite=uint32_t(uintptr_t(sp));
        memcpy(&s.mode,sp+0x1AC,4);
        memcpy(&s.sw,sp+0x180,4);
        memcpy(&s.sh,sp+0x184,4);
        for(int v=0;v<6;++v){
            memcpy(&s.uv[v*2],buf+v*24+16,4);
            memcpy(&s.uv[v*2+1],buf+v*24+20,4);
        }
    }
    if(i<sizeSampleCount)++sizeSamples[i].count;
    else ++sizeOverflow;
    InterlockedExchange(&sizeLock,0);
}

// Vertex layout: 6 x 24 bytes; position at +0x00..+0x0B, UV at +0x10/+0x14.
inline void writeUVs(void* vertices,int frame,int count,int W,int H){
    auto* p=static_cast<unsigned char*>(vertices);
    const int cols=(count+Rows-1)/Rows;
    const int col=frame/Rows,row=frame%Rows;
    if(col>=cols)return;
    const float u0=(float(col*Side)+0.5f)/float(W);
    const float u1=(float(col*Side+Side-1)+0.5f)/float(W);
    const float v0=(float(row*Side)+0.5f)/float(H);
    const float v1=(float(row*Side+Side-1)+0.5f)/float(H);
    static constexpr float U[6]={0,0,1,0,1,1};
    static constexpr float V[6]={0,1,0,1,1,0};
    for(int i=0;i<6;++i){
        const float u=U[i]>0.5f?u1:u0;
        const float v=V[i]>0.5f?v1:v0;
        memcpy(p+i*24+16,&u,4);
        memcpy(p+i*24+20,&v,4);
    }
}

inline void onSprite(void* sprite,void* slot){
    if(!enabled.load(std::memory_order_relaxed))return;
    ++calls;
    if(!sprite||!slot){++badSlot;return;}
    const auto* sp=static_cast<const unsigned char*>(sprite);
    // Sprite+0x174 -> texture wrapper; wrapper+0x14 -> info; +0x58/+0x5C = W/H.
    uint32_t wrapper=0,info=0,w=0,h=0;
    memcpy(&wrapper,sp+0x174,4);
    if(!wrapper){++nullWrapper;++otherSprites;return;}
    memcpy(&info,reinterpret_cast<const unsigned char*>(uintptr_t(wrapper))+0x14,4);
    if(!info){++nullInfo;++otherSprites;return;}
    memcpy(&w,reinterpret_cast<const unsigned char*>(uintptr_t(info))+0x58,4);
    memcpy(&h,reinterpret_cast<const unsigned char*>(uintptr_t(info))+0x5c,4);
    auto* buf=*reinterpret_cast<unsigned char**>(slot);
    if(!buf){++badSlot;return;}
    recordSize(w,h,wrapper,info,sp,buf);
    if(w!=unsigned(Side)||h!=unsigned(Side*Rows)){++otherSprites;return;}
    std::shared_ptr<Skin> skin;unsigned version=0;
    const uint32_t value=currentFrame(nowMs(),&skin,&version);
    const unsigned count=skin?unsigned(skin->pixels.size()/Pixels):0u;
    const unsigned frame=value&63u;
    if(!skin||!count||frame>=count||!version||value==0u){++badFrame;return;}
    const unsigned W=device.atlasWidth.load(std::memory_order_acquire);
    const unsigned H=device.atlasHeight.load(std::memory_order_acquire);
    const unsigned ac=device.atlasCount.load(std::memory_order_acquire);
    if(device.atlasVersion.load(std::memory_order_acquire)!=version||ac!=count||!W||!H||!device.atlasTex){
        ++notReady;return;   // atlas for this skin generation is not uploaded yet: keep native UVs
    }
    writeUVs(buf,int(frame),int(count),int(W),int(H));
    ++rewrites;
}

inline bool install(){
#if defined(CSK_NATIVE_SPRITE_HOOK)
    if(installed)return true;
    if(attempted)return false;
    attempted=true;
    auto* base=reinterpret_cast<unsigned char*>(GetModuleHandleA(nullptr));
    if(!base)return false;
    // File VA 0x10609F7, image base 0x400000 -> RVA 0xC609F7.
    unsigned char* at=base+0xC609F7u;
    static constexpr unsigned char orig[5]={0x8D,0x4F,0x08,0x8B,0x01}; // lea ecx,[edi+8] ; mov eax,[ecx]
    if(memcmp(at,orig,5)!=0)return false;
    DWORD old=0;
    if(!VirtualProtect(at,5,PAGE_EXECUTE_READWRITE,&old))return false;
    unsigned char patch[5];patch[0]=0xE9;
    const int64_t rel=int64_t(reinterpret_cast<uintptr_t>(&csk_native_sprite_stub))-int64_t(reinterpret_cast<uintptr_t>(at)+5);
    if(rel<int64_t(INT32_MIN)||rel>int64_t(INT32_MAX)){VirtualProtect(at,5,old,&old);return false;}
    const int32_t rel32=int32_t(rel);
    memcpy(patch+1,&rel32,4);
    csk_native_sprite_back=at+5;
    target=at;
    memcpy(at,patch,5);
    VirtualProtect(at,5,old,&old);
    FlushInstructionCache(GetCurrentProcess(),at,5);
    installed=true;
    enabled.store(true,std::memory_order_release);
    return true;
#else
    return false;
#endif
}
} // namespace csk::mascot::native

#if defined(CSK_NATIVE_SPRITE_HOOK)
extern "C" {
__attribute__((used)) void* csk_native_sprite_back=nullptr;
__attribute__((noinline,force_align_arg_pointer)) void csk_native_sprite_uv_c(void* sprite,void* slot){
    csk::mascot::native::onSprite(sprite,slot);
}
}

extern "C" __attribute__((naked)) void csk_native_sprite_stub(){
    __asm__ __volatile__(
        "pushal\n\t"
        "pushfl\n\t"
        "pushl %esi\n\t"
        "pushl %edi\n\t"
        "call csk_native_sprite_uv_c\n\t"
        "addl $8, %esp\n\t"
        "popfl\n\t"
        "popal\n\t"
        "leal 8(%edi), %ecx\n\t"
        "movl (%ecx), %eax\n\t"
        "jmp *csk_native_sprite_back\n\t"
    );
}
#endif
