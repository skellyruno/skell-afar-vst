// Actual Skell Afar JUCE editor; no mockup or audio-interface dependency.
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include "../Source/ui/SceneView.h"
#include <SkellCore/HeadlessUIRenderer.h>
#include "../Source/ui/GraveyardEmblem.h"
#include <cstdio>

// Inspect the actual emblem child of the real editor, not a second renderer.
static afar::ui::GraveyardEmblem* findEmblem(juce::Component& c) {
    if(auto* e=dynamic_cast<afar::ui::GraveyardEmblem*>(&c))return e;
    for(int i=0;i<c.getNumChildComponents();++i)
        if(auto* e=findEmblem(*c.getChildComponent(i)))return e;
    return nullptr;
}
static bool captureEmblem(SkellAfarAudioProcessorEditor& editor,SkellAfarAudioProcessor& processor,const juce::File& path) {
    using E=afar::ui::GraveyardEmblem;
    auto* e=findEmblem(editor);if(!e)return false;
    if(path.createDirectory().failed())return false;
    editor.setSize(1100,700);
    const auto before=processor.parameters.copyState();
    const auto near=E::poseAt(0.),far=E::poseAt(4.5),loop=E::poseAt(E::loopSeconds);
    if(near.depth!=0.f||far.depth!=1.f||loop.depth!=near.depth||loop.turn!=near.turn||E::poseAt(2.).turn<3.f||E::poseAt(7.).turn!=0.f)return false;
    juce::Image first,last;
    for(int i=0;i<=90;++i) {
        e->setElapsedSeconds(i*.1);
        auto img=e->createComponentSnapshot(e->getLocalBounds(),true,3.f);
        if(i==0)first=img;
        if(i==90)last=img;
        if(!skellcore::ui::headless::writePng(img,path.getChildFile("frame-"+juce::String(i).paddedLeft('0',3)+".png")))return false;
    }
    const auto differs=[](const juce::Image& a,const juce::Image& b){
        for(int y=0;y<a.getHeight();++y)for(int x=0;x<a.getWidth();++x)if(a.getPixelAt(x,y)!=b.getPixelAt(x,y))return true;
        return false;
    };
    if(differs(first,last))return false;
    e->setElapsedSeconds(4.5);
    if(!differs(first,e->createComponentSnapshot(e->getLocalBounds(),true,3.f)))return false;
    for(int i=0;i<3;++i){
        e->setElapsedSeconds(i*2.25);
        if(!skellcore::ui::headless::writePng(editor.createComponentSnapshot(editor.getLocalBounds(),true),path.getChildFile("editor-"+juce::String(i)+".png")))return false;
    }
    // Clock pause/resume is bounded and does not alter any processor parameter.
    e->setElapsedSeconds(0.);e->suspend();e->tick(10.);e->tick(10.1);e->suspend();e->tick(100.);
    e->setElapsedSeconds(0.);e->suspend();
    return before.isEquivalentTo(processor.parameters.copyState());
}

// Real processor, not SceneDSP alone: host state, legacy migration, PDC and reinitialisation.
static bool verifyProcessorContract() {
    SkellAfarAudioProcessor source, restored;
    const auto set=[](SkellAfarAudioProcessor& p,const char* id,float value) {
        if(auto* par=p.parameters.getParameter(id)) par->setValueNotifyingHost(par->convertTo0to1(value));
    };
    if(source.parameters.getRawParameterValue("autoAmbience")->load()!=1.f) return false;
    set(source,"space",12.f);set(source,"distance",48.f);set(source,"size",1.7f);
    set(source,"reverbEngine",2.f);set(source,"power",0.f);
    source.editorState.setProperty("scale",1.25,nullptr);
    juce::MemoryBlock state;source.getStateInformation(state);
    restored.setStateInformation(state.getData(),static_cast<int>(state.getSize()));
    for(auto* parameter:source.getParameters()) {
        const auto* ranged=dynamic_cast<const juce::RangedAudioParameter*>(parameter);
        if(!ranged)return false;
        const auto* other=restored.parameters.getParameter(ranged->getParameterID());
        if(!other||std::abs(parameter->getValue()-other->getValue())>1.e-5f)return false;
    }
    if(static_cast<double>(restored.editorState.getProperty("scale"))!=1.25)return false;
    auto legacy=source.parameters.copyState();
    legacy.removeChild(legacy.getChildWithProperty("id","autoAmbience"),nullptr);
    restored.restoreParameterState(legacy);
    if(restored.parameters.getRawParameterValue("autoAmbience")->load()!=0.f)return false;
    restored.setStateInformation(state.getData(),static_cast<int>(state.getSize()));
    if(restored.parameters.getRawParameterValue("autoAmbience")->load()!=1.f || restored.getTailLengthSeconds()<13.6)return false;
    juce::MidiBuffer midi;
    for(int rate:{44100,48000,96000,192000})for(int inputs:{1,2})for(int outputs:{1,2}) {
        if(inputs>outputs)continue;
        juce::AudioProcessor::BusesLayout layout;
        layout.inputBuses.add(inputs==1?juce::AudioChannelSet::mono():juce::AudioChannelSet::stereo());
        layout.outputBuses.add(outputs==1?juce::AudioChannelSet::mono():juce::AudioChannelSet::stereo());
        if(!restored.setBusesLayout(layout))return false;
        restored.prepareToPlay(rate,512);
        const int latency=restored.getLatencySamples();
        if(latency!=std::max(48,static_cast<int>(rate*.003)))return false;
        int offset=0;
        for(int block:{0,1,31,127,512,257,512}) {
            juce::AudioBuffer<float> buffer(outputs,block);buffer.clear();
            if(offset==0&&block>0){buffer.setSample(0,0,.125f);if(inputs==2)buffer.setSample(1,0,-.0625f);}
            const auto sequence=restored.meterBlockSequence.load();
            restored.processBlock(buffer,midi);
            if(restored.meterBlockSequence.load()!=sequence+static_cast<std::uint32_t>(block>0))return false;
            for(int ch=0;ch<outputs;++ch)for(int i=0;i<block;++i) {
                const float expected=offset+i==latency?(ch==1&&inputs==2?-.0625f:.125f):0.f;
                if(!std::isfinite(buffer.getSample(ch,i))||std::abs(buffer.getSample(ch,i)-expected)>1.e-6f)return false;
            }
            offset+=block;
        }
        restored.releaseResources();
    }
    std::puts("PASS: native processor state, legacy ambience, 12 bus/rate layouts, variable blocks and PDC");
    return true;
}

// Real scene component with no processBlock calls: drag/automation writes APVTS,
// and the stage must render that value instead of the unchanged audio meter.
static bool verifyIdleSceneFeedback() {
    SkellAfarAudioProcessor processor;
    afar::ui::SceneView view(processor);
    view.setSize(540, 340);
    auto* distance=processor.parameters.getParameter("distance");
    if(!distance)return false;
    const float old=distance->getValue();
    const auto initial=view.createComponentSnapshot(view.getLocalBounds(),true);
    distance->setValueNotifyingHost(distance->convertTo0to1(48.f));
    const auto updated=view.createComponentSnapshot(view.getLocalBounds(),true);
    distance->setValueNotifyingHost(old);
    const auto restored=view.createComponentSnapshot(view.getLocalBounds(),true);
    if(!initial.isValid()||!updated.isValid()||!restored.isValid())return false;
    bool changed=false;
    for(int y=0;y<initial.getHeight();++y)for(int x=0;x<initial.getWidth();++x) {
        const auto first=initial.getPixelAt(x,y);
        changed=changed||first!=updated.getPixelAt(x,y);
        if(first!=restored.getPixelAt(x,y))return false;
    }
    return changed && processor.meterBlockSequence.load()==0;
}

int main(int argc,char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    if(!verifyProcessorContract()) {std::fputs("Afar native processor contract FAILED\n",stderr);return 4;}
    if(argc>1&&juce::String(argv[1])=="--processor-only")return 0;
    if(!verifyIdleSceneFeedback()) {std::fputs("Afar idle scene feedback FAILED\n",stderr);return 5;}
    std::puts("PASS: real scene follows APVTS distance with zero host callbacks");
    if(argc>1&&juce::String(argv[1])=="--idle-feedback-only")return 0;
    const auto path = juce::File::getCurrentWorkingDirectory().getChildFile(
        argc >= 3 && juce::String(argv[1])=="--output"
            ? juce::String::fromUTF8(argv[2]) : "ui-tour-screenshots");
    // Real look-and-feel layout and scene-browser notification regression.
    afar::ui::AfarLookAndFeel menuTheme;
    int menuW=0,menuH=0;
    menuTheme.getIdealPopupMenuItemSize("BEAT ALIGNED / ARRIVAL",false,0,menuW,menuH);
    if(menuW<124||menuH<27||menuTheme.getPopupMenuFont().getHeight()<13.f) return 2;
    afar::ui::SpaceBrowser browser;
    browser.setBounds(0,0,280,568);
    int browserChanges=0;
    browser.onSelect=[&](int){++browserChanges;};
    browser.setSelectedSpace(5);browser.setSelectedSpace(12);browser.setSelectedSpace(5);
    if(browserChanges!=0) {std::fprintf(stderr,"Programmatic browser selection notified host\n");return 3;}
    std::puts("Afar popup sizing and browser sync: PASS");
    SkellAfarAudioProcessor processor;
    processor.prepareToPlay(48000.,512);
    SkellAfarAudioProcessorEditor editor(processor);
    editor.dismissTourForScreenshot();
    skellcore::ui::headless::Options options;
    options.project = "Skell Afar real editor guided tutorial";
    options.scenes = {
        {"compact-normal",825,525,0,0,false},
        {"compact-tour",825,525,0,1,false},
        {"default-normal",1100,700,0,0,false},
        {"default-tour",1100,700,0,1,false},
        {"large-normal",1650,1050,0,0,false},
        {"large-tour",1650,1050,0,1,false}
    };
    int tourFailures = 0;
    options.configure = [&](const skellcore::ui::headless::Scene& scene) {
        editor.dismissTourForScreenshot();
        if(scene.mode==1 && !editor.replayTourForScreenshot()) {
            std::fprintf(stderr,"Skell Afar tour did not start on real editor\\n");
            ++tourFailures;
        }
    };
    options.mustDiffer = {
        {"compact-normal","compact-tour"},
        {"default-normal","default-tour"},
        {"large-normal","large-tour"}
    };
    const auto report = skellcore::ui::headless::render(editor,path,options);
    for (const auto& err : report.errors)
        std::fprintf(stderr,"Skell Afar UI: %s\\n",err.toRawUTF8());
    editor.dismissTourForScreenshot();
    const bool emblemPassed=captureEmblem(editor,processor,path.getChildFile("emblem"));
    std::fprintf(stderr,"Afar emblem phase/state/capture test: %s\n",emblemPassed?"PASS":"FAIL");
    processor.releaseResources();

    // Capture the actual SIMPLE editor too. The editor reads this persisted
    // state on construction; no mock, frozen PNG, or UI-only fake mode.
    SkellAfarAudioProcessor simpleProcessor;
    simpleProcessor.editorState.setProperty("simple", true, nullptr);
    simpleProcessor.prepareToPlay(48000.,512);
    SkellAfarAudioProcessorEditor simpleEditor(simpleProcessor);
    simpleEditor.dismissTourForScreenshot();
    skellcore::ui::headless::Options simpleOptions;
    simpleOptions.project = "Skell Afar real editor Simple mode";
    simpleOptions.scenes = {
        {"compact-simple",825,525,0,0,false},
        {"default-simple",1100,700,0,0,false},
        {"large-simple",1650,1050,0,0,false}
    };
    const auto simpleReport = skellcore::ui::headless::render(
        simpleEditor,path.getChildFile("simple-mode"),simpleOptions);
    for (const auto& err : simpleReport.errors)
        std::fprintf(stderr,"Skell Afar Simple UI: %s\\n",err.toRawUTF8());
    simpleEditor.dismissTourForScreenshot();
    simpleProcessor.releaseResources();
    return report.passed() && report.captured==6 && tourFailures==0
        && simpleReport.passed() && simpleReport.captured==3 && emblemPassed ? 0 : 1;
}
