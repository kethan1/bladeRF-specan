find_package(doctest REQUIRED)

function(specan_test name)
    add_executable(${name} main.cpp ${ARGN})
    target_link_libraries(${name} PRIVATE doctest::doctest)
    add_test(NAME ${name} COMMAND ${name})
endfunction()

specan_test(dsp_test dsp_test.cpp)
target_link_libraries(dsp_test PRIVATE specan_dsp)

specan_test(radio_test radio_test.cpp)
target_link_libraries(radio_test PRIVATE specan_radio)

specan_test(engine_test engine_test.cpp)
target_link_libraries(engine_test PRIVATE specan_engine)

specan_test(measurement_test measurement_test.cpp)
target_link_libraries(measurement_test PRIVATE specan_engine)

# The fake's definitions take precedence over those of the real library.
specan_test(bladerf_test bladerf_test.cpp fake_bladerf.cpp)
target_link_libraries(bladerf_test PRIVATE specan_engine)

specan_test(ui_test ui_test.cpp)
target_link_libraries(ui_test PRIVATE specan_ui)
