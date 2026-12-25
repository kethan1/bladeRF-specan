add_library(bladerf-engine STATIC
  analyzer.cpp
  engine.cpp
  history.cpp
  precise_timers.cpp
  processor.cpp
  realtime_processor.cpp
  sweep_plan.cpp
  sweep_processor.cpp
  task_pool.cpp
  tuning_scheduler.cpp
)
specan_configure_target(bladerf-engine)
target_link_libraries(bladerf-engine PUBLIC bladerf-radio)
if (WIN32)
  target_link_libraries(bladerf-engine PRIVATE winmm)
endif()
