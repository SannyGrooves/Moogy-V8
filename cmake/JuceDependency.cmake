# Pinned JUCE (D102). HOW TO CHANGE: update both values, then rerun all checks.
set(SYNTH_JUCE_VERSION "9.0.6")
set(SYNTH_JUCE_COMMIT  "654bdbc7a9db0dae90849b44abe91f339e9f0768")

set(POLYSYNTH_JUCE_PATH "" CACHE PATH "Local JUCE checkout (offline builds)")
set(_juce_dir "${POLYSYNTH_JUCE_PATH}")
if(NOT _juce_dir AND EXISTS "${PROJECT_SOURCE_DIR}/JUCE/CMakeLists.txt")
    set(_juce_dir "${PROJECT_SOURCE_DIR}/JUCE")
endif()

if(_juce_dir)
    # This checks the version number only, not the commit.
    file(STRINGS "${_juce_dir}/CMakeLists.txt" _juce_line REGEX "^project\\(JUCE VERSION ")
    if(NOT _juce_line MATCHES "VERSION ${SYNTH_JUCE_VERSION} ")
        message(FATAL_ERROR "JUCE ${SYNTH_JUCE_VERSION} required at ${_juce_dir}")
    endif()
    add_subdirectory("${_juce_dir}" "${PROJECT_BINARY_DIR}/juce" EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        ${SYNTH_JUCE_COMMIT})
    FetchContent_MakeAvailable(JUCE)
endif()
