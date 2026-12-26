#pragma once
#ifdef AB2XF_WITH_CODEC2
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>
namespace ab2xf {
// Codec 2 speech frames: mono signed PCM16 at 8000 Hz.
// Caller performs sample-rate conversion and framing.
class Codec2 {
public:
    explicit Codec2(unsigned bit_rate=1300);
    ~Codec2();
    Codec2(const Codec2&)=delete;
    Codec2& operator=(const Codec2&)=delete;
    [[nodiscard]] std::size_t samples_per_frame() const noexcept;
    [[nodiscard]] std::size_t bits_per_frame() const noexcept;
    [[nodiscard]] std::size_t bytes_per_frame() const noexcept;
    std::vector<std::uint8_t> encode(std::span<const std::int16_t> pcm);
    std::vector<std::int16_t> decode(std::span<const std::uint8_t> frame);
private:
    void* encoder_=nullptr;
    void* decoder_=nullptr;
    std::size_t samples_=0,bits_=0;
};
}
#endif
