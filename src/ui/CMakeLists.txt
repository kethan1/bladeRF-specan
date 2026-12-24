include(EmbedFiles)
embed_files(specan_assets
    ${PROJECT_SOURCE_DIR}/assets/Roboto-Regular.ttf
    ${CMAKE_CURRENT_SOURCE_DIR}/shaders/density.frag
    ${CMAKE_CURRENT_SOURCE_DIR}/shaders/raster.vert
    ${CMAKE_CURRENT_SOURCE_DIR}/shaders/waterfall.frag
)

add_library(specan_ui STATIC
    app.cpp
    colormap.cpp
    controls.cpp
    density_view.cpp
    main_window.cpp
    markers.cpp
    raster.cpp
    scale.cpp
    spectrum_plot.cpp
    theme.cpp
    traces.cpp
    units.cpp
    waterfall_view.cpp
)
target_link_libraries(specan_ui
    PUBLIC specan_options specan_engine imgui PkgConfig::EPOXY
    PRIVATE specan_assets glfw
)
