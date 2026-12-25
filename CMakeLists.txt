cmake_minimum_required(VERSION 3.21)
project(bladerf-specan VERSION 0.2.0 LANGUAGES C CXX)

if (NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
  set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS Debug Release RelWithDebInfo MinSizeRel)
endif()

option(SPECAN_BUILD_GUI "Build the bladerf-specan application" ON)
option(SPECAN_BUILD_TESTS "Build the unit tests" ON)
option(SPECAN_BUILD_BENCH "Build the benchmark" OFF)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if (NOT EXISTS ${PROJECT_SOURCE_DIR}/extern/specan/CMakeLists.txt)
  message(FATAL_ERROR "The shared code is missing. Run: git submodule update --init")
endif()
list(APPEND CMAKE_MODULE_PATH ${PROJECT_SOURCE_DIR}/extern/specan/cmake)
include(SpecanProgram)
include(SpecanTarget)
find_package(PkgConfig REQUIRED)

add_subdirectory(extern/specan)
add_subdirectory(src/radio)
add_subdirectory(src/engine)

if (SPECAN_BUILD_GUI)
  add_subdirectory(src/ui)
endif()

if (SPECAN_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()

if (SPECAN_BUILD_BENCH)
  add_subdirectory(bench)
endif()
