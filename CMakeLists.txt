cmake_minimum_required(VERSION 3.25)
project(bladerf-specan VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
list(APPEND CMAKE_MODULE_PATH ${PROJECT_SOURCE_DIR}/cmake)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()

set(SPECAN_SANITIZE "" CACHE STRING "Sanitizers to build with, such as address,undefined")
if(SPECAN_SANITIZE)
    add_compile_options(-fsanitize=${SPECAN_SANITIZE} -fno-omit-frame-pointer)
    add_link_options(-fsanitize=${SPECAN_SANITIZE})
endif()

find_package(Threads REQUIRED)
find_package(glfw3 3.3 REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(FFTW REQUIRED IMPORTED_TARGET fftw3f)
pkg_check_modules(EPOXY REQUIRED IMPORTED_TARGET epoxy)
pkg_check_modules(BLADERF REQUIRED IMPORTED_TARGET libbladeRF>=2.5)

add_library(specan_options INTERFACE)
target_include_directories(specan_options INTERFACE src)
target_compile_options(specan_options INTERFACE -Wall -Wextra -Wpedantic -Wshadow)

add_subdirectory(src/dsp)
add_subdirectory(src/radio)
add_subdirectory(src/engine)
add_subdirectory(third_party)
add_subdirectory(src/ui)

add_executable(bladerf-specan src/main.cpp)
target_link_libraries(bladerf-specan PRIVATE specan_ui)
install(TARGETS bladerf-specan)

add_executable(throughput EXCLUDE_FROM_ALL tools/throughput.cpp)
target_link_libraries(throughput PRIVATE specan_engine)

include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
