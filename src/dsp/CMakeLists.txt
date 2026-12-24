add_library(specan_dsp STATIC
    decibel.cpp
    density.cpp
    detector.cpp
    fft.cpp
    kernels.cpp
    spectrum_estimator.cpp
    window.cpp
)
target_link_libraries(specan_dsp PUBLIC specan_options PRIVATE PkgConfig::FFTW)
