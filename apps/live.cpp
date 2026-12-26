#include "live_audio.hpp"
#include <portaudio.h>
#include <charconv>
#include <csignal>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
volatile std::sig_atomic_t stopping = 0;
void stop(int) { stopping = 1; }
void check(PaError result) {
    if (result < 0) throw std::runtime_error(Pa_GetErrorText(result));
}
struct Session {
    PaStream* stream = nullptr;
    Session() { check(Pa_Initialize()); }
    ~Session() {
        if (stream) Pa_CloseStream(stream);
        Pa_Terminate();
    }
};
struct State {
    ab2xf::LiveAudio audio;
    unsigned long short_blocks = 0, host_events = 0;
};
int callback(const void* input, void* output, unsigned long n,
             const PaStreamCallbackTimeInfo*, PaStreamCallbackFlags flags,
             void* context) noexcept {
    auto& state = *static_cast<State*>(context);
    if (flags) ++state.host_events;
    if (!state.audio.exchange({static_cast<const float*>(input), n},
                              {static_cast<float*>(output), n}))
        ++state.short_blocks;
    return paContinue;
}
PaStreamParameters device(std::string_view id, bool input) {
    int index = -1;
    auto end = id.data() + id.size();
    auto parsed = std::from_chars(id.data(), end, index);
    auto info = Pa_GetDeviceInfo(index);
    if (parsed.ec != std::errc{} || parsed.ptr != end || !info ||
        (input ? info->maxInputChannels : info->maxOutputChannels) < 1)
        throw std::invalid_argument("Invalid device for selected direction. Use --list.");
    return {index, 1, paFloat32, input ? info->defaultLowInputLatency :
                                      info->defaultLowOutputLatency, nullptr};
}
ab2xf::Mode mode(std::string_view name) {
    using ab2xf::Mode;
    if (name == "usb") return Mode::usb;
    if (name == "lsb") return Mode::lsb;
    if (name == "am") return Mode::am;
    if (name == "cw") return Mode::cw;
    throw std::invalid_argument("Expected usb, lsb, am or cw");
}
}

int main(int argc, char** argv) try {
    if (argc == 2 && std::string_view(argv[1]) == "--list") {
        Session session;
        int count = Pa_GetDeviceCount();
        check(count);
        std::cout << "ID  In  Out  Host / Device (" << count << " devices)\n";
        for (int i = 0; i < count; ++i) {
            auto d = Pa_GetDeviceInfo(i);
            std::cout << i << "   " << d->maxInputChannels << "   "
                      << d->maxOutputChannels << "    "
                      << Pa_GetHostApiInfo(d->hostApi)->name << " / " << d->name << '\n';
        }
        return 0;
    }
    if (argc != 4) {
        std::cerr << "Usage: ab2xf_live --list | INPUT_ID OUTPUT_ID usb|lsb|am|cw|--check\n";
        return 2;
    }
    const bool probe = std::string_view(argv[3]) == "--check";
    State state{ab2xf::LiveAudio(probe ? ab2xf::Mode::usb : mode(argv[3]))};
    Session session;
    auto in = device(argv[1], true), out = device(argv[2], false);
    if (Pa_GetDeviceInfo(in.device)->hostApi != Pa_GetDeviceInfo(out.device)->hostApi)
        throw std::invalid_argument("Choose devices on the same host API");
    check(Pa_IsFormatSupported(&in, &out, 48000));
    if (probe) {
        std::cout << "48 kHz mono duplex format supported\n";
        return 0;
    }
    PaStream* stream = nullptr;
    check(Pa_OpenStream(&stream, &in, &out, 48000, 512, paNoFlag, callback, &state));
    session.stream = stream;
    std::signal(SIGINT, stop);
    check(Pa_StartStream(stream));
    std::cout << "Receiving 11 kHz IF at 48 kHz. Ctrl+C stops playback.\n";
    std::size_t dropped = 0;
    while (!stopping) {
        int active = Pa_IsStreamActive(stream);
        check(active);
        if (!active) throw std::runtime_error("Audio stream stopped unexpectedly");
        if (!state.audio.pump(dropped)) Pa_Sleep(1);
    }
    check(Pa_StopStream(stream));
    std::cout << "Short blocks (including startup): " << state.short_blocks
              << ", host events: " << state.host_events
              << ", dropped output samples: " << dropped << '\n';
} catch (const std::exception& error) {
    std::cerr << "Error: " << error.what() << '\n';
    return 1;
}
