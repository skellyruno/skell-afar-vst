#pragma once
#include "SceneView.h"

namespace afar::ui {
// Visual-only logo. Same procedural graveyard and skeletal rig as SceneView;
// no processor reference, no host automation, no transport dependency.
class GraveyardEmblem final : public juce::Component {
public:
    static constexpr double loopSeconds=9.0;
    struct Pose {float depth,turn,phase,walk;};
    static Pose poseAt(double seconds) noexcept {
        const float t=static_cast<float>(std::fmod(std::max(0.0,seconds),loopSeconds));
        const auto ease=[](float u){u=std::clamp(u,0.f,1.f);return u*u*(3.f-2.f*u);};
        // Turn at each endpoint; walk away rear-first, then return facing us.
        if(t<.6f) return {0.f,pi*ease(t/.6f),0.f,0.f};
        if(t<4.5f) {const float u=(t-.6f)/3.9f,d=ease(u);return {d,pi,8.f*pi*d,std::clamp(4.f*std::sin(pi*u),0.f,1.f)};}
        if(t<5.1f) return {1.f,pi*(1.f-ease((t-4.5f)/.6f)),0.f,0.f};
        const float u=(t-5.1f)/3.9f,d=ease(u);
        return {1.f-d,0.f,8.f*pi*d,std::clamp(4.f*std::sin(pi*u),0.f,1.f)};
    }
    GraveyardEmblem() {
        setName("AFAR_GRAVEYARD_EMBLEM");
        setInterceptsMouseClicks(false,false);
        setWantsKeyboardFocus(false);
    }
    void setElapsedSeconds(double seconds) {
        elapsed=std::fmod(std::max(0.0,seconds),loopSeconds);
        repaint();
    }
    void tick(double now) {
        if(lastTick>=0.0) setElapsedSeconds(elapsed+std::clamp(now-lastTick,0.0,.25));
        lastTick=now;
    }
    void suspend() noexcept {lastTick=-1.0;}
    void paint(juce::Graphics& g) override {
        const auto b=getLocalBounds().toFloat().reduced(1.f);
        if(b.isEmpty()) return;
        const auto art=b.reduced(2.f);
        g.setColour(juce::Colours::black.withAlpha(.65f));g.fillRoundedRectangle(b.translated(0.f,1.f),6.f);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff59675e),b.getX(),b.getY(),juce::Colour(0xff0b100d),b.getRight(),b.getBottom(),false));
        g.fillRoundedRectangle(b,6.f);
        {
            juce::Graphics::ScopedSaveState save(g);
            juce::Path clip;clip.addRoundedRectangle(art,4.f);g.reduceClipRegion(clip);
            g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
            g.drawImage(backdrop(),art);
            // Render at stage-like coordinates so bone widths and joints scale together.
            g.addTransform(juce::AffineTransform::scale(art.getWidth()/220.f,art.getHeight()/220.f).translated(art.getX(),art.getY()));
            const auto p=poseAt(elapsed);
            const float foot=205.f-100.f*p.depth;
            const float scale=1.42f-1.12f*p.depth;
            // A quiet halo keeps the ivory silhouette readable against the stones.
            glow(g,110.f,foot-50.f*scale,40.f*scale,Theme::green,.45f);
            SceneView::drawSkeleton(g,110.f,foot,scale,p.turn,p.phase,p.walk,.28f,0.f,0.f);
        }
        g.setColour(Theme::green.withAlpha(.42f));g.drawRoundedRectangle(art,4.f,.7f);
    }
private:
    static const juce::Image& backdrop() {
        static const auto image=[] {
            juce::Image result(juce::Image::RGB,220,220,true);
            juce::Graphics g(result);drawBackdrop(g,5,220.f,220.f);
            return result;
        }();
        return image;
    }
    double elapsed=0.0,lastTick=-1.0;
};
}
