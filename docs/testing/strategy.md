# Testing strategy and current evidence

## Current automated tests

`make test` compiles with C++20, `-Wall -Wextra -Wpedantic -Wconversion -Werror` and runs:

- Spectrum frequency/level for a known exact-bin sine.
- Parabolic interpolation for a 60.4 Hz off-bin sine, with measured tolerance of 0.1 Hz and 0.25 dB.
- Rejection of a non-power-of-two FFT input.
- Thresholded measurements for a two-harmonic synthetic signal.
- Per-frame nominal 50/60 Hz harmonic-bin measurements with absolute and local-prominence thresholds.
- Timeline timestamps and dominant-frequency change across two frames.
- Silence representation without a fabricated peak frequency.
- WAV metadata and 16-bit PCM normalization.
- 24-bit sign extension, IEEE float32 decoding, odd chunk padding, bounded batches, and multiple data chunks.
- Rejection of non-WAVE input.
- Report schema versioning, path escaping, non-finite JSON values, and measurement-field serialization.
- End-to-end CLI analysis of independent stereo tones, rolling-window timestamps, JSON output parsing, and invalid-file errors.
- Welch PSD (`tests/test_psd.cpp`): segment and hop accounting, tone-bin placement, 50/60 Hz prominence, one-shot versus chunked streaming equality, and rejection of invalid settings.
- Peak tracks (`tests/test_tracks.cpp`): steady, two-tone and drifting tones, noise-only input, one-frame gap bridging, minimum persistence, rejection of out-of-order frames, and rejection of a non-finite tolerance.
- Core (`tests/test_core.cpp`): SHA-256 vectors, progress and cancellation, invalid files and settings, and output safety (refuses to overwrite the input, keeps a `.bak` of an existing report, refuses a symlinked temp path).
- WAV mutation fuzzing (`tests/fuzz_wav.cpp`): 600 mutated inputs, each decoded or rejected with a handled error.

The CLI was manually run against generated mono 60/120 Hz, two-second frequency-change, and stereo 50/60 Hz fixtures. It reported the expected channel-specific components and timestamps. JSON output was parsed with Python's standard JSON parser and harmonic support counts were checked.

AddressSanitizer and UndefinedBehaviorSanitizer builds of the spectrum, WAV, and report test executables passed locally with `ASAN_OPTIONS=detect_leaks=0`. LeakSanitizer could not run in this container because its process-inspection attempt fails; this is an environment limitation, so leak checking remains open. CI has a sanitizer job for all current test executables.

GitHub Actions run `37762099089` passed on commit `4727aa2`: Linux build/tests, Windows MSYS2/UCRT build/tests, and Linux AddressSanitizer/UndefinedBehaviorSanitizer tests. This verifies the CLI/core toolchains; it does not verify native GUI packaging or installers.

## Required before beta

- PCM 8/16/24/32 and IEEE float 32/64 fixtures; stereo, extensible, multichannel, malformed and truncated inputs.
- Fractional-bin, off-nominal 50/60 Hz, drift, close tones, broadband noise, silence, DC, bursts, clipping, and low-SNR tests.
- Precision/recall and frequency/amplitude error on labeled development and held-out recordings.
- Stable report round-trip/schema tests, cancellation/progress tests, and long-file bounded-memory tests.
- Linux and Windows native CI; macOS only when a native environment is available.
- Sanitizer coverage where supported, dependency/license scan, and reproducible package smoke tests.

Do not use passing synthetic tests as proof of classifier accuracy or field performance.
