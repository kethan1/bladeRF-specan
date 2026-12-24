add_library(specan_radio STATIC
    bladerf/blade_rf.cpp
    bladerf/rx_stream.cpp
    radio.cpp
    simulator/scene.cpp
    simulator/simulator.cpp
    wire.cpp
)
target_link_libraries(specan_radio PUBLIC
    specan_options specan_dsp Threads::Threads PkgConfig::BLADERF
)
