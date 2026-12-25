add_library(bladerf-ui STATIC
  bladerf_receiver.cpp
  gain_panel.cpp
  radio_settings.cpp
  sweep_panel.cpp
)
specan_configure_target(bladerf-ui)
set_target_properties(bladerf-ui PROPERTIES AUTOMOC ON)
target_link_libraries(bladerf-ui PUBLIC bladerf-engine specan::ui)

specan_add_program(${PROJECT_NAME}
  TITLE "bladeRF Specan"
  COMMENT "Spectrum analyzer for the bladeRF"
  SOURCES main.cpp
  LIBRARIES bladerf-ui
)
