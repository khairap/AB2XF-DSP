# AB2XF DSP development guide

- Goal: lightweight C++20 DSP engine, usable standalone or as a GNU Radio
  or embedded component. Use the RX-320 11 kHz real IF as reference.
- Core DSP must not depend on GUI, hardware APIs, or Python.
- Keep third-party libraries optional until a feature specifically needs them.
- Preserve configuration validation and stateful streaming behavior.
- Avoid allocations, locks, and I/O in per-sample processing.
- Use CMake/CTest and add deterministic synthetic tests for new algorithms.
- Run the existing tests before and after changes. Never represent synthetic
  results as off-air measurements. Keep README status accurate.
- No proprietary AMBE implementation or copied WDSP code; review licenses
  before incorporating external code.
- Prefer small reviewable changes; do not commit/push without user direction.
