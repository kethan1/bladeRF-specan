#pragma once

#include <cstddef>
#include <new>
#include <vector>

namespace specan {

// Allocates memory suitably aligned for any vector instruction.
template <typename T> struct AlignedAllocator {
    using value_type = T;
    static constexpr std::align_val_t ALIGNMENT{64};

    AlignedAllocator() = default;
    template <typename U> AlignedAllocator(const AlignedAllocator<U>&) noexcept {}

    T* allocate(std::size_t count) {
        return static_cast<T*>(::operator new(count * sizeof(T), ALIGNMENT));
    }
    void deallocate(T* data, std::size_t) noexcept {
        ::operator delete(data, ALIGNMENT);
    }

    bool operator==(const AlignedAllocator&) const = default;
};

template <typename T> using AlignedVector = std::vector<T, AlignedAllocator<T>>;

} // namespace specan
