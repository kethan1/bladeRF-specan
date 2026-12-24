#include "radio/bladerf/rx_stream.hpp"

#include <atomic>
#include <mutex>
#include <span>
#include <utility>
#include <vector>

#include "radio/bladerf/error.hpp"

namespace specan {

// Owns the libbladeRF stream and thereby the memory behind every block.
class RxStream::BufferPool {
  public:
    BufferPool(std::shared_ptr<bladerf> device, const Config& config, Context* context)
        : device_(std::move(device)), bytes_per_buffer_(config.bytes_per_buffer) {
        void** buffers = nullptr;
        check(bladerf_init_stream(&stream_, device_.get(), &RxStream::on_buffer_filled, &buffers,
                                  config.buffers, config.format, config.samples_per_buffer,
                                  config.transfers, context),
              "allocate a stream");
        // The stream begins by filling the first buffers itself.
        const auto unused = std::span(buffers, config.buffers).subspan(config.transfers);
        unused_.assign(unused.begin(), unused.end());
    }

    ~BufferPool() {
        bladerf_deinit_stream(stream_);
    }

    BufferPool(const BufferPool&) = delete;
    BufferPool& operator=(const BufferPool&) = delete;

    struct bladerf_stream* stream() const {
        return stream_;
    }
    std::size_t bytes_per_buffer() const {
        return bytes_per_buffer_;
    }

    // A buffer that is not in use, or null.
    void* take() {
        const std::lock_guard lock(mutex_);
        if (unused_.empty()) {
            return nullptr;
        }
        void* buffer = unused_.back();
        unused_.pop_back();
        return buffer;
    }

    void put(void* buffer) {
        const std::lock_guard lock(mutex_);
        unused_.push_back(buffer);
    }

  private:
    std::shared_ptr<bladerf> device_;
    struct bladerf_stream* stream_ = nullptr;
    std::size_t bytes_per_buffer_;
    std::mutex mutex_;
    std::vector<void*> unused_;
};

struct RxStream::Context {
    std::shared_ptr<BufferPool> pool;
    std::shared_ptr<Channel<Block>> blocks;
    std::atomic<bool> stopping = false;
};

RxStream::RxStream(std::shared_ptr<bladerf> device, const Config& config)
    : device_(std::move(device)), blocks_(std::make_shared<Channel<Block>>()),
      context_(std::make_unique<Context>()) {
    context_->pool = std::make_shared<BufferPool>(device_, config, context_.get());
    context_->blocks = blocks_;

    check(bladerf_enable_module(device_.get(), BLADERF_MODULE_RX, true), "enable the receiver");
    worker_ = std::jthread([this] {
        status_ = bladerf_stream(context_->pool->stream(), BLADERF_RX_X1);
        blocks_->close();
    });
}

RxStream::~RxStream() {
    try {
        stop();
    } catch (const RadioError&) {
        // Whoever cares about errors calls stop() first.
    }
}

void RxStream::stop() {
    if (!worker_.joinable()) {
        return;
    }
    context_->stopping = true;
    worker_.join();
    const int disabled = bladerf_enable_module(device_.get(), BLADERF_MODULE_RX, false);
    check(status_, "receive samples");
    check(disabled, "disable the receiver");
}

// Passes a filled buffer on and returns the next one to fill, or null to end the stream.
void* RxStream::on_buffer_filled(bladerf*, struct bladerf_stream*, bladerf_metadata*, void* samples,
                                 std::size_t, void* user_data) {
    const Context& context = *static_cast<const Context*>(user_data);
    if (context.stopping) {
        return BLADERF_STREAM_SHUTDOWN;
    }
    void* next = context.pool->take();
    if (next == nullptr) {
        return samples;
    }
    const auto give_back = [pool = context.pool, samples](const std::byte*) { pool->put(samples); };
    const std::shared_ptr<const std::byte> data(static_cast<const std::byte*>(samples), give_back);
    context.blocks->push({data, context.pool->bytes_per_buffer()});
    return next;
}

} // namespace specan
