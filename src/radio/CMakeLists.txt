find_package(Threads REQUIRED)
pkg_check_modules(BLADERF REQUIRED IMPORTED_TARGET libbladeRF>=2.5)

add_library(bladerf-radio STATIC
  bladerf/blade_rf.cpp
  bladerf/rx_stream.cpp
  radio.cpp
  simulator/scene.cpp
  simulator/simulator.cpp
  wire.cpp
)
specan_configure_target(bladerf-radio)
target_link_libraries(bladerf-radio PUBLIC specan::core Threads::Threads PkgConfig::BLADERF)
