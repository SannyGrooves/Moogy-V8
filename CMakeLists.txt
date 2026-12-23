cmake_minimum_required(VERSION 3.22)

# Must be set before project().
if(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "10.15" CACHE STRING "Minimum macOS")
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Universal build")
endif()

project(PolySynth VERSION 0.0.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(POLYSYNTH_BUILD_PLUGIN "Build the JUCE plug-in (OFF = core only)" ON)
option(POLYSYNTH_BUILD_TOOLS "Build the measurement programs" ON)
include(CTest)

add_subdirectory(core)
add_subdirectory(uilogic)

if(POLYSYNTH_BUILD_TOOLS)
    add_subdirectory(tools)
endif()

if(POLYSYNTH_BUILD_PLUGIN)
    include(cmake/Identity.cmake)
    include(cmake/JuceDependency.cmake)
    add_subdirectory(plugin)
endif()

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
