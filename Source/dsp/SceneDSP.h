#pragma once
#include "SceneModel.h"
#include "RoomCharacter.h"
#include "BandFDN.h"
#include "ThroatTexture.h"
#include "AmbienceActivity.h"
#if defined(SKELL_AFAR_WITH_CUBIC_PROPAGATION)
#include "shared/SkellNative/CubicRingTap.h"
#endif
#include <SkellCore/Core.h>
#include <array>
#include <vector>
#include <cmath>
#include <cstdint>

namespace afar {
inline float dbGain(float dB) noexcept { return std::pow(10.f, dB * .05f); }
// Fixed-frequency sine without a transcendental call per sample: complex rotation plus a Newton
// amplitude correction (stays at unit magnitude indefinitely).
struct SineOsc {
    void prepare(double sampleRate,double hz) noexcept {
        const double w=2.0*3.141592653589793*hz/sampleRate;
        ds=static_cast<float>(std::sin(w));dc=static_cast<float>(std::cos(w));s=0.f;c=1.f;
    }
    float next() noexcept {
        const float ns=s*dc+c*ds,nc=c*dc-s*ds;
        const float g=.5f*(3.f-(ns*ns+nc*nc));
        s=ns*g;c=nc*g;
        return s;
    }
    float s=0.f,c=1.f,ds=0.f,dc=1.f;
};
inline float sanitize(float v) noexcept { return std::isfinite(v) ? std::clamp(v, -100.f, 100.f) : 0.f; }

// One fractional-delay ring per channel. prepare() is never called on the audio thread.
class DelayLine {
public:
    void prepare(std::size_t length) { data.assign(std::max<std::size_t>(4, length), 0.f); write = 0; }
    void reset() noexcept { std::fill(data.begin(), data.end(), 0.f); write = 0; }
    void push(float v) noexcept { data[write] = sanitize(v); }
    float tap(float delaySamples) const noexcept {
        if (data.empty()) return 0.f;
#if defined(SKELL_AFAR_WITH_CUBIC_PROPAGATION)
        return skellnative::spatial::cubicRingTap(data.data(), data.size(), write, delaySamples);
#else
        // Split the delay before addressing the ring: subtracting it from a large
        // floating-point write cursor quantizes even short fractional taps.
        const float delay = std::clamp(std::isfinite(delaySamples) ? delaySamples : 0.f,
                                       0.f, static_cast<float>(data.size() - 3));
        const auto whole = static_cast<std::size_t>(delay);
        const float frac = delay - static_cast<float>(whole);
        const auto i = write >= whole ? write - whole : data.size() - (whole - write);
        const auto j = i == 0 ? data.size() - 1 : i - 1;
        return data[i] * (1.f-frac) + data[j]*frac;
#endif
    }
    void advance() noexcept { if (++write == data.size()) write=0; }
private:
    std::vector<float> data;
    std::size_t write = 0;
};

struct SceneControls {
    float effort = .5f, distance = 3.f, angle = 0.f, occlusion = 0.f, throatTexture = 0.f;
    float size = 1.f, ambienceDb = -34.f, presence = 0.f, width = 1.f;
    float mix = 1.f, outputDb = 0.f, temperature = 20.f, humidity = 50.f, absorption = .7f;
    int reverbEngine=0;   // 0 = Standard (SkellCore 4-line), 1 = Dense (8-line), 2 = HD (16-line)
    int scene=5, recordedAs=2, occlusionType=0, micType=7, micStereo=0;
    bool removeDelay = true, bypassEffort=false, muteAmbience=false, ambienceDuck=false, delta=false;
    bool autoAmbience=false; // legacy DSP callers retain continuous beds; new plugin instances opt in
    // Bed trims in dB: -20 == scene default ("AUTO"), -60 == off, up to +12.
    float levelMatch = 0.f;   // 0..1 amount of loudness matching of the voice+room field to the dry input
    std::array<float, 8> beds {-20.f,-20.f,-20.f,-20.f,-20.f,-20.f,-20.f,-20.f};
};

struct Frame { float left=0, right=0; };
class SceneDSP {
public:
    void prepare(double sampleRate, int outputs, int quality) {
        sr = std::clamp(sampleRate, 8000.0, 384000.0);
        channels = std::clamp(outputs,1,2);
        const auto directSize = static_cast<std::size_t>(std::ceil(sr * 0.62)) + 8;
        const auto echoSize = static_cast<std::size_t>(std::ceil(sr * 4.0)) + 8; // scene echo + optional 200 m propagation
        for (auto& l : direct) l.prepare(directSize);
        for (auto& l : reflections) l.prepare(echoSize);
        throat.prepare(sr);
        diffuse.prepare(sr);
        dense.prepare(sr);
        hd.prepare(sr);
        fadeLen=std::max(1,static_cast<int>(sr*.08));
        fadeLeft=0; activeEngine=prevEngine=0;
        character.prepare(sr);
        ambDelay.prepare(static_cast<std::size_t>(sr*.03)+8);
        ambienceActivity.prepare(sr);
        lmPole=static_cast<float>(1.0-std::exp(-1.0/(sr*.30)));
        lmUp=static_cast<float>(1.0-std::exp(-1.0/(sr*.35)));
        lmDown=static_cast<float>(1.0-std::exp(-1.0/(sr*.06)));
        lmFastPole=static_cast<float>(1.0-std::exp(-1.0/(sr*.005)));
        lmHoldDecay=static_cast<float>(std::exp(-1.0/(sr*.6)));
        limiter.prepare(sr, channels, quality==0 ? skellcore::TruePeakLimiter::Quality::Economy
                                                   : skellcore::TruePeakLimiter::Quality::Standard);
        limiter.setCeilingDb(-1.f);
        controlPole=static_cast<float>(1.0-std::exp(-1.0/(sr*.0012)));
        echoPole=static_cast<float>(1.0-std::exp(-1.0/(sr*.006)));
        dripDecay=static_cast<float>(std::exp(-1.0/(sr*.040)));
        presLowAlpha=static_cast<float>(1.0-std::exp(-2.0*3.141592653589793*1800.0/sr));
        presHighAlpha=static_cast<float>(1.0-std::exp(-2.0*3.141592653589793*std::min(5200.0,sr*.22)/sr));
        bedPole=static_cast<float>(1.0-std::exp(-1.0/(sr*.08)));
        gustPole=static_cast<float>(1.0-std::exp(-1.0/(sr*.9)));
        // Preserve the existing 48 kHz envelope response at other host rates.
        const auto ratePole=[this](double pole48) {
            return static_cast<float>(-std::expm1(std::log1p(-pole48)*48000.0/sr));
        };
        airShelfPole=static_cast<float>(1.0-std::exp(-2.0*pi*std::min(3200.0,sr*.22)/sr));
        breathHpPole=static_cast<float>(1.0-std::exp(-2.0*pi*650.0/sr));
        breathLpPole=static_cast<float>(1.0-std::exp(-2.0*pi*std::min(4800.0,sr*.22)/sr));
        voicePole=ratePole(.003);
        clarityPole=ratePole(.005);
        drrPole=ratePole(.02);
        windPole=ratePole(.004); waterAPole=ratePole(.10); waterBPole=ratePole(.012);
        trafficPole=ratePole(.012); roomPole=ratePole(.015);
        insectPole=ratePole(.3); forestPole=ratePole(.25);
        // Broadband white noise has less energy per Hz at higher host rates.
        // Compensate the low/band-limited beds, preserving the 48 kHz voicing.
        noiseRateGain=static_cast<float>(std::sqrt(sr/48000.0));
        dripThreshold=static_cast<std::uint32_t>(131072.0*48000.0/sr);
        arrivalStep=static_cast<float>(1.0/(sr*.020));
        reset();
    }
    void reset() noexcept {
        for (auto& l : direct) l.reset();
        for (auto& l : reflections) l.reset();
        diffuse.reset(); dense.reset(); hd.reset(); fadeLeft=0; limiter.reset(); throat.reset(); character.reset(); ambDelay.reset();
        lmIn=lmOut=lmInFast=lmInHold=lmOutPre=0.f; lmGain=lmTarget=1.f;
        echoGateTarget=echoGateSmoothed=0.f;
        sourceLow = {}; directLow = {}; micLow = {}; micHigh = {}; airLow={};
        airGainTarget=airGainSmoothed=1.f;
        diffuseTarget=diffuseSmoothed=getSpace(currentScene).diffuseGain*(getSpace(currentScene).isOpen?.48f:1.f);
        echoWeights=echoWeightTargets=reflectionWeights(getSpace(currentScene).scatter);
        breathLow=breathBand=0.f; effortColor=0.f;
        lastCharacterScene=-1; lateRollOff=-1.f;
        voiceEnv=0.f; sampleIndex=0;sceneMorph=1.f;
        arrivalInitialized=false; arrivalBlend=0.f;
        whisperState=whisperSeed(currentSeed);
        lastPeak=0.f; lastClarity=1.f;
        sourceGainSmoothed=outputGainSmoothed=sourceGainTarget=outputGainTarget=1.f;
        ambientGainSmoothed=ambientGainTarget=0.f;
        cutoffAlphaSmoothed=cutoffAlphaTarget=.75f;
        micAlphaSmoothed=micAlphaTarget=.7f;
        earlyGainSmoothed=earlyGainTarget=0.f;
        echoTapSmoothed={0.f,0.f,0.f};echoTapTargets=echoTapSmoothed;
        lastDrr=lastDrrTarget=0.f;
        restartAmbience();bedTarget={}; ambienceActivity.reset();
        presLow={};presHigh={};presSumLow={};presSumHigh={};presenceTarget=presenceSmoothed=0.f;
    }
    int latencySamples() const noexcept { return limiter.latencySamples(); }
    void setScene(int id) noexcept {
        id=std::clamp(id,0,static_cast<int>(spaces.size())-1);
        if(id!=currentScene) { previousScene=currentScene;currentScene=id;sceneMorph=0.f; }
    }
    // Restart every ambience generator from the current seed (noise, filters, oscillators, drips, bed
    // levels), so the next samples are identical on every call. Used by reset() and by LOCK SEED.
    void restartAmbience() noexcept {
        noiseState=currentSeed;
        bedSmoothed={}; ambientGainSmoothed=0.f;
        gustLow=windLow=waterA=waterB=trafficLow=roomLow=insLow=forestLow=0.f;
        dripPhase=dripLevel=0.f;
        hum.prepare(sr,60.0);chirpLfo.prepare(sr,9.0);insectTone.prepare(sr,720.0);drone55.prepare(sr,55.0);drone83.prepare(sr,83.0);
    }
    void setSeed(std::uint32_t seed) noexcept {
        seed=seed==0 ? 1u : seed;
        if(seed!=currentSeed) { currentSeed=seed;noiseState=seed;whisperState=whisperSeed(seed); }
    }
    float intelligibility() const noexcept { return lastClarity; }
    float directReverb() const noexcept { return lastDrr; }
    float peak() const noexcept { return lastPeak; }

    Frame processFrame(Frame input, const SceneControls& p, float wetAmount, float bypassAmount) noexcept {
        // Invalid upstream samples must not poison the throat/envelope/loudness state.
        input.left=sanitize(input.left);
        input.right=sanitize(input.right);
        const bool update=(sampleIndex % 32U)==0U;
        // The interpolated geometry is consumed only at control rate. Avoid
        // copying/morphing both scene structs for each individual audio sample.
        if(update) {
        auto space=getSpace(currentScene);
        SpaceCharacter ch=getCharacter(currentScene);
        if(sceneMorph<1.f) {
            const auto& old=getSpace(previousScene);
            const auto& oc=getCharacter(previousScene);
            const float t=sceneMorph;
            const auto morph=[t](float from,float to){return from+(to-from)*t;};
            space.widthMeters=morph(old.widthMeters,space.widthMeters);
            space.lengthMeters=morph(old.lengthMeters,space.lengthMeters);
            space.heightMeters=morph(old.heightMeters,space.heightMeters);
            space.rt60Seconds=morph(old.rt60Seconds,space.rt60Seconds);
            space.reflectionGain=morph(old.reflectionGain,space.reflectionGain);
            space.diffuseGain=morph(old.diffuseGain,space.diffuseGain);
            space.upperRollOffHz=morph(old.upperRollOffHz,space.upperRollOffHz);
            space.firstEchoMeters=morph(old.firstEchoMeters,space.firstEchoMeters);
            space.scatter=morph(old.scatter,space.scatter);
            // Character: continuous fields blend; timings/centres of an absent feature are held from the
            // previous space while its gain fades, so nothing jumps.
            ch.flutterFb=morph(oc.flutterFb,ch.flutterFb); if(ch.flutterMs<=0.f) ch.flutterMs=oc.flutterMs;
            ch.resonDb=morph(oc.resonDb,ch.resonDb); if(ch.resonHz1<=0.f){ch.resonHz1=oc.resonHz1;ch.resonHz2=oc.resonHz2;}
            ch.lowDb=morph(oc.lowDb,ch.lowDb); ch.highDb=morph(oc.highDb,ch.highDb);
            ch.preMs=morph(oc.preMs,ch.preMs); ch.mod=morph(oc.mod,ch.mod);
            ch.slapGain=morph(oc.slapGain,ch.slapGain); if(ch.slapMs<=0.f) ch.slapMs=oc.slapMs;
        }
            const float recorded=recordedEffort(p.recordedAs);
            const float gainDb=std::clamp((effortSpl(p.effort)-effortSpl(recorded))*.42f,-16.f,16.f);
            sourceGainTarget=dbGain(gainDb);
            outputGainTarget=dbGain(p.outputDb);
            ambientGainTarget=p.muteAmbience || p.ambienceDb<=-59.9f ? 0.f
                : dbGain(p.ambienceDb)*.22f;   // -4.6 dB quieter across all existing factory/user presets
            for(std::size_t i=0;i<bedTarget.size();++i) bedTarget[i]=bedWeight(static_cast<int>(i),space.ambience,p.beds[i]);
            // Presence Hold: restore the 1.8-5.2 kHz speech band that air absorption removes, more
            // at distance, and less on loud passages (so quiet consonants are what gets held up).
            const float distFactor=std::clamp(std::log10(1.f+std::max(0.f,p.distance))/2.3f,0.f,1.f);
            presenceTarget=std::clamp(p.presence,0.f,1.f)*(.50f+1.20f*distFactor);
            const float face=std::clamp(p.angle/180.f,0.f,1.f);
            const float weather=1.f + std::clamp((20.f-p.temperature)*.006f,-.15f,.15f)
                                      + std::clamp((50.f-p.humidity)*.003f,-.15f,.15f);
            airGainTarget=airTrebleGain(p.distance,p.absorption,weather);
            echoWeightTargets=reflectionWeights(space.scatter);
            const float openGain=space.isOpen?.48f:1.f;
            diffuseTarget=space.diffuseGain*openGain*roomDistanceGain(p.distance,space.isOpen);
            const float typeCut[] {19000.f,10500.f,3500.f,1600.f,4900.f,1100.f};
            const int occlusionType=std::clamp(p.occlusionType,0,5);
            const float obstruction=std::clamp(p.occlusion,0.f,1.f);
            const float highCut=std::min(
                std::clamp(space.upperRollOffHz*std::exp(-p.distance*.013f*p.absorption*weather),260.f,19000.f)*(1.f-face*.72f),
                19000.f+(typeCut[occlusionType]-19000.f)*obstruction);
            cutoffAlphaTarget=std::clamp(1.f-std::exp(-2.f*pi*highCut/static_cast<float>(sr)),0.f,1.f);
            const float micCut[] {3300.f,14500.f,10000.f,15500.f,18500.f,3900.f,2800.f,19000.f};
            micAlphaTarget=std::clamp(1.f-std::exp(-2.f*pi*micCut[std::clamp(p.micType,0,7)]/static_cast<float>(sr)),0.f,1.f);
            const float firstEcho=std::max(1.f,space.firstEchoMeters*std::clamp(p.size,.5f,2.f))*2.f/speedOfSound*static_cast<float>(sr);
            echoTapTargets[0]=std::clamp(firstEcho,1.f,static_cast<float>(sr*3.0));
            echoTapTargets[1]=std::clamp(firstEcho*1.61f+space.widthMeters*2.f/speedOfSound*static_cast<float>(sr),1.f,static_cast<float>(sr*3.1));
            echoTapTargets[2]=std::clamp(firstEcho*2.19f+space.lengthMeters/speedOfSound*static_cast<float>(sr),1.f,static_cast<float>(sr*3.2));
            const float echoDistance=space.firstEchoMeters+std::max(0.f,p.distance);
            const float echoSpl=effortSpl(p.effort)-20.f*std::log10(std::max(1.f,echoDistance));
            const float gate=std::clamp((echoSpl-4.f)/26.f,0.f,1.f);   // far echoes stay audible at normal effort
            earlyGainTarget=space.reflectionGain*gate*std::sqrt(std::clamp(p.size,.5f,2.f));
            echoGateTarget=gate*std::sqrt(std::clamp(p.size,.5f,2.f));
            if(sceneMorph<1.f || lastCharacterScene!=currentScene) {
                character.setTarget(ch);
                lastCharacterScene=sceneMorph<1.f?-1:currentScene;
            }
            lastDrrTarget=directReverbDb(space,p.distance);
            // SkellCore already caches its feedback math. Cache our own
            // high-band mapping as well when the acoustic targets are static.
            const float nextRt=space.rt60Seconds*p.size;
            if(nextRt!=lateLowRt || space.isOpen!=lateOpen || space.upperRollOffHz!=lateRollOff) {
                lateOpen=space.isOpen;lateLowRt=nextRt;lateRollOff=space.upperRollOffHz;
                lateHighRt=highBandDecay(lateLowRt,lateOpen,lateRollOff);
            }
            applyLateParams(activeEngine);
            if(fadeLeft>0) applyLateParams(prevEngine);
        }
        if(sceneMorph<1.f) sceneMorph=std::min(1.f,sceneMorph+1.f/static_cast<float>(sr*.3));
        throat.setAmount(p.throatTexture);
        const auto textured=throat.process(input.left,input.right);
        const float source=.5f*(sanitize(textured.left)+sanitize(textured.right));
        const float difference=std::clamp(p.effort-recordedEffort(p.recordedAs),-1.f,1.f);
        airGainSmoothed+=controlPole*(airGainTarget-airGainSmoothed);
        diffuseSmoothed+=echoPole*(diffuseTarget-diffuseSmoothed);
        for(std::size_t k=0;k<echoWeights.size();++k)
            echoWeights[k]+=echoPole*(echoWeightTargets[k]-echoWeights[k]);
        sourceGainSmoothed+=controlPole*(sourceGainTarget-sourceGainSmoothed);
        outputGainSmoothed+=controlPole*(outputGainTarget-outputGainSmoothed);
        ambientGainSmoothed+=controlPole*(ambientGainTarget-ambientGainSmoothed);
        cutoffAlphaSmoothed+=controlPole*(cutoffAlphaTarget-cutoffAlphaSmoothed);
        micAlphaSmoothed+=controlPole*(micAlphaTarget-micAlphaSmoothed);
        earlyGainSmoothed+=controlPole*(earlyGainTarget-earlyGainSmoothed);
        echoGateSmoothed+=controlPole*(echoGateTarget-echoGateSmoothed);
        presenceSmoothed+=controlPole*(presenceTarget-presenceSmoothed);
        const float presenceNow=presenceSmoothed*(1.f-.5f*std::clamp(voiceEnv*8.f,0.f,1.f));
        // Fractional reflection delays are smoothly moved instead of snapping
        // by up to a control block when SIZE/SPACE is automated.
        for(std::size_t k=0;k<echoTapSmoothed.size();++k)
            echoTapSmoothed[k]+=echoPole*(echoTapTargets[k]-echoTapSmoothed[k]);
        lastDrr+=drrPole*(lastDrrTarget-lastDrr);
        voiceEnv+=voicePole*(std::abs(source)-voiceEnv);
        const float tiltAlpha = std::clamp(1500.f/static_cast<float>(sr),.001f,.7f);
        sourceLow[0] += tiltAlpha*(source-sourceLow[0]);
        float shaped=source;
        // Ramp through neutral and the timbre bypass rather than switching
        // nonlinear processing at a fixed threshold. Preserve the dry body.
        const float targetColor=p.bypassEffort?0.f:difference;
        effortColor+=controlPole*(targetColor-effortColor);
        if(effortColor<-.0001f) {
            const float whisper=std::clamp(-effortColor*1.5f,0.f,.85f);
            const float white=nextNoise(whisperState);
            breathLow+=breathHpPole*(white-breathLow);
            breathBand+=breathLpPole*((white-breathLow)-breathBand);
            const float airyNoise=breathBand*noiseRateGain*voiceEnv*.36f/(1.f+3.f*std::abs(source));
            shaped=(1.f-whisper*.25f)*source+whisper*(airyNoise+sourceLow[0]*.17f);
        } else if(effortColor>.0001f) {
            const float shout=std::clamp(effortColor*1.45f,0.f,1.f);
            const float hp=source-sourceLow[0];
            const float driven=std::tanh((source+hp*.24f*shout)*(1.f+shout*1.5f))/(1.f+.4f*shout);
            shaped=source+(driven-source)*std::min(1.f,shout*4.f);
        }
        shaped=sanitize(shaped*sourceGainSmoothed);
        // Directivity and occlusion: level loss + gentle low-pass. No phase-reset jumps.
        const float facing=std::clamp(p.angle/180.f,0.f,1.f);
        const float obstruction=std::clamp(p.occlusion,0.f,1.f);
        const int type=std::clamp(p.occlusionType,0,5);
        const float alpha=cutoffAlphaSmoothed;
        const float wallGain=1.f-obstruction*(type==2 ? .62f : type==3 ? .86f : .40f);
        const float directionGain=1.f-facing*.30f;
        // In beat-aligned mode preserve a quiet on-time vocal anchor at extreme distances.
        // Without this floor late reflections can dominate completely, sounding like vocal latency.
        // Physical arrival-delay mode retains the unmodified 1/r direct gain.
        // Crossfade the aligned and physical paths rather than jumping the delay
        // cursor across hundreds of milliseconds. Initialize at the saved mode.
        const float arrivalTarget=p.removeDelay ? 0.f : 1.f;
        if(!arrivalInitialized) { arrivalBlend=arrivalTarget; arrivalInitialized=true; }
        else arrivalBlend+=std::clamp(arrivalTarget-arrivalBlend,-arrivalStep,arrivalStep);
        const float physicalGain=geometricDirectGain(p.distance);
        const float alignedGain=std::max(.02f,physicalGain);
        const float directGain=(alignedGain+(physicalGain-alignedGain)*arrivalBlend)*directionGain*wallGain;
        const float tof=p.distance*static_cast<float>(sr)/speedOfSound;
        // Reflections and diffuse field remain independent of the direct 1/r loss.
        float early[2] {};
        float nearSignal[2] {};
        float exc[2] {};
        const float in[2] {textured.left, channels == 2 ? textured.right : textured.left};
        for (int c=0;c<channels;++c) {
            const float excitation=sanitize(in[c] + (shaped-source));
            exc[c]=excitation;
            direct[c].push(excitation);
            reflections[c].push(excitation);
            float d=excitation;
            if(arrivalBlend>0.f) {
                const float delayed=direct[c].tap(tof);
                d=arrivalBlend>=1.f ? delayed : excitation+(delayed-excitation)*arrivalBlend;
            }
            // Apply the same transition to the excitation of the room field.
            exc[c]=d;
            presLow[c]+=presLowAlpha*(d-presLow[c]);
            presHigh[c]+=presHighAlpha*(d-presHigh[c]);
            directLow[c]+=alpha*(d-directLow[c]);
            airLow[c]+=airShelfPole*(directLow[c]-airLow[c]);
            const float airFiltered=airLow[c]+(directLow[c]-airLow[c])*airGainSmoothed;
            d=(airFiltered+(presHigh[c]-presLow[c])*presenceNow)*directGain;
            nearSignal[c]=sanitize(d);
            // 3 sparse scene taps. Distance of reflection objects, not the source distance.
            // Canyon tap is intentionally very late, box-room taps follow dimensions.
            const auto echoAt=[&](float offset) noexcept {
                return reflections[c].tap(echoTapSmoothed[0]+offset)*echoWeights[0]
                     + reflections[c].tap(echoTapSmoothed[1]+offset)*echoWeights[1]
                     + reflections[c].tap(echoTapSmoothed[2]+offset)*echoWeights[2];
            };
            float echo=arrivalBlend>=1.f ? echoAt(tof) : echoAt(0.f);
            if(arrivalBlend>0.f && arrivalBlend<1.f) echo+=(echoAt(tof)-echo)*arrivalBlend;
            early[c]=echo*earlyGainSmoothed;
            direct[c].advance(); reflections[c].advance();
        }
        // Shared 4-line SkellCore FDN, used as the first live diffusion stage.
        const auto late = lateField(arrivalBlend==0.f ? shaped : .5f*(exc[0]+exc[channels-1]),p);
        const float generatedAmbience=makeAmbience(p);
        const float lateGain=diffuseSmoothed;
        const float voiceBoost=1.f;
        const float diffuseL=late[0]*lateGain;
        const float diffuseR=late[1]*lateGain;
        const auto room=character.process(exc[0],channels==2?exc[1]:exc[0],early[0],channels==2?early[1]:early[0],
                                          diffuseL,diffuseR,earlyGainSmoothed,echoGateSmoothed);
        float voiceL=nearSignal[0]*voiceBoost+room.left;
        float voiceR=channels==2 ? nearSignal[1]*voiceBoost+room.right : voiceL;
        // Presence Hold also lifts the 1.8-5.2 kHz speech band of the whole voice + room field, so it
        // still works at distance where the reverberant field dominates the direct path.
        presSumLow[0]+=presLowAlpha*(voiceL-presSumLow[0]);presSumHigh[0]+=presHighAlpha*(voiceL-presSumHigh[0]);
        presSumLow[1]+=presLowAlpha*(voiceR-presSumLow[1]);presSumHigh[1]+=presHighAlpha*(voiceR-presSumHigh[1]);
        voiceL+=(presSumHigh[0]-presSumLow[0])*presenceNow*.6f;
        voiceR+=(presSumHigh[1]-presSumLow[1])*presenceNow*.6f;
        // Loudness match: keep the processed voice + room field at the level of the dry input so
        // distance, effort and long tails change the perspective, not the loudness (and far whispers
        // stay audible). Ambience is excluded. Gain is held while the input is silent.
        {
            const float inPow=channels==2 ? .5f*(input.left*input.left+input.right*input.right) : input.left*input.left;
            lmIn+=lmPole*(inPow-lmIn);
            lmOut+=lmPole*(.5f*(voiceL*voiceL+voiceR*voiceR)-lmOut);
            if(update) {
                if(p.levelMatch<=.001f) lmTarget=1.f;
                else if(lmIn>1.0e-9f)
                    lmTarget=std::clamp(std::pow(std::clamp((lmIn+1.0e-12f)/(lmOut+1.0e-12f),1.0e-8f,1.0e8f),.5f*std::clamp(p.levelMatch,0.f,1.f)),.02f,1000.f);
            }
            lmGain+=(lmTarget>lmGain ? lmUp : lmDown)*(lmTarget-lmGain);
            // Fast ceiling: the slow estimate above lags an abrupt path change (distance/effort/scene
            // jump) and would apply the old, large gain to a suddenly louder path. Cap the applied gain so
            // the output stays near the peak-held recent input level. The input level is peak-held with a
            // release slower than any RT60 decay, so reverb tails are never gated.
            lmInFast+=lmFastPole*(inPow-lmInFast);
            lmInHold=std::max(lmInFast,lmInHold*lmHoldDecay);
            lmOutPre+=lmFastPole*(.5f*(voiceL*voiceL+voiceR*voiceR)-lmOutPre);
            float applied=lmGain;
            if(p.levelMatch>.001f && lmInHold>1.0e-9f)
                applied=std::min(lmGain,std::sqrt(lmInHold/(lmOutPre+1.0e-12f)));
            voiceL*=applied; voiceR*=applied;
        }
        const float inputPeak=std::max(std::abs(input.left),std::abs(input.right));
        const float roomPeak=std::max(std::abs(voiceL),std::abs(voiceR));
        const float ambient=generatedAmbience*ambienceActivity.next(p.autoAmbience,inputPeak,roomPeak);
        // Decorrelate the (mono) ambience bed into the right channel with a short delay.
        ambDelay.push(ambient);
        const float ambientR=ambDelay.tap(static_cast<float>(sr*.0127));
        ambDelay.advance();
        const float wetL=voiceL+ambient;
        const float wetR=channels==2 ? voiceR+ambientR : wetL;
        // Stereo width applies to the reverberant field, not to the direct speech.
        const float mid=.5f*(wetL+wetR);
        const float patternWidth=p.micStereo==0 ? 0.f : p.micStereo==2 ? 1.3f : p.micStereo==3 ? 1.6f : 1.f;
        const float side=.5f*(wetL-wetR)*std::clamp(p.width*patternWidth,0.f,2.f);
        float output[2] {mid+side,mid-side};
        for (int c=0;c<channels;++c) {
            // Device coloration as one-pole response and input-stage soft clip.
            const int mic=std::clamp(p.micType,0,7);
            micLow[c] += micAlphaSmoothed*(output[c]-micLow[c]);
            output[c]=micLow[c];
            if (mic==0 || mic==5 || mic==6) output[c]=std::tanh(output[c]*1.15f);
            const float clean=c==0 ? input.left:input.right;
            // Blend inside the effect, and ramp to latency-matched original on bypass.
            const float active=clean+(output[c]-clean)*std::clamp(wetAmount,0.f,1.f);
            output[c]=active+(clean-active)*std::clamp(bypassAmount,0.f,1.f);
            if(p.delta) output[c]-=clean;
            output[c]=sanitize(output[c]*outputGainSmoothed);
        }
        float limited[2] {};
        limiter.processFrame(output,limited,channels);
        // Ceiling guard. The SkellCore limiter's release can start while a louder sample is still in its
        // lookahead delay, so extreme material overshoots the ceiling by up to ~1.4 dB (measured). Clamp the
        // rare overshoot so output never exceeds the -1 dBFS sample ceiling; the limiter does the real work.
        for(int c=0;c<channels;++c) limited[c]=std::clamp(limited[c],-kCeilingLin,kCeilingLin);
        lastPeak=std::max(lastPeak,std::max(std::abs(limited[0]),std::abs(limited[channels-1])));
        const float clear=std::clamp((lastDrr+22.f)/45.f - std::abs(ambient)*3.f, 0.f,1.f);
        lastClarity+=clarityPole*(clear-lastClarity);
        ++sampleIndex;
        return {limited[0],channels==2 ? limited[1]:limited[0]};
    }
    // Per-space tail decay for the 8/16-line engines: the low band follows the space's RT60; the 4 kHz band is
    // derived from the same absorption the 4-line engine's damping filter applies (so Dense/HD keep each space's
    // character), then darkened or brightened by the space's own upper roll-off (Cellar/Cave darker, Field brighter).
    static float highBandDecay(float lowRt,bool open,float rollOffHz) noexcept {
        const float lossDb=open ? 5.1f : 1.69f;   // damping filter loss at 4 kHz per loop pass (.71 / .48)
        float hi=1.f/(1.f/std::max(.15f,lowRt)+lossDb/(60.f*.037f));
        hi*=std::clamp(std::pow(std::max(1000.f,rollOffHz)/6000.f,.6f),.6f,1.3f);
        return std::clamp(hi,.05f,std::max(.15f,lowRt));
    }
    void applyLateParams(int engine) noexcept {
        if(engine==1) dense.setParameters(lateLowRt,lateHighRt,1.f);
        else if(engine==2) hd.setParameters(lateLowRt,lateHighRt,1.f);
        else diffuse.setParameters(lateLowRt,lateOpen ? .71f:.48f,1.f);
    }
    std::array<float,2> runEngine(int engine,float x) noexcept {
        if(engine==1) return dense.processFrame(x,x);
        if(engine==2) return hd.processFrame(x,x);
        return diffuse.processFrame(x,x);
    }
    void resetEngine(int engine) noexcept { if(engine==1) dense.reset(); else if(engine==2) hd.reset(); else diffuse.reset(); }
    // Selects the late-field engine; a change crossfades over ~80 ms (the new engine starts from silence).
    std::array<float,2> lateField(float x,const SceneControls& p) noexcept {
        const int target=std::clamp(p.reverbEngine,0,2);
        if(target!=activeEngine && fadeLeft==0) {
            prevEngine=activeEngine; activeEngine=target; fadeLeft=fadeLen;
            // Inactive engines are already cleared by reset() or at the end of their last fade.
            applyLateParams(activeEngine);
        }
        auto out=runEngine(activeEngine,x);
        if(fadeLeft>0) {
            const auto old=runEngine(prevEngine,x);
            const float w=static_cast<float>(fadeLeft)/static_cast<float>(fadeLen);
            out[0]=out[0]*(1.f-w)+old[0]*w; out[1]=out[1]*(1.f-w)+old[1]*w;
            if(--fadeLeft==0) resetEngine(prevEngine);
        }
        return out;
    }
private:
    static std::uint32_t whisperSeed(std::uint32_t seed) noexcept {
        const auto mixed=seed^0xa511e9b3u;
        return mixed==0 ? 1u : mixed;
    }
    static float nextNoise(std::uint32_t& state) noexcept {
        state ^= state<<13; state ^= state>>17; state ^= state<<5;
        return static_cast<float>((state>>8) * (2.0/16777216.0) - 1.0);
    }
    static bool nativeBed(AmbienceKind kind,int index) noexcept {
        switch(kind) {
            case AmbienceKind::Wind: return index==0;
            case AmbienceKind::Water: return index==1 || index==2;
            case AmbienceKind::Traffic: return index==3;
            case AmbienceKind::Room: return index==4;
            case AmbienceKind::Insects: return index==5;
            case AmbienceKind::Forest: return index==6;
            case AmbienceKind::Drone: return index==7;
        }
        return false;
    }
    // Bed index: 0 wind, 1 water flow, 2 drips, 3 traffic, 4 room tone, 5 insects, 6 forest, 7 drone.
    // Trim in dB, -20 == scene default. Beds native to the scene play at the trimmed level; any other
    // bed is added progressively as its trim rises above the default.
    static float bedWeight(int index,AmbienceKind kind,float levelDb) noexcept {
        if(levelDb<=-59.9f) return 0.f;
        const float rel=std::clamp(levelDb+20.f,-40.f,32.f);
        if(nativeBed(kind,index)) return dbGain(std::min(rel,12.f));
        return rel>0.f ? std::clamp(rel/32.f,0.f,1.f) : 0.f;
    }
    float makeAmbience(const SceneControls& p) noexcept {
        // One noise draw per sample keeps renders repeatable even while beds are idle or muted.
        const float n=nextNoise(noiseState);
        for(std::size_t i=0;i<bedSmoothed.size();++i) bedSmoothed[i]+=bedPole*(bedTarget[i]-bedSmoothed[i]);
        gustLow+=gustPole*(n-gustLow);
        const float gust=std::clamp(1.f+320.f*gustLow*noiseRateGain,.3f,1.7f);
        windLow+=windPole*(n-windLow);
        const float wind=windLow*8.f*noiseRateGain;
        const float twoPi=2.f*pi;
        const auto active=[this](std::size_t i){return bedSmoothed[i]>1.0e-5f;};
        float sum=0.f;
        if(active(0)) sum+=bedSmoothed[0]*wind*.71f*gust;
        if(active(1)) {
            waterA+=waterAPole*(n-waterA); waterB+=waterBPole*(n-waterB);
            sum+=bedSmoothed[1]*(waterA-waterB)*1.56f*noiseRateGain*(.7f+.3f*gust);
        }
        if(active(2)) {
            // Procedural drips: PRNG-triggered (~1.5/s), decaying resonator, bounded tail.
            // Rotate the original low 15 bits into the high bits. At 48 kHz
            // this selects exactly the old event set; at other rates it scales
            // probability per sample to retain approximately 1.46 events/sec.
            const auto eventBits=(noiseState<<17)|(noiseState>>15);
            if(eventBits<dripThreshold && dripLevel<.004f) {
                dripLevel=.22f;dripPhase=0.f;
                dripHz=(noiseState & 0x10000u) ? 1517.f:1129.f;
            }
            float drip=0.f;
            if(dripLevel>1.e-5f) {
                dripPhase+=twoPi*dripHz/static_cast<float>(sr);
                if(dripPhase>twoPi)dripPhase-=twoPi;
                drip=std::sin(dripPhase)*dripLevel;
                dripLevel*=dripDecay;
            }
            sum+=bedSmoothed[2]*drip*.55f;
        }
        if(active(3)) { trafficLow+=trafficPole*(n-trafficLow); sum+=bedSmoothed[3]*trafficLow*3.6f*noiseRateGain*(.5f+.5f*gust); }
        if(active(4)) {
            roomLow+=roomPole*(n-roomLow);
            sum+=2.5f*bedSmoothed[4]*(n*.08f+roomLow*8.f*.13f*noiseRateGain+hum.next()*.012f);
        }
        if(active(5)) {
            insLow+=insectPole*(n-insLow);
            const float chirp=std::max(0.f,chirpLfo.next());
            sum+=1.9f*bedSmoothed[5]*((n-insLow)*.10f*(.3f+.7f*chirp)+insectTone.next()*.02f*chirp);
        }
        if(active(6)) {
            forestLow+=forestPole*(n-forestLow);
            sum+=1.57f*bedSmoothed[6]*(wind*.45f*gust+(n-forestLow)*.07f*std::clamp(gust-.6f,0.f,1.2f));
        }
        if(active(7)) sum+=2.76f*bedSmoothed[7]*(drone55.next()*.05f+drone83.next()*.03f+wind*.25f);
        const float duck=p.ambienceDuck ? 1.f-.45f*std::clamp(voiceEnv*6.f,0.f,1.f) : 1.f;
        return sanitize(sum*ambientGainSmoothed*duck);
    }
    double sr=48000.; int channels=2, currentScene=5;
    std::array<DelayLine,2> direct, reflections;
    ThroatTexture throat;
    skellcore::FDNReverb diffuse;
    afar::BandFDN<8> dense;
    afar::BandFDN<16> hd;
    int activeEngine=0, prevEngine=0, fadeLen=3840, fadeLeft=0;
    float lateLowRt=2.5f,lateHighRt=1.2f,lateRollOff=-1.f;
    int lastCharacterScene=-1;
    float airShelfPole=.3f,airGainTarget=1.f,airGainSmoothed=1.f;
    float diffuseTarget=0.f,diffuseSmoothed=0.f;
    float breathHpPole=.08f,breathLpPole=.45f,breathLow=0.f,breathBand=0.f,effortColor=0.f;
    std::array<float,2> airLow{};
    std::array<float,3> echoWeights{},echoWeightTargets{};
    bool lateOpen=false;
    skellcore::TruePeakLimiter limiter;
    static constexpr float kCeilingLin=.8912509f; // -1 dBFS, matches limiter.setCeilingDb(-1.f)
    std::array<float,2> sourceLow {}, directLow {}, micLow {}, micHigh {};
    std::uint32_t noiseState=0x98712341u,currentSeed=0x98712341u,whisperState=0x98712341u;
    std::uint32_t dripThreshold=131072u;
    float arrivalBlend=0.f,arrivalStep=1.f/960.f;
    bool arrivalInitialized=false;
    std::uint64_t sampleIndex=0;
    int previousScene=5;float sceneMorph=1.f;
    float voiceEnv=0.f, lastPeak=0.f, lastDrr=0.f, lastClarity=1.f;
    float voicePole=.003f, clarityPole=.005f, drrPole=.02f;
    float sourceGainTarget=1.f,sourceGainSmoothed=1.f;
    float outputGainTarget=1.f,outputGainSmoothed=1.f;
    float ambientGainTarget=0.f,ambientGainSmoothed=0.f;
    float cutoffAlphaTarget=.75f,cutoffAlphaSmoothed=.75f;
    float micAlphaTarget=.7f,micAlphaSmoothed=.7f;
    float earlyGainTarget=0.f,earlyGainSmoothed=0.f,lastDrrTarget=0.f;
    std::array<float,3> echoTapTargets{},echoTapSmoothed{};
    float controlPole=.017f,echoPole=.003f,dripDecay=.9995f;
    float dripPhase=0.f,dripLevel=0.f,dripHz=1200.f;
    RoomCharacter character;
    DelayLine ambDelay;
    AmbienceActivity ambienceActivity;
    float echoGateTarget=0.f,echoGateSmoothed=0.f;
    float lmInFast=0.f,lmInHold=0.f,lmOutPre=0.f,lmFastPole=.004f,lmHoldDecay=.9999f;
    float lmIn=0.f,lmOut=0.f,lmGain=1.f,lmTarget=1.f,lmPole=.0001f,lmUp=.0001f,lmDown=.0005f;
    std::array<float,2> presLow {}, presHigh {}, presSumLow {}, presSumHigh {};
    float presLowAlpha=.2f,presHighAlpha=.5f,presenceTarget=0.f,presenceSmoothed=0.f;
    std::array<float,8> bedTarget {}, bedSmoothed {};
    float bedPole=.0004f,gustPole=.0001f,gustLow=0.f,windLow=0.f,waterA=0.f,waterB=0.f,trafficLow=0.f,roomLow=0.f,insLow=0.f,forestLow=0.f;
    float windPole=.004f,waterAPole=.10f,waterBPole=.012f,trafficPole=.012f,roomPole=.015f;
    float insectPole=.3f,forestPole=.25f,noiseRateGain=1.f;
    SineOsc hum,chirpLfo,insectTone,drone55,drone83;
};
} // namespace afar
