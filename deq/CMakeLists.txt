# deq — digital parametric equalizer

# ---- core_dsp: pure DSP, no JUCE, no UI or host
add_library(deq_core STATIC core_dsp/deq_design.cpp core_dsp/deq_processor.cpp core_dsp/deq_autogain.cpp core_dsp/deq_dynamics.cpp core_dsp/deq_solo.cpp)
target_include_directories(deq_core PUBLIC core_dsp)
target_link_libraries(deq_core PRIVATE ac_compile_options)

if(AC_BUILD_TESTS)
    add_executable(deq_tests tests/test_design.cpp tests/test_processor.cpp tests/test_analyzer.cpp tests/alloc_guard.cpp)
    target_compile_definitions(deq_tests PRIVATE DEQ_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/golden" _USE_MATH_DEFINES)
    target_link_libraries(deq_tests PRIVATE deq_core Catch2::Catch2WithMain ac_compile_options)
    add_test(NAME deq_tests COMMAND deq_tests)
    add_executable(deq_design_dump tools/design_dump.cpp)
    # lab: render through the engine from Python
    add_library(deq_render SHARED tools/render_api.cpp)
    target_link_libraries(deq_render PRIVATE deq_core ac_compile_options)
    target_link_libraries(deq_design_dump PRIVATE deq_core ac_compile_options)
endif()

# ---- plug-in (Kern-Q)
if(AC_BUILD_PLUGINS)
    set(DEQ_FORMATS VST3)
    if(APPLE)
        list(APPEND DEQ_FORMATS AU)
    endif()
    juce_add_plugin(deq
        COMPANY_NAME "Kernlab"
        PRODUCT_NAME "Kern-Q"
        VERSION 1.0.4
        PLUGIN_MANUFACTURER_CODE Acln
        PLUGIN_CODE Krnq
        BUNDLE_ID com.kernlab.kernq
        FORMATS ${DEQ_FORMATS}
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT FALSE
        NEEDS_MIDI_OUTPUT FALSE
        COPY_PLUGIN_AFTER_BUILD FALSE
        VST3_CATEGORIES Fx EQ
        AU_MAIN_TYPE kAudioUnitType_Effect)
    target_sources(deq PRIVATE Source/PluginProcessor.cpp Source/PluginEditor.cpp)
    target_include_directories(deq PRIVATE core_dsp)
    target_compile_definitions(deq PUBLIC
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
    target_link_libraries(deq PRIVATE deq_core ac_compile_options
        juce::juce_audio_utils juce::juce_dsp
        PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
    clap_juce_extensions_plugin(TARGET deq
        CLAP_ID "com.kernlab.kernq"
        CLAP_FEATURES audio-effect equalizer stereo)
    # UI snapshot tool (checks of the editor without a host)
    add_executable(deq_snapshot tools/snapshot.cpp)
    target_include_directories(deq_snapshot PRIVATE $<TARGET_PROPERTY:deq,INCLUDE_DIRECTORIES>)
    target_compile_definitions(deq_snapshot PRIVATE $<TARGET_PROPERTY:deq,COMPILE_DEFINITIONS>)
    target_compile_features(deq_snapshot PRIVATE cxx_std_20)
    target_link_libraries(deq_snapshot PRIVATE deq)
    if(APPLE)
        # smoothness of the editor in a real window (frames per second while bands are added and dragged)
        add_executable(deq_ui_bench tools/ui_bench.cpp)
        target_include_directories(deq_ui_bench PRIVATE $<TARGET_PROPERTY:deq,INCLUDE_DIRECTORIES>)
        target_compile_definitions(deq_ui_bench PRIVATE $<TARGET_PROPERTY:deq,COMPILE_DEFINITIONS>)
        target_compile_features(deq_ui_bench PRIVATE cxx_std_20)
        target_link_libraries(deq_ui_bench PRIVATE deq "-framework CoreFoundation")
    endif()
endif()
