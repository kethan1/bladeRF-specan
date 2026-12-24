# bladeRF spectrum analyzer

A real-time and sweeping spectrum analyzer for the bladeRF x40, x115 and 2.0 micro.

- **Real time** up to 55 MHz with 12-bit samples, or 98 MHz with 8-bit samples on the 2.0 micro. Every sample is processed.
- **Sweeps** of any width. Retunes are scheduled in the FPGA, so hops do not wait for USB round trips.
- Density and waterfall displays, average and hold traces, markers.

The span decides the mode: it is observed in real time if it fits, and swept otherwise.

## Building

Requires CMake 3.25, a C++23 compiler (tested with GCC 15), libbladeRF 2.5, FFTW, GLFW, libepoxy and doctest. On Ubuntu or Debian:

```sh
sudo apt install cmake ninja-build pkg-config doctest-dev \
    libbladerf-dev libfftw3-dev libglfw3-dev libepoxy-dev
cmake --preset release
cmake --build --preset release
ctest --preset release
```

## Usage

```sh
build/release/bladerf-specan
build/release/bladerf-specan --center 2.44G --span 80M
build/release/bladerf-specan --simulate    # no hardware needed
```

8-bit samples need FPGA image 0.15 or newer.

| Input | Action |
|---|---|
| Drag, scroll | Move, zoom |
| Click | Place a marker on the nearest signal |
| `P` | Marker to the strongest signal |
| `F` | Fit levels |
| `C` | Clear traces and history |
| `Space` | Pause |

Levels are relative to full scale (dBFS), not calibrated power.

## Structure

| Directory | Purpose |
|---|---|
| `src/dsp` | Spectrum estimation |
| `src/radio` | The bladeRF and a simulated one |
| `src/engine` | Planning, acquisition and processing |
| `src/ui` | User interface |

The `asan` and `tsan` presets build with sanitizers. `cmake --build --preset release --target throughput` builds a benchmark.
