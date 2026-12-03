# Beta v0.1 release checklist

Current status: **beta prerelease candidate (v0.1.0-beta.1)**; see SPEC_STATUS.md and NOTES.md for current evidence and unchecked items. Streaming WAV/core/CLI, a Qt desktop viewer and Linux packaging exist. Historical CI on `4727aa2` is not evidence for later GUI or integrated changes; use the current PR's native checks. Windows release packaging remains CLI-only.

- [~] GUI is navigable (partial: functional; not human-reviewed), responsive, and shows progress/cancellation.
- [ ] Audio loading supports advertised formats; long-file analysis and report serialization have validated memory bounds.
- [ ] Mono/stereo findings include verified frequency, level, time, harmonics, noise-floor/SNR evidence, and qualified explanation.
- [~] Spectrum, waveform, spectrogram and frame timeline are implemented and visually inspected in offscreen Linux screenshots; advanced interactions and native human acceptance remain.
- [ ] Multi-file comparison is implemented and reproducible.
- [x] Versioned JSON measurement export is extended with input hashes, provenance/build metadata, warnings, and schema compatibility tests.
- [x] Invalid/unsupported input handling and source preservation are tested.
- [x] Resampling, alignment, channel selection, and preprocessing are explicit and recorded; no silent transform occurs.
- [ ] Keyboard-only inspection, screen-reader summaries/tables, focus visibility, contrast, and high-DPI layout pass on the packaged applications.
- [ ] Labeled validation corpus demonstrates documented false-positive/false-negative and measurement-error results.
- [ ] Required license and third-party notices are reviewed and included.
- [ ] Linux and Windows native builds and packaged artifacts are tested.
- [ ] CI, sanitizer, static checks, dependency review, and release notes are complete.
- [ ] User guide and known limitations match the actual shipped build.

The 50/60 Hz evidence must not be presented as proof of a ground loop, location, device, recording date, or authenticity.
