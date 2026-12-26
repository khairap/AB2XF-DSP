#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <span>

namespace ab2xf {
// One producer and one consumer. Capacity divides the unsigned counter
// range so indexing stays continuous even when the counters roll over.
template<std::size_t Capacity>
class AudioRing {
    static_assert(std::has_single_bit(Capacity));
    static_assert(std::atomic<std::size_t>::is_always_lock_free);
    std::array<float, Capacity> samples_{};
    std::atomic<std::size_t> head_{0}, tail_{0};

public:
    // Return the accepted prefix length. Never overwrite unread audio.
    std::size_t write(std::span<const float> input) noexcept {
        const auto head = head_.load(std::memory_order_relaxed);
        const auto used = head - tail_.load(std::memory_order_acquire);
        const auto count = std::min(input.size(), Capacity - used);
        for (std::size_t i = 0; i < count; ++i)
            samples_[(head + i) % Capacity] = input[i];
        head_.store(head + count, std::memory_order_release);
        return count;
    }

    // Silence any underrun and return the number of actual samples.
    std::size_t read(std::span<float> output) noexcept {
        const auto tail = tail_.load(std::memory_order_relaxed);
        const auto ready = head_.load(std::memory_order_acquire) - tail;
        const auto count = std::min(output.size(), ready);
        for (std::size_t i = 0; i < count; ++i)
            output[i] = samples_[(tail + i) % Capacity];
        tail_.store(tail + count, std::memory_order_release);
        std::ranges::fill(output.subspan(count), 0.0f);
        return count;
    }
};
}
