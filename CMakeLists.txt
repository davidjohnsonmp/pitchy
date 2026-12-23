cmake_minimum_required(VERSION 3.22)

# Must be set before project() so it reaches the compiler checks.
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.15" CACHE STRING "Oldest macOS the plug-in supports")

project(Pitchy VERSION 1.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# Code shared by every Hiccup Audio plug-in: the FFT, the WAV helpers, the typeface
# and the installer script. Pinned to one commit, so a change there reaches this
# plug-in only when the hash here moves. To try a local checkout instead, configure with
# -DFETCHCONTENT_SOURCE_DIR_HICCUP_CORE=/path/to/hiccup-core.
include(FetchContent)
FetchContent_Declare(hiccup_core
    GIT_REPOSITORY https://github.com/davidjohnsonmp/hiccup-core.git
    GIT_TAG 17e67ee8944d06e19f0ecc149cf62ceef79f1989)   # hiccup-core 1.0.0
FetchContent_MakeAvailable(hiccup_core)

add_library(pitchy_engine STATIC
    source/engine/Vintage.cpp
    source/engine/Focus.cpp
    source/engine/Spectral.cpp
    source/engine/Engine.cpp)
target_include_directories(pitchy_engine PUBLIC source/engine)
target_link_libraries(pitchy_engine PUBLIC hiccup::core)
if(NOT MSVC)
    target_compile_options(pitchy_engine PRIVATE -O3 -Wall -Wextra -Wshadow)
endif()

enable_testing()
add_executable(pitchy_engine_tests tests/engine_tests.cpp)
target_link_libraries(pitchy_engine_tests PRIVATE pitchy_engine)
add_test(NAME engine COMMAND pitchy_engine_tests)

# One line for each finding of the audit of December 2026. It fails while they stand, so it is built only when asked for.
add_executable(audit_tests EXCLUDE_FROM_ALL tests/audit_tests.cpp)
target_link_libraries(audit_tests PRIVATE pitchy_engine)

add_executable(pitchy-render tools/render.cpp)
target_link_libraries(pitchy-render PRIVATE pitchy_engine hiccup::core)

option(PITCHY_BUILD_PLUGIN "Build the plug-in (downloads JUCE)" ON)
if(PITCHY_BUILD_PLUGIN)
    add_subdirectory(source/plugin)
endif()
