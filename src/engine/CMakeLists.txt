add_library(specan_engine STATIC
    engine.cpp
    frame_team.cpp
    history.cpp
    hop_scheduler.cpp
    output.cpp
    plan.cpp
    realtime_processor.cpp
    sweep_processor.cpp
    task_pool.cpp
)
target_link_libraries(specan_engine PUBLIC specan_options specan_dsp specan_radio)
