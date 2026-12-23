# Framework-free: never link JUCE here.
add_library(synth_core STATIC
    src/TestToneEngine.cpp
    src/Decimator.cpp
    src/Patch.cpp
    src/WaveTable.cpp
    src/Parameters.cpp
    src/Voice.cpp
    src/SynthEngine.cpp
    src/M1pImport.cpp
    src/Factory.cpp
    src/ImpulseFile.cpp)
target_include_directories(synth_core PUBLIC include)
set_target_properties(synth_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(MSVC)
    target_compile_options(synth_core PRIVATE /W4)
else()
    target_compile_options(synth_core PRIVATE -Wall -Wextra -Wpedantic)
endif()
