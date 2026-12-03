# HumTrace architecture overview

## Current data flow

`RIFF/WAVE stream -> decoder -> interleaved normalized samples -> per-channel overlapping frames -> Hann/radix-2 spectrum -> dominant-bin/harmonic timeline -> versioned JSON report`

## Modules

| Module | Public surface | Constraints |
|---|---|---|
| WAV decoder | `WavStreamReader`, `decode_wav` | File I/O only; no DSP; streaming interface returns bounded frame batches, convenience API loads all samples. |
| Spectrum | `analyze_spectrum`, `strongest_peak`, `measure_harmonics`, timeline analyzers | Pure computation; caller owns buffers; no audio callback use; FFT frame size must be a power of two. |
| Report | `serialize_report_json` | Serializes measurement results and settings; maps non-finite floats to JSON `null`; no file I/O. |
| CLI | `humtrace <input.wav>` | Presentation and orchestration only; must not alter input files. |

## Planned module boundaries

1. `audio_io`: streaming decode, format metadata, channel iteration.
2. `dsp`: windowing, FFT, PSD, peak detection, harmonic grouping, tracking, measurements.
3. `analysis`: per-channel timelines, comparison, evidence components and report model.
4. `report`: versioned JSON and human-readable outputs.
5. `app`: desktop UI and background job lifecycle.
6. `plugin`: optional adapter over the analysis library; no duplicated DSP.

Detailed contracts live in the [design index](../design/index.md). The next module split is: `dsp` for estimates, `analysis` for tracking/comparison, `audio_io` for bounded decoding, `report` for streamed versioned outputs, and an optional Qt app adapter. The Qt target must not enter the dependency-free core or CLI.

Keep the analysis core independent of JUCE and GUI state. Never run long-file analysis on a real-time audio callback. Every result should preserve units, analysis settings, channel identity, time range, and method/version metadata.

## Initial decisions

- Use a self-contained radix-2 FFT for the first dependency-free prototype; benchmark and compare with an established FFT library before release.
- Use a Hann window and coherent-gain-corrected one-sided peak-amplitude spectrum; apply parabolic interpolation in dB around the dominant bin for the reported peak estimate.
- Report `dBFS`; no calibration metadata exists to justify SPL or voltage.
- Label observed frequency energy directly; keep possible electrical-source explanations separate.
- Require both an absolute level and local spectral prominence for initial harmonic-bin support; defer probability/confidence percentages until there is a representative labeled corpus and held-out validation.

## Known architecture gaps

The CLI streams bounded audio windows, while the convenience `decode_wav` API loads the complete file. Reports and their timeline results grow with recording duration, subject to the retained-result cap. The decoder does not support RF64, WAVEFORMATEXTENSIBLE, or compressed codecs. The current timeline independently reports each frame's strongest bin, and a prototype track module (`tracks.hpp`) associates per-frame peaks within a channel; track settings are not validated on labeled recordings, and a streaming Welch PSD estimator (`psd.hpp`) summarizes averaged density with nominal 50/60 Hz prominence flags. None of these is calibrated detection evidence; PSD and track thresholds are unvalidated. Progress/cancellation and a Qt worker-based desktop viewer are implemented. The optional display module consumes the existing decoded samples/spectra, retains bounded waveform/spectrogram summaries outside serialized JSON, and does not change measurements. Incremental report output, advanced viewer interactions and validation remain incomplete; see the [design index](../design/index.md) and [status matrix](../../SPEC_STATUS.md).
