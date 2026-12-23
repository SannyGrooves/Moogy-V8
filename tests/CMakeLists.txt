# CTest with the small in-repo runner (D103). Build Release: some tests render a lot of audio.
find_package(Threads REQUIRED)

function(add_core_test name source)
    add_executable(${name}_tests ${source})
    target_link_libraries(${name}_tests PRIVATE synth_core Threads::Threads ${ARGN})
    add_test(NAME ${name} COMMAND ${name}_tests)
endfunction()

add_core_test(core CoreTests.cpp)                           # Phase 0 test tone
add_core_test(fast_math FastMathTests.cpp)                  # accuracy of FastMath.h
add_core_test(resampler_limiter ResamplerLimiterTests.cpp)  # D114 (F28 removed in 1.3)
add_core_test(oscillator_mixer OscillatorMixerTests.cpp)    # F01, F02, pitch
add_core_test(filter FilterTests.cpp)                       # F03, T06
add_core_test(modulation ModulationTests.cpp)               # F04, D020 to D022
add_core_test(voice VoiceTests.cpp)                         # F05, D023, D110, D014
add_core_test(click ClickTests.cpp)                         # click-free measure
add_core_test(aliasing AliasingTests.cpp)                   # T05, D107
add_core_test(t03_stability StabilityTests.cpp)             # T03
add_core_test(engine_additions EngineAdditionsTests.cpp)    # setPatch, bypass, output level, latency
add_core_test(sound_switch SwitchTests.cpp)
add_core_test(m1p_import M1pTests.cpp)              # Q09
add_test(NAME q09_limits COMMAND sound_switch_tests limits)
add_core_test(performance_features PerformanceFeatureTests.cpp)   # Phases 4, 5, 9, 19 to 21
add_core_test(wave_fm WaveAndFmTests.cpp)                     # Phases 7 and 8, T05 for FM
add_core_test(effects EffectTests.cpp)                        # Phases 10 to 18, T08
add_core_test(convolution ConvolutionTests.cpp)              # 1.3 IR reverb, impulse files (D069)
add_core_test(tube TubeTests.cpp)                             # TU01 to TU11, TU14
add_core_test(multiband MultibandTests.cpp)                   # output multiband compressor and peak smoother
add_core_test(factory FactoryTests.cpp)                      # S02: factory sounds and starters
add_core_test(release_sounds ReleaseSoundTests.cpp)          # D061: factory sounds load and play safely
# D062: the release gate's own tests (tools/release_gate.py), with made-up folders.
find_package(Python3 3.8 COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_test(NAME release_gate COMMAND ${Python3_EXECUTABLE} -I -B ${CMAKE_CURRENT_SOURCE_DIR}/release_gate_test.py)
endif()
add_core_test(parameters ParameterTests.cpp)                # P01, P02
target_compile_definitions(parameters_tests PRIVATE
    GOLDEN_PARAMETERS="${CMAKE_CURRENT_SOURCE_DIR}/golden/parameters.txt"
    GOLDEN_PARAMETERS_PHASE2="${CMAKE_CURRENT_SOURCE_DIR}/golden/parameters_phase2.txt")
add_core_test(uilogic UiLogicTests.cpp ui_logic)            # P16: layout, typed values, gestures
add_core_test(randomizer RandomizerTests.cpp ui_logic)       # Phase 25, RZ01 to RZ07

# T04 replaces malloc and pthread functions, which only works on Linux with glibc.
# It is skipped under sanitizers, which replace the same functions.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT CMAKE_CXX_FLAGS MATCHES "-fsanitize")
    add_core_test(t04_realtime RealtimeTests.cpp ${CMAKE_DL_LIBS})
endif()

if(POLYSYNTH_BUILD_PLUGIN)
    function(add_plugin_test name source)
        add_executable(${name}_tests ${source})
        target_link_libraries(${name}_tests PRIVATE SynthPlugin Threads::Threads ${ARGN})
        # JUCE modules are private to SynthPlugin: borrow its settings, do not recompile them.
        target_include_directories(${name}_tests PRIVATE
            $<TARGET_PROPERTY:SynthPlugin,INCLUDE_DIRECTORIES>)
        target_compile_definitions(${name}_tests PRIVATE
            $<TARGET_PROPERTY:SynthPlugin,COMPILE_DEFINITIONS>)
        add_test(NAME ${name} COMMAND ${name}_tests)
    endfunction()

    add_plugin_test(plugin PluginTests.cpp)          # P03, P04, P08 to P13, P15, P17
    add_plugin_test(state StateTests.cpp)            # P05, P06, P07
    add_plugin_test(editor EditorTests.cpp)          # the screen, without a window
    add_plugin_test(route_history RouteHistoryTests.cpp)   # Q01 to Q03, Q12, Q13
    add_plugin_test(presets PresetPluginTests.cpp)   # Q04 to Q08, Q11, Q15, M04
    target_compile_definitions(presets_tests PRIVATE SYNTH_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
    add_plugin_test(preset_stress PresetStressTests.cpp)  # Q10
    add_plugin_test(browser BrowserTests.cpp)             # B01 to B05, S01
    add_plugin_test(controllers ControllerTests.cpp)     # C02 to C07, C09
    target_compile_definitions(controllers_tests PRIVATE SYNTH_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
    add_plugin_test(phase_plugin PhasePluginTests.cpp)   # waves, layers, snapshots, V04, V05, clocks
    # The stored Phase 2 audio was recorded by GCC in a Release build. Other compilers and
    # settings may round differently, so there only the settings are compared.
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_BUILD_TYPE STREQUAL "Release"
       AND NOT CMAKE_CXX_FLAGS MATCHES "-fsanitize")
        target_compile_definitions(presets_tests PRIVATE SYNTH_COMPARE_FIXTURE_AUDIO=1)
    endif()
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT CMAKE_CXX_FLAGS MATCHES "-fsanitize")
        add_plugin_test(plugin_realtime PluginRealtimeTests.cpp ${CMAKE_DL_LIBS})   # P14
    endif()

    # P18: a measurement, not a test. Run it by hand.
    add_executable(PluginCost PluginCost.cpp)
    target_link_libraries(PluginCost PRIVATE SynthPlugin)
    target_include_directories(PluginCost PRIVATE $<TARGET_PROPERTY:SynthPlugin,INCLUDE_DIRECTORIES>)
    target_compile_definitions(PluginCost PRIVATE $<TARGET_PROPERTY:SynthPlugin,COMPILE_DEFINITIONS>)

    # Q18: a measurement, not a test. Run it by hand.
    add_executable(Phase3Cost Phase3Cost.cpp)
    target_link_libraries(Phase3Cost PRIVATE SynthPlugin)
    target_include_directories(Phase3Cost PRIVATE $<TARGET_PROPERTY:SynthPlugin,INCLUDE_DIRECTORIES>)
    target_compile_definitions(Phase3Cost PRIVATE $<TARGET_PROPERTY:SynthPlugin,COMPILE_DEFINITIONS>)
endif()

# crashreport B1/B10 (9 December 2026). Timing tests measure CPU, so they run alone. The
# heaviest suites share one lock, so a parallel ctest never runs two of them at once (four
# at once timed out at 50 minutes); each gets a timeout of about three times its normal run.
set_tests_properties(tube PROPERTIES RUN_SERIAL TRUE)
set_tests_properties(randomizer PROPERTIES RESOURCE_LOCK heavy_suite TIMEOUT 2400)
if(POLYSYNTH_BUILD_PLUGIN)
    set_tests_properties(plugin presets PROPERTIES RESOURCE_LOCK heavy_suite TIMEOUT 1800)
    set_tests_properties(editor PROPERTIES RESOURCE_LOCK heavy_suite TIMEOUT 3000)
    set_tests_properties(route_history PROPERTIES RESOURCE_LOCK heavy_suite TIMEOUT 5400)
endif()
