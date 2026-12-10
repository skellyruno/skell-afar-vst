#include "force_asserts.h"
#include "../Source/dsp/SceneDSP.h"
#include <cassert>
#include <cmath>
#include <cstdio>
static float peak(afar::Frame f) {
    assert(std::isfinite(f.left)&&std::isfinite(f.right));
    return std::max(std::abs(f.left),std::abs(f.right));
}
int main(){
    for(double rate:{44100.,48000.,96000.,192000.}) {
        afar::AmbienceActivity gate; gate.prepare(rate);
        for(int i=0;i<int(rate*.1);++i) assert(gate.next(true,0,0)==0);
        for(int i=0;i<int(rate*.05);++i) gate.next(true,.1f,0);
        assert(gate.next(true,0,.01f)==1.f);
        for(int i=0;i<int(rate*2);++i) assert(gate.next(true,0,.01f)==1.f);
        for(int i=0;i<int(rate*1.7);++i) gate.next(true,0,0);
        assert(gate.next(true,0,0)==0);
        gate.reset(); assert(gate.next(false,0,0)==1.f);
        for(int i=0;i<int(rate*.5);++i) gate.next(true,0,0);
        assert(gate.next(true,0,0)==0);
        for(int scene=0;scene<int(afar::spaces.size());++scene) {
            afar::SceneDSP engine; engine.prepare(rate,2,0); engine.setScene(scene);
            afar::SceneControls p; p.autoAmbience=true; p.ambienceDb=0; p.reverbEngine=scene%3;
            p.beds[7]=12.f; // deliberately loud drone, including scenes without native drone
            for(int i=0;i<int(rate*.15);++i) assert(peak(engine.processFrame({},p,1,0))<1.e-8f);
        }
    }
    // All room types, each late engine represented. Compare ambience-enabled and
    // muted paths; automatic policy never changes the voice/reverb engine.
    for(int scene=0;scene<int(afar::spaces.size());++scene) {
        constexpr double rate=48000.;
        afar::SceneDSP a,b,c; for(auto* e:{&a,&b,&c}) {e->prepare(rate,2,0);e->setScene(scene);e->setSeed(777);}
        afar::SceneControls p; p.autoAmbience=true;p.ambienceDb=-10.f;p.beds[7]=12.f;p.reverbEngine=scene%3;
        auto muted=p; muted.muteAmbience=true;
        auto legacy=muted;legacy.autoAmbience=false;
        float activeDifference=0,lateDifference=0,latePeak=0;
        for(int i=0;i<int(rate*13);++i) {
            const float x=i<int(rate*.3)? .12f*std::sin(float(i)*.057f):0.f;
            auto f=a.processFrame({x,-x*.5f},p,1,0);
            auto g=b.processFrame({x,-x*.5f},muted,1,0);
            auto h=c.processFrame({x,-x*.5f},legacy,1,0);
            peak(f);peak(g);peak(h);
            assert(g.left==h.left&&g.right==h.right);
            const float diff=std::max(std::abs(f.left-g.left),std::abs(f.right-g.right));
            if(i<int(rate*.3)) activeDifference=std::max(activeDifference,diff);
            if(i>int(rate*12)) {lateDifference=std::max(lateDifference,diff);latePeak=std::max(latePeak,peak(g));}
        }
        std::printf("scene %d engine %d active %.7g late ambience %.7g late voice %.7g\n",scene,p.reverbEngine,activeDifference,lateDifference,latePeak);
        assert(activeDifference>1.e-5f);
        assert(lateDifference<1.e-6f);
        assert(latePeak<1.e-4f);
    }
    std::puts("PASS: auto ambience, legacy mode, idle silence, and unchanged muted tails");
}
