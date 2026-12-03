# HumTrace product requirements and delivery plan

## Beta v0.1 target

Windows and Linux desktop tool for inspecting audio recordings for repeatable electrical and electronic interference. A result must show measurements and settings, identify plausible patterns with qualified language, and avoid asserting a physical cause from frequency alone.

## v0.1 acceptance requirements

- Load PCM/float WAV; later add AIFF, FLAC and MP3 through a reviewed decoder dependency.
- Analyze mono and stereo independently, with bounded memory for long recordings.
- Provide overview metadata, waveform, spectrum, spectrogram, and finding timeline.
- Detect persistent narrowband tones and plausible 50/60 Hz harmonic candidates with frequency, level, local noise estimate, persistence and evidence components.
- Expose analysis settings and reproducibly export a versioned report.
- Handle invalid files and cancellation without modifying the source recording.
- Maintain a deterministic synthetic test suite with measurable frequency/level tolerances and false-positive negatives.
- Package and natively verify Windows and Linux artifacts before claiming either platform complete.

Detailed acceptance behavior is linked from the [design index](../design/index.md). In particular, v0.1 also requires input/report integrity metadata with bounded claims, keyboard and screen-reader access to measurements, no silent resampling/downmixing/alignment, and a validation corpus split by recording session/source to prevent leakage.

## Staged build order

1. **Core measurement (started):** streaming RIFF/WAVE PCM/float batches, one-sided spectrum, dBFS units, parabolic peak interpolation, and test harness.
2. **Interference measurements (partial):** local spectral-floor prominence, 50/60 harmonic-bin measurements, and a Welch PSD estimator (Hann, dBFS^2/Hz) with a median local noise floor and nominal 50/60 Hz PSD prominence are implemented. The PSD path is covered by synthetic tests only; its prominence threshold reuses the unvalidated `--prominence` setting. Off-nominal candidate tracking beyond the prototype peak tracks and validated real-recording fixtures remain.
3. **Timeline (partial):** the overlapping per-channel dominant-bin timeline and a prototype peak-track association are implemented: bounded top-N peaks per frame, nearest-frequency matching with configurable tolerance, maximum frame gap and minimum persistence, plus first-to-last drift. Track association is covered by synthetic tests only. Validated persistence thresholds, coverage/evidence rules, event intervals, split/merge lineage, a GUI track view, and evaluation on labeled recordings remain.
4. **File workflow (partial):** streaming decode, same-stream input-change checks, safe report staging, JSON measurements, cancellation/progress and CLI text comparison are implemented. Incremental large-report output, GUI comparison and full integrity metadata remain.
5. **Desktop application (partial):** background analysis, waveform/spectrum/spectrogram/timeline and frame table are implemented and offscreen-tested. Full zoom/pan, GUI track inspection, native accessibility and platform acceptance remain.
6. **Release hardening:** CI, sanitizer jobs, dependency/license audit, installers, native platform verification, user guide, beta notes.

Optional plugin, ENF matching, hardware troubleshooting suggestions, and signature library are outside the first release gate unless the core beta is already verified.

Deferred feature specs: [ENF](enf-analysis.md), [diagnostic guidance](diagnostic-guidance.md), [signature library](signature-library.md), and [plugin adapter](plugin-adapter.md). Each remains gated by separate research, validation, and licensing review; none is implied to be implemented by its specification.

Toolkit direction is provisionally Qt 6 Widgets, subject to the prototype gates and per-module license/SBOM review in [GUI toolkit decision research](../research/gui-toolkit-decision-research.md). This does not set the HumTrace product license.

## Initial non-goals

- Claiming a detected hum proves a ground loop or identifies equipment.
- Using ENF as a date, location, authentication, or provenance claim.
- Changing or cleaning the source audio.
- Publishing automated source-attribution probabilities without validated labeled data.
