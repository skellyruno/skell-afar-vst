cmake_minimum_required(VERSION 3.22)
project(SkellAfar VERSION 0.6.0 LANGUAGES C CXX)

include(FetchContent)
set(SKELLCORE_REV "30e8c759c1703834df64cc060fa7f09470032599" CACHE STRING "Immutable SkellCore template revision")
option(SKELL_AFAR_BUILD_HEADLESS_TESTS "Build physics and scene metadata tests" ON)
set(SKELL_AFAR_REAL_SKELLCORE_DIR "" CACHE PATH "Optional: local SkellCore folder for real-core headless DSP tests")
option(SKELL_AFAR_HEADLESS_ONLY "Only run standalone C++ tests, without JUCE" OFF)
option(SKELL_AFAR_CUBIC_PROPAGATION "Experimental cubic propagation/reflection interpolation" OFF)
if(SKELL_AFAR_CUBIC_PROPAGATION)
  add_compile_definitions(SKELL_AFAR_WITH_CUBIC_PROPAGATION=1)
endif()
if(SKELL_AFAR_BUILD_HEADLESS_TESTS)
  enable_testing()
  add_executable(SkellAfarSceneIdleFeedback tests/test_scene_idle_feedback.cpp)
  target_compile_features(SkellAfarSceneIdleFeedback PRIVATE cxx_std_17)
  add_test(NAME SkellAfarSceneIdleFeedback COMMAND SkellAfarSceneIdleFeedback)
  add_executable(SkellAfarCubicRing tests/test_cubic_ring.cpp)
  target_include_directories(SkellAfarCubicRing PRIVATE Source/dsp/shared)
  target_compile_features(SkellAfarCubicRing PRIVATE cxx_std_17)
  add_test(NAME SkellAfarCubicRing COMMAND SkellAfarCubicRing)
  if(SKELL_AFAR_REAL_SKELLCORE_DIR AND EXISTS "${SKELL_AFAR_REAL_SKELLCORE_DIR}/include/SkellCore/Core.h")
    set(AFAR_CORE_INC "${SKELL_AFAR_REAL_SKELLCORE_DIR}/include")
    message(STATUS "Headless tests use the REAL SkellCore at ${AFAR_CORE_INC}")
  else()
    set(AFAR_CORE_INC "${CMAKE_CURRENT_SOURCE_DIR}/tests/stub")
    message(STATUS "Headless tests use the test STUB of SkellCore")
  endif()
  add_executable(SkellAfarPhysics tests/test_physics.cpp)
  target_compile_features(SkellAfarPhysics PRIVATE cxx_std_17)
  add_test(NAME SkellAfarPhysics COMMAND SkellAfarPhysics)
  add_executable(SkellAfarThroat tests/test_throat.cpp)
  target_compile_features(SkellAfarThroat PRIVATE cxx_std_17)
  add_test(NAME SkellAfarThroat COMMAND SkellAfarThroat)
  add_executable(SkellAfarSceneSmoke tests/test_audio.cpp)
  target_compile_features(SkellAfarSceneSmoke PRIVATE cxx_std_17)
  target_include_directories(SkellAfarSceneSmoke PRIVATE ${AFAR_CORE_INC})
  add_test(NAME SkellAfarSceneSmoke COMMAND SkellAfarSceneSmoke)
  add_executable(SkellAfarStress tests/test_stress.cpp)
  target_compile_features(SkellAfarStress PRIVATE cxx_std_17)
  target_include_directories(SkellAfarStress PRIVATE ${AFAR_CORE_INC})
  add_test(NAME SkellAfarStress COMMAND SkellAfarStress)
  add_executable(SkellAfarBedsPresence tests/test_beds_presence.cpp)
  target_compile_features(SkellAfarBedsPresence PRIVATE cxx_std_17)
  target_include_directories(SkellAfarBedsPresence PRIVATE ${AFAR_CORE_INC})
  add_test(NAME SkellAfarBedsPresence COMMAND SkellAfarBedsPresence)
  add_executable(SkellAfarLoudnessCharacter tests/test_loudness_character.cpp)
  target_compile_features(SkellAfarLoudnessCharacter PRIVATE cxx_std_17)
  target_include_directories(SkellAfarLoudnessCharacter PRIVATE ${AFAR_CORE_INC})
  add_test(NAME SkellAfarLoudnessCharacter COMMAND SkellAfarLoudnessCharacter)
  add_executable(SkellAfarStartupArrival tests/test_startup_and_arrival.cpp)
  target_compile_features(SkellAfarStartupArrival PRIVATE cxx_std_17)
  target_include_directories(SkellAfarStartupArrival PRIVATE ${AFAR_CORE_INC})
  add_test(NAME SkellAfarStartupArrival COMMAND SkellAfarStartupArrival)
  add_executable(SkellAfarWalkMotion tests/test_walk_motion.cpp)
  target_compile_features(SkellAfarWalkMotion PRIVATE cxx_std_17)
  target_include_directories(SkellAfarWalkMotion PRIVATE ${AFAR_CORE_INC})
  add_test(NAME SkellAfarWalkMotion COMMAND SkellAfarWalkMotion)
  foreach(extra_test Onset Fuzz Latency_ceiling Reverb_engine Ambience_activity)
    string(TOLOWER ${extra_test} extra_lower)
    add_executable(SkellAfar${extra_test} tests/test_${extra_lower}.cpp)
    target_compile_features(SkellAfar${extra_test} PRIVATE cxx_std_17)
    target_include_directories(SkellAfar${extra_test} PRIVATE ${AFAR_CORE_INC})
    add_test(NAME SkellAfar${extra_test} COMMAND SkellAfar${extra_test})
  endforeach()
  # The plugin-level inter-sample regression must compile against the exact real
  # SkellCore pin. Do not let the older test stub mask a limiter integration regression.
  if(SKELL_AFAR_REAL_SKELLCORE_DIR AND EXISTS "${SKELL_AFAR_REAL_SKELLCORE_DIR}/include/SkellCore/Core.h")
    add_executable(SkellAfarTruePeakIntegration tests/test_true_peak_integration.cpp)
    target_compile_features(SkellAfarTruePeakIntegration PRIVATE cxx_std_17)
    target_include_directories(SkellAfarTruePeakIntegration PRIVATE ${AFAR_CORE_INC})
    add_test(NAME SkellAfarTruePeakIntegration COMMAND SkellAfarTruePeakIntegration)
    # Validate the exact pinned detector, not just Afar's output ceiling.
    add_executable(SkellAfarCorePeakBound ${SKELL_AFAR_REAL_SKELLCORE_DIR}/tests/test_limiter_true_peak.cpp)
    target_compile_features(SkellAfarCorePeakBound PRIVATE cxx_std_17)
    target_include_directories(SkellAfarCorePeakBound PRIVATE ${AFAR_CORE_INC})
    add_test(NAME SkellAfarCorePeakBound COMMAND SkellAfarCorePeakBound)
    add_executable(SkellAfarRealtimeContract tests/test_realtime_contract.cpp)
    target_compile_features(SkellAfarRealtimeContract PRIVATE cxx_std_17)
    target_include_directories(SkellAfarRealtimeContract PRIVATE ${AFAR_CORE_INC})
    add_test(NAME SkellAfarRealtimeContract COMMAND SkellAfarRealtimeContract)
  endif()
endif()
if(NOT SKELL_AFAR_HEADLESS_ONLY)
  if(DEFINED JUCE_PATH AND EXISTS "${JUCE_PATH}/CMakeLists.txt")
    add_subdirectory("${JUCE_PATH}" JUCE)
  else()
    FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
      GIT_TAG 8.0.12 GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
  endif()
  FetchContent_Declare(SkellCore
    GIT_REPOSITORY https://github.com/skellyruno/skellcore-vst-template.git
    GIT_TAG ${SKELLCORE_REV}
    SOURCE_SUBDIR SkellCore)
  FetchContent_MakeAvailable(SkellCore)
  # SkellCore v0.7.0 already provides the exact GuidedTour.h used by Afar.
  # Do not add the old tour header directory BEFORE the pinned SDK: that would
  # shadow Core.h and defeat the limiter/FDN dependency update.
  juce_add_plugin(SkellAfar
    COMPANY_NAME "Skell Audio"
    BUNDLE_ID "audio.skell.afar"
    PLUGIN_MANUFACTURER_CODE SkAu
    PLUGIN_CODE Afar
    FORMATS VST3
    PRODUCT_NAME "Skell-Afar"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE IS_MIDI_EFFECT FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE)
  juce_add_binary_data(SkellAfarAssets SOURCES
    Assets/bg_panel.png Assets/logo_skull.png
    Assets/space_00.png Assets/space_01.png Assets/space_02.png Assets/space_03.png
    Assets/space_04.png Assets/space_05.png Assets/space_06.png Assets/space_07.png
    Assets/space_08.png Assets/space_09.png Assets/space_10.png Assets/space_11.png
    Assets/space_12.png Assets/space_13.png Assets/space_14.png Assets/space_15.png
    Assets/space_16.png Assets/space_17.png Assets/space_18.png Assets/space_19.png)
  juce_generate_juce_header(SkellAfar)
  target_sources(SkellAfar PRIVATE
    Source/PluginProcessor.cpp Source/PluginProcessor.h
    Source/PluginEditor.cpp Source/PluginEditor.h
    Source/dsp/SceneModel.h Source/dsp/SceneDSP.h Source/dsp/RoomCharacter.h Source/dsp/BandFDN.h Source/dsp/WalkMotion.h Source/dsp/ThroatTexture.h
    Source/ui/Theme.h Source/ui/SpaceBrowser.h Source/ui/SceneView.h Source/ui/Backdrops.h Source/ui/SimpleMode.h Source/ui/DetailPanel.h Source/ui/Controls.h)
  target_compile_features(SkellAfar PRIVATE cxx_std_17)
  target_compile_definitions(SkellAfar PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
  target_link_libraries(SkellAfar PRIVATE
    SkellCore::DSP SkellCore::UI SkellAfarAssets
    juce::juce_audio_utils juce::juce_audio_processors juce::juce_gui_extra juce::juce_dsp)
  option(SKELL_AFAR_TOUR_SCREENSHOTS "Build real editor Guided Tour screenshot checks" OFF)
  if(SKELL_AFAR_TOUR_SCREENSHOTS)
    if(NOT TARGET SkellCore::UIRenderer)
      message(FATAL_ERROR "Pinned SkellCore UI renderer is required")
    endif()
    add_executable(SkellAfarTourScreenshots tests/ui_tour_renderer.cpp)
    target_include_directories(SkellAfarTourScreenshots PRIVATE
      "${CMAKE_CURRENT_BINARY_DIR}/SkellAfar_artefacts/JuceLibraryCode")
    target_link_libraries(SkellAfarTourScreenshots PRIVATE
      SkellAfar SkellCore::UIRenderer SkellCore::UI SkellCore::DSP
      SkellAfarAssets juce::juce_audio_utils juce::juce_gui_extra)
    target_compile_features(SkellAfarTourScreenshots PRIVATE cxx_std_17)
    target_compile_definitions(SkellAfarTourScreenshots PRIVATE
      JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
  endif()
endif()
