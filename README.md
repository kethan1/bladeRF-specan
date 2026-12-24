# bladeRF Specan

A native spectrum analyzer for the [bladeRF](https://www.nuand.com) x40, x115 and 2.0 micro.

- Receives up to 55 MHz in real time with 12-bit samples, or 98 MHz with 8-bit samples on the 2.0 micro, without gaps
- Sweeps everything beyond that. The FPGA retunes at exact samples, so a sweep never waits for USB
- Live, average, max hold and min hold traces, density, waterfall, zoom, peak labels
- Several frequency ranges side by side
- Marks the bands of cellular networks, Wi-Fi, broadcast, aviation and others for the US and Europe, and scans only those if you like
- Records at full resolution and plays back with seeking

So far it has only run against a simulated radio and a stand-in for libbladeRF, not against a real board.

## Building

You need CMake 3.21, a C++20 compiler, Qt 6.8, libbladeRF 2.5 and FFTW 3. On Ubuntu 26.04, the only system tested so far:

```sh
git submodule update --init
sudo apt install build-essential cmake pkg-config qt6-base-dev qt6-base-private-dev \
    qt6-shadertools-dev libbladerf-dev libfftw3-dev catch2

cmake -B build
cmake --build build -j"$(nproc)"
ctest --test-dir build
```

| Option | Default | |
| --- | --- | --- |
| `SPECAN_BUILD_GUI` | `ON` | Without it, Qt is not needed |
| `SPECAN_BUILD_TESTS` | `ON` | Without it, Catch2 is not needed |
| `SPECAN_BUILD_BENCH` | `OFF` | Builds `bladerf-throughput` |
| `SPECAN_SANITIZE` | | For example `thread` or `address,undefined` |

## Usage

```sh
./build/bladerf-specan
./build/bladerf-specan --simulate    # no hardware needed
```

8-bit samples need FPGA image 0.15 or newer.

Recordings go to `bladeRF Specan` in your documents folder. Open one from the toolbar or with `bladerf-specan FILE`. [hackrf-specan](https://github.com/kethan1/hackrf-specan) reads them too.

Scroll to zoom, drag to pan, and double-click to see everything again.

Levels are relative to full scale, not calibrated power.

## Code

Each layer only uses the ones below it.

| Directory | |
| --- | --- |
| `src/ui` | The controls of the bladeRF |
| `src/engine` | Planning, scheduling of retunes, processing on several threads |
| `src/radio` | bladeRF and simulated radio |
| `extern/specan` | Signal processing, display, recordings and most of the window, [shared](https://github.com/kethan1/specan) with hackrf-specan |

Run `./format.sh` before you commit.
