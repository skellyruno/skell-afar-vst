#pragma once
#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <cstdint>
#include "dsp/SceneDSP.h"
#include "dsp/WalkMotion.h"

class SkellAfarAudioProcessor final : public juce::AudioProcessor {
public:
    SkellAfarAudioProcessor();
    ~SkellAfarAudioProcessor() override = default;
    void prepareToPlay(double sampleRate,int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void processBlock(juce::AudioBuffer<float>&,juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override {return true;}
    const juce::String getName() const override {return "Skell-Afar";}
    bool acceptsMidi() const override {return false;}
    bool producesMidi() const override {return false;}
    bool isMidiEffect() const override {return false;}
    // Largest factory RT60 is 6.8 s at 2x size, plus propagation/echo and ambience release.
    double getTailLengthSeconds() const override {return 19.0;}
    int getNumPrograms() override {return 1;}
    int getCurrentProgram() override {return 0;}
    void setCurrentProgram(int) override {}
    // VST3 Program 000 must have a non-empty display name (pluginval Scan Programs).
    const juce::String getProgramName(int index) override {return index==0 ? "Default" : juce::String {};}
    void changeProgramName(int,const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*,int) override;
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void restoreParameterState(juce::ValueTree state);
    juce::AudioProcessorValueTreeState parameters;
    // Non-automatable editor state and future custom scene documents.
    juce::ValueTree editorState {"EditorState"};
    std::atomic<float> meterPeak {0.f}, meterClarity {0.8f}, meterDrr {0.f};
    std::atomic<float> meterDistance {3.f}, meterEffort {.5f};
    // Non-serialized display heartbeat. Incremented once at the end of each non-empty callback.
    static_assert(std::atomic<std::uint32_t>::is_always_lock_free);
    std::atomic<std::uint32_t> meterBlockSequence {0};
private:
    float get(const char* key) const noexcept { return parameters.getRawParameterValue(key)->load(); }
    afar::SceneDSP engine;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> effortSmooth, mixSmooth, bypassSmooth;
    // The distance parameter is logarithmic; smoothing in metres produces a harsh
    // near-field sweep. Multiplicative smoothing tracks musical distance instead.
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> distanceSmooth;
    afar::WalkMotion walkMotion;
    double sampleRateHz=48000.;
    int lastScene=-1;
    bool wasPlaying=false;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SkellAfarAudioProcessor)
};
