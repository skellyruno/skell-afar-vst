#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace afar {
// Input and voice/room activity only. Never feed the generated ambience into
// this detector: doing so would keep its own gate open indefinitely.
class AmbienceActivity {
public:
    void prepare(double rate) noexcept {
        rate=std::clamp(rate,8000.0,384000.0);
        holdFrames=static_cast<std::uint32_t>(std::ceil(rate*1.25));
        attackFrames=static_cast<std::uint32_t>(std::ceil(rate*.030));
        releaseFrames=static_cast<std::uint32_t>(std::ceil(rate*.350));
        reset();
    }
    void reset() noexcept { remaining=0; gain=0.f; started=false; seenInput=false; }
    float next(bool automatic,float inputPeak,float roomPeak) noexcept {
        if(!started) { gain=automatic?0.f:1.f; started=true; }
        if(inputPeak>=1.e-5f) seenInput=true; // -100 dBFS, including either stereo channel
        if(inputPeak>=1.e-5f || (seenInput && roomPeak>=1.e-4f))
            remaining=holdFrames; // room tail threshold -80 dBFS
        else if(remaining>0) --remaining;
        const bool open=!automatic || remaining>0;
        // Bounded, click-free ramps that reach exact zero, not asymptotic noise.
        if(open) gain=std::min(1.f,gain+1.f/static_cast<float>(attackFrames));
        else gain=std::max(0.f,gain-1.f/static_cast<float>(releaseFrames));
        return gain;
    }
private:
    std::uint32_t remaining=0,holdFrames=60000,attackFrames=1440,releaseFrames=16800;
    float gain=0.f;
    bool started=false,seenInput=false;
};
}
