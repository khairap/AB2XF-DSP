#pragma once
#include <complex>
#include <cstddef>
#include <optional>
#include <span>
#include <vector>

namespace ab2xf {
enum class Mode { am, usb, lsb, cw };

struct ReceiverConfig {
    unsigned input_rate = 48000;
    unsigned decimation = 4;
    double if_hz = 11000;
    Mode mode = Mode::usb;
    double low_hz = 300;
    double high_hz = 3000;
    double cw_pitch_hz = 700;
    double cw_bandwidth_hz = 400;
    unsigned fir_taps = 321;
};

// Real IF -> complex channel filter -> decimate -> demodulated mono audio.
class Receiver {
public:
    explicit Receiver(ReceiverConfig cfg = {});
    [[nodiscard]] unsigned audio_rate() const noexcept;
    [[nodiscard]] std::optional<float> process(float sample) noexcept;
    void process(std::span<const float> input, std::vector<float>& output);
    void reset() noexcept;
private:
    ReceiverConfig cfg_;
    std::vector<std::complex<double>> taps_, history_;
    std::size_t head_ = 0;
    unsigned phase_count_ = 0;
    double nco_phase_ = 0, nco_step_ = 0, cw_phase_ = 0;
    double dc_x_ = 0, dc_y_ = 0, dc_r_ = 0;
};

struct LmsConfig {
    unsigned taps = 48;
    unsigned delay = 24;
    float step = 0.05f;
    float leakage = 0.00001f;
    float mix = 0.5f;
};

// Normalized LMS adaptive line enhancer. Predicted correlated component
// is blended with the original. This is not a universal speech denoiser.
class LmsDenoiser {
public:
    explicit LmsDenoiser(LmsConfig cfg = {});
    float process(float x) noexcept;
    void reset() noexcept;
private:
    LmsConfig cfg_;
    std::vector<float> weights_, history_;
    std::size_t head_ = 0;
};

class Notch {
public:
    Notch() = default;
    Notch(double sample_rate, double frequency, double bandwidth);
    void tune(double sample_rate, double frequency, double bandwidth);
    float process(float x) noexcept;
    void reset() noexcept;
private:
    double b0_ = 1, b1_ = 0, b2_ = 0, a1_ = 0, a2_ = 0;
    double z1_ = 0, z2_ = 0;
};

struct NotchConfig {
    unsigned sample_rate = 12000;
    unsigned fft_size = 2048; // power of two
    unsigned max_notches = 8;
    double min_hz = 250;
    double max_hz = 3200;
    double bandwidth_hz = 25;
    double threshold_db = 25; // above median spectrum
    unsigned acquire_frames = 3;
    unsigned release_frames = 5;
    double protected_hz = 0; // zero disables protected region
    double protected_width_hz = 0;
};

class AutoNotch {
public:
    explicit AutoNotch(NotchConfig cfg = {});
    float process(float x) noexcept;
    void reset() noexcept;
    [[nodiscard]] std::vector<double> active_frequencies() const;
private:
    struct Track {
        double hz = 0;
        unsigned hits = 0, misses = 0;
        bool seen = false, active = false;
        float wet = 0;
        Notch filter;
    };
    void analyze() noexcept;
    NotchConfig cfg_;
    std::vector<float> frame_, window_, power_, scratch_;
    std::vector<std::complex<double>> fft_;
    struct Peak { double hz, strength; };
    std::vector<Peak> peaks_; // reserved before processing
    std::vector<Track> tracks_;
    std::size_t used_ = 0;
};
}
