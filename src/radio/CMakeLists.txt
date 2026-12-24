add_library(specan_radio STATIC
    radio.cpp
    simulator/scene.cpp
    simulator/simulator.cpp
    wire.cpp
)
target_link_libraries(specan_radio PUBLIC specan_options specan_dsp Threads::Threads)
