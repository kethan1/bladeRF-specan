include(SpecanTests)

specan_add_tests(radio-tests
  SOURCES radio/radio_test.cpp
  LIBRARIES bladerf-radio
)

specan_add_tests(engine-tests
  SOURCES
    engine/engine_test.cpp
    engine/history_test.cpp
    engine/sweep_plan_test.cpp
    engine/task_pool_test.cpp
  LIBRARIES bladerf-engine
)
target_include_directories(engine-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# The definitions of the fake take precedence over those of the real library.
specan_add_tests(driver-tests
  SOURCES
    radio/blade_rf_test.cpp
    support/fake_bladerf.cpp
  LIBRARIES bladerf-engine
)
target_include_directories(driver-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

if (SPECAN_BUILD_GUI)
  specan_add_tests(bladerf-ui-tests
    SOURCES
      ui/radio_settings_test.cpp
      ui/receiver_test.cpp
    LIBRARIES bladerf-ui
    ENVIRONMENT QT_QPA_PLATFORM=offscreen
  )
endif()
