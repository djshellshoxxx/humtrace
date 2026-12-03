# HumTrace

<!-- CDL branding -->
<p><a href="https://djshellshoxxx.github.io/circuitdriftlabs/"><img src="branding/cdl-mark.svg" width="40" height="40" alt="Circuit Drift Labs"></a></p>

**[Circuit Drift Labs](https://djshellshoxxx.github.io/circuitdriftlabs/)** · [All projects](https://djshellshoxxx.github.io/circuitdriftlabs/#projects) · [Branding guide](CDL-BRANDING.md)
<!-- /CDL branding -->

HumTrace is a Circuit Drift Labs audio interference analysis project. The repository contains an offline C++ prototype and research/specification set.

## Current prototype

- Reads RIFF/WAVE PCM integer audio (8/16/24/32-bit) and IEEE float audio (32/64-bit).
- Reports sample rate, channels, bit depth, duration, and FFT resolution.
- Computes a Hann-windowed, one-sided spectrum per channel in overlapping frames and reports each frame's strongest non-DC component with its start time.
- Reports nominal 50/60 Hz harmonic-bin measurements with absolute level and local-prominence thresholds.
- Associates up to N spectral peaks per frame (default 8) into per-channel tracks by nearest-frequency matching with a frequency tolerance, bounded frame gap and minimum persistence; each track reports observed/missing frames, frequency and level statistics and first-to-last drift. Synthetic-tested only; thresholds are unvalidated.
- Estimates a per-channel Welch PSD (Hann; segment defaults to the analysis frame, 50% overlap; streaming over every sample, bounded memory) in dBFS^2/Hz, with a median local noise floor and prominence flags for nominal 50/60 Hz harmonics. The PSD unit differs from the peak-amplitude dBFS used elsewhere. Synthetic-tested only; not a validated detector.
- Exports versioned JSON measurements (schema 1.3) while keeping observed energy separate from source attribution.

This is a **beta (v0.1.0-beta.1)** with a command-line tool and a basic Qt desktop viewer. The viewer has spectrum, waveform and logarithmic spectrogram tabs, independent channel selection and keyboard navigation. Waveform and spectrogram data are cached during analysis with a 64 MiB aggregate budget; enabling them does not change exported measurements. Linux builds and offscreen GUI tests are verified locally; native Windows CLI/GUI verification is a required PR CI gate. A GUI view of tracks, full zoom/pan, native accessibility acceptance and a validated real-recording corpus remain incomplete. The CLI streams WAV audio through bounded rolling analysis windows, but retains the generated timeline and JSON report in memory; `decode_wav` remains an in-memory convenience wrapper. The per-frame timeline is independent; the separate peak-track association is a prototype covered by synthetic tests only, with unvalidated default settings, and has no event-boundary logic beyond observed spans. JSON output is a measurement export, not a forensic chain-of-custody report. There is no plugin. See [SPEC_STATUS.md](SPEC_STATUS.md) for exactly what is and is not done.

## Build and test

Requires a C++20 compiler and `make`.

```sh
make && make test                       # CLI only, no dependencies
build/humtrace recording.wav --json analysis.json [--frame-size 8192 --threshold -60 --prominence 10]
build/humtrace recording.wav --peaks-per-frame 8 --track-tolerance-hz 1 --track-max-gap-frames 1 --track-min-frames 3
build/humtrace recording.wav --psd-segment-size 8192 --psd-hop-size 4096
build/humtrace --compare a.wav b.wav
# CLI + Qt 6 GUI + ctest (needs cmake, ninja, qt6-base-dev):
cmake -S . -B build-cmake -G Ninja && cmake --build build-cmake && ctest --test-dir build-cmake
```

Reports never overwrite the input; an existing report is kept as `.bak`. Ctrl-C cancels.
Report export refuses existing `.tmp`/`.bak.tmp` paths and symbolic-link output or
backup paths; remove only stale files you have inspected before retrying. Backups
are staged and replaced without truncating other files linked to an earlier backup.
Count options require unsigned whole numbers; `--frame-size 0` selects the automatic
window. JSON measurements use a decimal point regardless of regional settings.
Hashing, decoding and verification use one opened input stream; detected byte or
file-identity changes invalidate the result. This is change detection, not an
immutable acquisition snapshot. The cached waveform/spectrogram retain the
analyzed data; the selected-frame spectrum still reopens the recording and can
reflect later edits. The WAV reader rejects duplicate format chunks and files
with more than 1,000,000 total chunks.

## Design notes

- [Complete design and build index](docs/design/index.md)
- [DSP algorithm research](docs/research/dsp-algorithms.md)
- [GUI toolkit decision research](docs/research/gui-toolkit-decision-research.md)
- [Architecture and module contracts](docs/architecture/overview.md)
- [Requirements and staged delivery](docs/specs/product-requirements.md)
- [Desktop GUI and visual design](docs/specs/gui.md)
- [JSON report schema](docs/modules/report-schema-v1.md)
- [Known limitations](docs/user-guide/limitations.md)

## Measurement interpretation

Levels are peak-amplitude dBFS calculated from normalized decoded samples. They are not SPL or voltage measurements. Similarity to 50/60 Hz harmonic patterns does not prove a ground loop or identify a device, location, or recording origin.
