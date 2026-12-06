// Actual Skell Afar JUCE editor; no mockup or audio-interface dependency.
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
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

int main(int argc,char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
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
