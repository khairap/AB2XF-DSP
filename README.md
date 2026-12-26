# AB2XF DSP — v0.1.0

A portable C++20 radio DSP engine for the Ten-Tec RX-320 11 kHz low IF and
audio-only receivers. The offline CLI and DSP core are dependency-free.
An optional PortAudio application supports live 11 kHz IF monitoring.

## Build on Windows

Install CMake and a C++20 compiler (e.g. Visual Studio 2022 with the Desktop
development with C++ workload). Open Developer PowerShell and run from the
repository root:

    cmake -S . -B build
    cmake --build build --config Release
    ctest --test-dir build -C Release --output-on-failure

With Visual Studio's multi-configuration generator the executables normally
appear in build/Release. For Ninja or Makefiles they normally appear in build.

    .\build\Release\ab2xf_cli.exe synth if.wav
    .\build\Release\ab2xf_cli.exe rx if.wav audio.wav usb --notch --protect 700 --lms

Use your RX-320 recording instead of if.wav for the second command. The WAV
input must be mono, little-endian PCM16, normally sampled at 48000 Hz.
Check input level and use a line-input interface appropriate to the receiver;
avoid clipping. No IF capture hardware has been tested in this milestone.

## Optional live receiver

Install PortAudio development files or use a local prefix such as
`out/audio`. With the Windows tools on PATH, run in PowerShell

    cmake -S . -B out/live -G Ninja -DCMAKE_BUILD_TYPE=Release -DAB2XF_WITH_PORTAUDIO=ON -DCMAKE_PREFIX_PATH="$PWD/out/audio"
    cmake --build out/live
    ctest --test-dir out/live --output-on-failure
    .\live.cmd --list
    .\live.cmd 1 4 --check

The launcher adds the local PortAudio and MinGW DLL directories to PATH
for this process. Replace example IDs 1 and 4 with your IF input and output
from the same host API. IDs can change. The check queries 48 kHz mono
duplex support without starting a stream. Use a suitable line-level IF
interface and start with low playback volume. Avoid microphone feedback.

    .\live.cmd 1 4 usb

Choose usb, lsb, am or cw. Stop with Ctrl+C. The callback transfers
512-frame blocks through two rings. The DSP runs at 48 kHz without
decimation, with fixed 0.25 output gain and clipping at full scale.
LMS and automatic notch options remain offline only. Short blocks include
initial silence while the first samples are processed.

PortAudio v19.7.0 is an optional external dependency. Include its copyright
and permission notice when redistributing the library.

## Build on Linux or WSL

    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build -j
    ctest --test-dir build --output-on-failure
    ./build/ab2xf_cli synth if.wav
    ./build/ab2xf_cli rx if.wav audio.wav usb --notch --protect 700 --lms

Without CMake, GCC or Clang can build the baseline directly:

    mkdir -p build
    g++ -std=c++20 -O2 -Iinclude src/dsp.cpp src/wav.cpp tests/tests.cpp -o build/ab2xf_tests
    ./build/ab2xf_tests
    g++ -std=c++20 -O2 -Iinclude src/dsp.cpp src/wav.cpp apps/dsp_cli.cpp -o build/ab2xf_cli

## CLI

    ab2xf_cli synth IF.wav
    ab2xf_cli rx IF.wav audio.wav [am|usb|lsb|cw] [--if HZ] [--lms] [--notch] [--protect HZ]
    ab2xf_cli audio input.wav output.wav [--lms] [--notch] [--protect HZ]

Use the audio subcommand for an analog receiver with only an audio output.
The IF path defaults to 11 kHz and decimates by 4; at 48 kHz input it outputs
12 kHz mono. Adjust ReceiverConfig in code to choose other parameters.
Automatic notch is rejected in CW mode in the CLI; the library supports a
protected frequency region for experiments. Start with all adaptive stages
disabled, compare with the original, and enable one at a time. The synthetic
demo has a wanted 700 Hz tone; --protect 700 protects a 120 Hz band centered
on it. On actual speech, persistent harmonics can be false positives.

## Signal flow

    48 kHz real IF
       -> complex digital mixer
       -> complex Blackman-window FIR (channel select / anti-alias)
       -> decimation by four
       -> AM envelope / SSB / CW product detector
       -> optional automatic multi-notch
       -> optional normalized LMS adaptive line enhancer
       -> 12 kHz WAV output

The FIR length and cutoff/edges are configurable. At default settings the
filter has nominal passband edges of 300 and 3000 Hz in USB/LSB. These are
design cutoff edges, not guaranteed flat-passband boundaries. CW uses a
400 Hz centered channel filter with a 700 Hz audio pitch. Real IF must have
room for the selected channel on both sides of Nyquist.

## DSP modules

- Receiver: stateful real-to-complex mixing, complex FIR, decimation, USB/LSB,
  AM envelope with DC blocking, CW offset.
- LmsDenoiser: delayed-reference normalized LMS line enhancer; configurable
  tap count, reference delay, adaptation step, leakage, and dry/wet mix.
  This can emphasize correlated signals but may alter intelligibility of
  speech; it is experimental for speech.
- Notch: tunable second-order IIR notch.
- AutoNotch: Hann-window radix-2 FFT, median spectrum threshold, interpolated
  persistent peaks, up to eight tunable notches by default, release and fade,
  optional protected band. False detection of voiced speech harmonics is
  possible. Detector uses non-overlapping frames; default acquisition is
  about 0.51 seconds at 12 kHz. Notch width is approximate; high-frequency
  digital biquad warping is not compensated in this initial design.
- WAV: mono PCM16 import and export, with clipped output.
- Codec 2: optional independent frame encoder/decoder adapter using upstream
  libcodec2. No proprietary AMBE code or bitstream compatibility.

The per-sample core paths do not allocate on the heap after construction.
The FFT and track update run synchronously when a frame fills; real-time
callback deadline behavior still needs testing. Public objects are not
thread-safe. Configure them before starting a stream.

## Optional Codec 2

Install libcodec2 and its development headers separately, then configure:

    cmake -S . -B build-codec -DAB2XF_WITH_CODEC2=ON
    cmake --build build-codec --config Release
    ctest --test-dir build-codec -C Release --output-on-failure

If CMake cannot find the library, pass CODEC2_INCLUDE_DIR and CODEC2_LIBRARY.
See https://github.com/drowe67/codec2. The adapter accepts exactly one frame
of 8 kHz mono signed 16-bit PCM, returns the encoded bytes, and decodes one
frame back to PCM. The 3200, 2400, 1300 and (when exposed by the installed
headers) 700 bit/s modes are mapped. Encoded frames are individually
byte-padded; actual storage/transport rate may exceed the nominal codec
payload rate. Codec 2 is separate and LGPL-2.1 licensed.

Codec 2 headers/library were not installed in our build environment, so this
optional adapter has not been compiled or linked against a real Codec 2 build.
Resampling 12 kHz audio to 8 kHz, speech frame transport, and codec CLI
integration are next milestones. Do not send compressed voice in place of
uncompressed test signals for measurement of CW or arbitrary audio.

## Validation

The initial baseline has been compiled using GCC 14 with C++20 and
-Wall -Wextra -Wpedantic. Synthetic tests cover USB/LSB rejection,
AM and CW demodulation, sample count, LMS tone/noise error reduction,
single and dual notch rejection, protected tones, stale notch release,
and WAV roundtrip. These are synthetic tests, not measured RF performance.
Windows Release builds also passed CTest with GCC 16.2, Ninja and CMake 4.5.

The standalone `AudioRing<N>` in `ab2xf/audio_ring.hpp` buffers mono float
samples between one producer and one consumer. Use a power-of-two capacity.
Writes return the accepted sample count. Reads zero-fill any shortfall and
return the number of buffered samples consumed. Synthetic tests cover ordering,
wraparound, overflow and underrun. Synthetic live-path tests verify USB
tone recovery and opposite sideband rejection. Device enumeration and
format queries were checked on Windows. Hardware streaming is unverified.

## Next milestones

1. Verify live RX-320 streaming and measure latency and dropouts.
2. Configurable audio low/high-pass, AGC and impulse blanking.
3. Codec 2 sample-rate conversion, encode/decode CLI, frame transport and tests.
4. Off-air RX-320 captures for objective testing; tune LMS and notch logic.
5. C ABI, Python bindings and optional GNU Radio blocks.
6. Optional RX-320 serial control and multichannel CW scanner integration.

No repository license has been assigned yet. Choose one before publishing.
