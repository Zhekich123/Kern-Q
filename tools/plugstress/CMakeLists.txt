# plugstress: robustness checks of a built plug-in (VST3, AU on macOS) - see main.cpp
juce_add_console_app(plugstress PRODUCT_NAME "plugstress")
target_sources(plugstress PRIVATE main.cpp)
target_compile_definitions(plugstress PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=$<BOOL:${APPLE}> JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0 JUCE_MODAL_LOOPS_PERMITTED=1 _USE_MATH_DEFINES)
target_link_libraries(plugstress PRIVATE juce::juce_audio_processors juce::juce_gui_basics juce::juce_recommended_config_flags ${CMAKE_DL_LIBS})
if(APPLE)
    target_link_libraries(plugstress PRIVATE "-framework CoreAudioKit")
endif()
if(MSVC)
    target_link_options(plugstress PRIVATE /MAP)   # names for the offsets of a crash report
endif()
