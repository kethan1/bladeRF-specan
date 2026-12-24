cmake_minimum_required(VERSION 3.25)
project(bladerf-specan VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()

set(SPECAN_SANITIZE "" CACHE STRING "Sanitizers to build with, such as address,undefined")
if(SPECAN_SANITIZE)
    add_compile_options(-fsanitize=${SPECAN_SANITIZE} -fno-omit-frame-pointer)
    add_link_options(-fsanitize=${SPECAN_SANITIZE})
endif()

find_package(Threads REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(FFTW REQUIRED IMPORTED_TARGET fftw3f)
pkg_check_modules(BLADERF REQUIRED IMPORTED_TARGET libbladeRF>=2.5)

add_library(specan_options INTERFACE)
target_include_directories(specan_options INTERFACE src)
target_compile_options(specan_options INTERFACE -Wall -Wextra -Wpedantic -Wshadow)

add_subdirectory(src/dsp)
add_subdirectory(src/radio)
add_subdirectory(src/engine)

include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
