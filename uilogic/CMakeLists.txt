# Framework-free screen logic: layout, gestures, typed values and previews. Never link JUCE.
add_library(ui_logic STATIC
    src/ValueText.cpp
    src/Previews.cpp
    src/Layout.cpp
    src/PresetNames.cpp
    src/RouteText.cpp
    src/Live.cpp
    src/Randomizer.cpp)
target_include_directories(ui_logic PUBLIC include)
target_link_libraries(ui_logic PUBLIC synth_core)
set_target_properties(ui_logic PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(MSVC)
    target_compile_options(ui_logic PRIVATE /W4)
else()
    target_compile_options(ui_logic PRIVATE -Wall -Wextra -Wpedantic)
endif()
