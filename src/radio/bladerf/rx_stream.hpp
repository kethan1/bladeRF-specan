#pragma once

#include <libbladeRF.h>

#include <cstddef>
#include <memory>
#include <thread>

#include "radio/radio.hpp"

namespace specan {

// Receives on RX1 without copying samples.
//
// libbladeRF writes straight into the blocks handed out, and releasing a block makes it available
// again. While the application holds on to all of them, new samples are discarded, which shows as a
// gap in the timestamps.
class RxStream {
  public:
    struct Config {
        bladerf_format format;
        std::size_t samples_per_buffer;
        std::size_t bytes_per_buffer;
        // Shared between the USB stack and the application.
        std::size_t buffers;
        // Queued with the USB stack at any time.
        std::size_t transfers;
    };

    RxStream(std::shared_ptr<bladerf> device, const Config& config);
    ~RxStream();

    RxStream(const RxStream&) = delete;
    RxStream& operator=(const RxStream&) = delete;

    // Closes when the stream ends for any reason.
    [[nodiscard]] const std::shared_ptr<Channel<Block>>& blocks() const {
        return blocks_;
    }

    // Ends the stream, reporting any error that ended it early.
    void stop();

  private:
    class BufferPool;
    struct Context;

    static void* on_buffer_filled(bladerf* device, struct bladerf_stream* stream,
                                  bladerf_metadata* metadata, void* samples,
                                  std::size_t sample_count, void* user_data);

    std::shared_ptr<bladerf> device_;
    std::shared_ptr<Channel<Block>> blocks_;
    std::unique_ptr<Context> context_;
    int status_ = 0;
    std::jthread worker_;
};

} // namespace specan
