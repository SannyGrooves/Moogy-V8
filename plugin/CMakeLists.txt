set(_formats VST3 Standalone)
if(APPLE)
    list(APPEND _formats AU)
endif()

juce_add_plugin(SynthPlugin
    COMPANY_NAME             "${SYNTH_COMPANY_NAME}"
    PRODUCT_NAME             "${SYNTH_PRODUCT_NAME}"
    BUNDLE_ID                "${SYNTH_BUNDLE_ID}"
    PLUGIN_MANUFACTURER_CODE ${SYNTH_MANUFACTURER_CODE}
    PLUGIN_CODE              ${SYNTH_PLUGIN_CODE}
    FORMATS                  ${_formats}
    VST3_CATEGORIES          Instrument Synth
    IS_SYNTH                 TRUE
    NEEDS_MIDI_INPUT         TRUE
    NEEDS_MIDI_OUTPUT        FALSE
    IS_MIDI_EFFECT           FALSE
    COPY_PLUGIN_AFTER_BUILD  FALSE)

target_sources(SynthPlugin PRIVATE PluginProcessor.cpp PluginEditor.cpp ModulationPage.cpp LibraryPage.cpp
    SessionState.cpp PresetFiles.cpp Library.cpp ImpulseLoader.cpp)
target_include_directories(SynthPlugin PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")

target_compile_definitions(SynthPlugin PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(SynthPlugin
    PRIVATE
        juce::juce_audio_utils
    PUBLIC
        synth_core
        ui_logic
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

# The engine and the screen compare floating-point values exactly on purpose (unchanged
# values must stay bit for bit), so that one JUCE-recommended warning is turned off.
# It is a separate library, linked last, so the flag comes after JUCE's.
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_library(synth_exact_compare INTERFACE)
    target_compile_options(synth_exact_compare INTERFACE -Wno-float-equal)
    target_link_libraries(SynthPlugin PUBLIC synth_exact_compare)
endif()
