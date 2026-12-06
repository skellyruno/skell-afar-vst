// Real-core four-instance stress, with C++ heap-allocation instrumentation.
// Wall-clock timings are diagnostic: CI scheduling is not a real DAW deadline.
#include "force_asserts.h"
#include "../Source/dsp/SceneDSP.h"
#include "../Source/dsp/WalkMotion.h"
#include <array>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <new>
#if defined(__SSE__) || defined(_M_X64)
#include <xmmintrin.h>
#endif
namespace { bool tracking=false; std::size_t allocations=0; }
void* operator new(std::size_t bytes) {
    if(tracking) ++allocations;
    if(void* p=std::malloc(bytes==0?1:bytes))return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t bytes) {return ::operator new(bytes);}
void operator delete(void* p) noexcept {std::free(p);}
void operator delete[](void* p) noexcept {std::free(p);}
void operator delete(void* p,std::size_t) noexcept {std::free(p);}
void operator delete[](void* p,std::size_t) noexcept {std::free(p);}
int main(){
#if defined(__SSE__) || defined(_M_X64)
    _mm_setcsr(_mm_getcsr()|0x8040u);
#endif
    using Clock=std::chrono::steady_clock;
    for(int rate:{48000,96000,192000}) {
        constexpr int count=4,blocks=600;
        std::array<afar::SceneDSP,count> engine;
        std::array<afar::SceneControls,count> controls;
        std::array<afar::WalkMotion,count> walk;
        std::array<double,blocks> usage{};
        for(int j=0;j<count;++j) {
            engine[j].prepare(rate,2,1);engine[j].setSeed(12345+j);walk[j].prepare(rate);
            controls[j].autoAmbience=true;controls[j].reverbEngine=j%3;
            controls[j].throatTexture=.25f*j;controls[j].micStereo=1;controls[j].levelMatch=.85f;
        }
        const auto before=allocations;bool finite=true;float peak=0.f;
        std::uint32_t rng=98765u;int frames=0,misses=0;
        tracking=true;
        for(int b=0;b<blocks;++b) {
            const int n=(b%3==0?128:b%3==1?256:512);
            const auto t=Clock::now();
            for(int j=0;j<count;++j) {
                auto& p=controls[j];
                if(b%27==0)engine[j].setScene((b/27+j)%20);
                p.reverbEngine=(b/43+j)%3;p.removeDelay=(b/97)%2==0;
                p.effort=.1f+.8f*float((b+j)%37)/36.f;
                p.size=.5f+1.5f*float(b%50)/49.f;
                p.ambienceDb=b%80<40?-34.f:-60.f;
                walk[j].beginBlock(b%100<75,true,124.);
            }
            for(int i=0;i<n;++i) {
                rng=rng*1664525u+1013904223u;
                const float x=b%120<100?(.16f*(float(rng>>8)/8388608.f-1.f)):0.f;
                for(int j=0;j<count;++j) {
                    auto& p=controls[j];p.distance=walk[j].next(3.f+j,1,1.f,1.f);
                    const auto out=engine[j].processFrame({x,x*.8f},p,1.f,0.f);
                    finite &= std::isfinite(out.left)&&std::isfinite(out.right);
                    peak=std::max(peak,std::max(std::abs(out.left),std::abs(out.right)));
                }
            }
            const double fraction=std::chrono::duration<double>(Clock::now()-t).count()*rate/n;
            usage[b]=fraction;if(fraction>1.)++misses;frames+=n;
        }
        tracking=false;
        std::sort(usage.begin(),usage.end());
        std::printf("rate=%d instances=%d frames=%d median_budget=%.2f%% p95_budget=%.2f%% max_budget=%.2f%% misses=%d allocations=%zu peak=%.8f\n",rate,count,frames,100*usage[blocks/2],100*usage[blocks*95/100],100*usage.back(),misses,allocations-before,peak);
        assert(allocations==before && finite && peak<=.891251f);
    }
    std::puts("PASS: 4 concurrent engines, scene/engine automation, changing blocks, no C++ heap allocations");
}
