add_executable(bladerf-throughput throughput.cpp)
specan_configure_target(bladerf-throughput)
target_link_libraries(bladerf-throughput PRIVATE bladerf-engine)
