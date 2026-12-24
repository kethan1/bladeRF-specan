add_library(bladerf-ui STATIC
  bladerf_receiver.cpp
  gain_panel.cpp
  radio_settings.cpp
  sweep_panel.cpp
)
specan_configure_target(bladerf-ui)
set_target_properties(bladerf-ui PROPERTIES AUTOMOC ON)
target_link_libraries(bladerf-ui PUBLIC bladerf-engine specan::ui)

add_executable(${PROJECT_NAME} main.cpp)
specan_configure_target(${PROJECT_NAME})
set_target_properties(${PROJECT_NAME} PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR})
target_compile_definitions(${PROJECT_NAME} PRIVATE SPECAN_VERSION="${PROJECT_VERSION}")
target_link_libraries(${PROJECT_NAME} PRIVATE bladerf-ui)
install(TARGETS ${PROJECT_NAME})
