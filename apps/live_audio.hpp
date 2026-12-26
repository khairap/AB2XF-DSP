#pragma once
#include "ab2xf/audio_ring.hpp"
#include "ab2xf/dsp.hpp"
#include <array>

namespace ab2xf {
class LiveAudio {
    AudioRing<8192> capture_, playback_;
    Receiver receiver_;
public:
    explicit LiveAudio(Mode mode)
        : receiver_(ReceiverConfig{.decimation=1, .mode=mode}) {}

    // Callback thread only. Report a short transfer to the caller.
    bool exchange(std::span<const float> in, std::span<float> out) noexcept {
        const auto sent = playback_.read(out);
        const auto received = capture_.write(in);
        return sent == out.size() && received == in.size();
    }

    // DSP thread only. A short output write drops the excess.
    std::size_t pump(std::size_t& dropped) noexcept {
        std::array<float, 512> block;
        const auto n = capture_.read(block);
        auto samples = std::span(block).first(n);
        for (auto& x : samples)
            x = std::clamp(*receiver_.process(x) * 0.25f, -1.f, 1.f);
        dropped += n - playback_.write(samples);
        return n;
    }
};
}
