#pragma once
#include <filesystem>
#include <span>
#include <vector>
namespace ab2xf {
struct Wave {
    unsigned sample_rate;
    std::vector<float> samples;
};
// Baseline offline WAV interface: little-endian PCM16, mono only.
Wave read_wav(const std::filesystem::path& path);
void write_wav(const std::filesystem::path& path, unsigned rate, std::span<const float> samples);
}
