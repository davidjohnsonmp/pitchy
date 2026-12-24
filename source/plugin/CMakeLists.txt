include(FetchContent)

# PITCHY_JUCE_PATH points at an existing JUCE checkout, which saves the download. It is used as it is.
# Without the patch, everything works but automation sent to the sample; see ExactAutomation.h.
set(PITCHY_JUCE_PATH "" CACHE PATH "Use this JUCE checkout instead of downloading")
if(PITCHY_JUCE_PATH)
    add_subdirectory("${PITCHY_JUCE_PATH}" "${CMAKE_BINARY_DIR}/JUCE" EXCLUDE_FROM_ALL)
else()
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 9.0.4
        GIT_SHALLOW TRUE
        PATCH_COMMAND ${CMAKE_COMMAND} "-DPATCH=${CMAKE_SOURCE_DIR}/cmake/juce-automation.patch" -P "${CMAKE_SOURCE_DIR}/cmake/apply-patch.cmake")
    FetchContent_MakeAvailable(JUCE)
endif()

if(APPLE)
    set(PITCHY_FORMATS AU VST3)
else()
    set(PITCHY_FORMATS VST3)   # only to test on
endif()

juce_add_plugin(Pitchy
    PRODUCT_NAME "Pitchy"
    COMPANY_NAME "Hiccup Audio"
    BUNDLE_ID com.hiccupaudio.pitchy
    PLUGIN_MANUFACTURER_CODE Hicc
    PLUGIN_CODE Ptch
    FORMATS ${PITCHY_FORMATS}
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    NEEDS_WEB_BROWSER FALSE
    NEEDS_CURL FALSE
    VST3_CATEGORIES Fx "Pitch Shift"
    AU_MAIN_TYPE kAudioUnitType_Effect)

hiccup_add_fonts(PitchyAssets NAMESPACE PitchyData)

target_sources(Pitchy PRIVATE PluginProcessor.cpp PluginEditor.cpp)
target_include_directories(Pitchy PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})   # for JUCE's wrapper to find ExactAutomation.h

target_compile_definitions(Pitchy PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_REPORT_APP_USAGE=0
    PITCHY_EXACT_AUTOMATION=1)

if(UNIX AND NOT APPLE)
    target_compile_definitions(Pitchy PUBLIC
        JUCE_USE_XRANDR=0 JUCE_USE_XINERAMA=0 JUCE_USE_XCURSOR=0 JUCE_USE_XINPUT=0 JUCE_USE_XRENDER=0 JUCE_JACK=0 JUCE_ALSA=0)
endif()

target_link_libraries(Pitchy
    PRIVATE
        pitchy_engine
        PitchyAssets
        juce::juce_audio_processors
        juce::juce_gui_basics
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# The tests link the plug-in's own objects, so what ships is what is tested.
add_executable(pitchy_plugin_tests ${CMAKE_SOURCE_DIR}/tests/plugin_tests.cpp)
target_include_directories(pitchy_plugin_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} $<TARGET_PROPERTY:Pitchy,INCLUDE_DIRECTORIES>)
target_compile_definitions(pitchy_plugin_tests PRIVATE $<TARGET_PROPERTY:Pitchy,COMPILE_DEFINITIONS>)
target_link_libraries(pitchy_plugin_tests PRIVATE Pitchy pitchy_engine PitchyAssets)
add_test(NAME plugin COMMAND pitchy_plugin_tests)

if(APPLE)
    # The licences stay with every copy of the plug-in: they are inside both bundles, in Contents/Resources.
    set(notices ${CMAKE_SOURCE_DIR}/LICENSE ${CMAKE_SOURCE_DIR}/packaging/macos/resources/THIRD-PARTY-NOTICES.txt)
    set_source_files_properties(${notices} PROPERTIES HEADER_FILE_ONLY TRUE MACOSX_PACKAGE_LOCATION Resources)
    target_sources(Pitchy_AU PRIVATE ${notices})
    target_sources(Pitchy_VST3 PRIVATE ${notices})

    # This one loads the plug-in that is installed on the machine, so ctest leaves it alone.
    add_executable(pitchy_au_tests ${CMAKE_SOURCE_DIR}/tests/au_tests.cpp)
    target_link_libraries(pitchy_au_tests PRIVATE "-framework AudioToolbox" "-framework CoreAudio" "-framework CoreFoundation")
endif()
