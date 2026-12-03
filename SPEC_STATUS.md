# Spec status (docs/specs/product-requirements.md, docs/release/beta-checklist.md)

DONE = implemented and tested here; PARTIAL = some of it; MISSING = not started.

| Requirement | Status | Evidence / gap |
|---|---|---|
| Load PCM/float WAV | DONE | `src/wav.cpp`, `tests/test_wav.cpp`, `tests/fuzz_wav.cpp`. AIFF/FLAC/MP3 deferred by spec ("later"). |
| Mono/stereo independent, bounded memory | DONE | `src/analysis.cpp` streams windows; result cap `max_result_frames`; 10-min stereo run peaked ~11 MB RSS. |
| Overview metadata | DONE | CLI header, GUI summary, JSON `input`. |
| Waveform view | PARTIAL | Cached per-channel min/max envelope includes all samples and the final partial window; raw extrema and numeric accessible summary are tested. Full zoom/pan/range selection and native accessibility acceptance remain. |
| Spectrogram view | PARTIAL | Cached log-frequency max-hold view with dBFS legend, actual frame timing, channel switching and keyboard/mouse selection; `test_display` and GUI smoke pass. Linear scale, palette controls, full zoom/pan and detailed table equivalence remain. |
| Spectrum view | DONE | `gui/timeline_widget.cpp` `SpectrumWidget` (selected frame). Not visually reviewed by a human. |
| Finding timeline | PARTIAL | Per-frame harmonic-support bars + table in the GUI. Peak tracks (observed/missing frames, drift) exist in CLI output and JSON only, not the GUI; no event intervals. Synthetic-tested only (`tests/test_tracks.cpp`); thresholds unvalidated. |
| Persistent narrowband tone detection | PARTIAL | `find_spectral_peaks` + `associate_peak_tracks` (`src/tracks.cpp`) link top-N peaks across frames; synthetic tests only (`tests/test_tracks.cpp`, `test_core.cpp`). Tolerance/gap/persistence defaults are unvalidated against real recordings; no false-positive/negative measurement. |
| 50/60 Hz harmonic candidates w/ level, local floor, prominence | DONE (per frame) | `measure_harmonics`; persistence/evidence aggregation only in comparison summary. Also a whole-file Welch PSD (`src/psd.cpp`, dBFS^2/Hz) with 50/60 Hz prominence flags in CLI/JSON; synthetic-tested only, not shown in the GUI. |
| Exposed settings, versioned reproducible report | DONE | CLI `--frame-size/--threshold/--prominence`, GUI controls, schema 1.3. |
| Input hashes, build metadata, warnings in report | PARTIAL | SHA-256/size/version/warnings and same-stream input-change detection are tested. Build revision, platform/method metadata and full report-integrity specification remain. |
| Invalid files, cancellation, source preserved | DONE for tested paths | Core/CLI tests cover exclusive export staging, backup/input aliases and invalid inputs. GUI smoke covers failed/cancelled-open source protection and worker shutdown. Cancellation latency and adversarial I/O snapshot guarantees are not established. |
| Progress + cancel off the UI thread | DONE | `gui/main_window.cpp` worker thread. |
| Multi-file comparison | PARTIAL | `humtrace --compare` text summary; no GUI, no JSON. |
| No silent resample/downmix | DONE | Channels analyzed independently; nothing resampled. |
| Keyboard-only/screen-reader/contrast/high-DPI | PARTIAL | Accessible names, table equivalent, arrow-key timeline navigation. NOT tested with a screen reader or on high-DPI. |
| Labeled validation corpus (FP/FN) | MISSING | Needs real recordings; only synthetic tests exist. |
| Linux package | DONE (unsigned tarball) | `scripts/package_linux.sh`, smoke-tested. Qt not bundled (LGPL review). |
| Windows package | PARTIAL | Native PR CI builds/tests both CLI and Qt GUI; release workflow still packages CLI only. CI GUI EXEs are not a standalone deployment bundle; clean-machine acceptance remains. |
| CI / sanitizers / releases | DONE | `.github/workflows/`. TSan not used (core has no threads; GUI worker is exercised by smoke test only). |
| Dependency/license review | PARTIAL | `THIRD-PARTY-NOTICES`; Qt LGPL decision flagged to owner. |
| Docs match build | DONE | README, limitations, schema doc, checklist updated. |

Engineering evidence and unmerged-branch ownership: [NOTES.md](NOTES.md). Main's
schema 1.3 is not interchangeable with the competing schema 1.3 on PR #9.
The native CDL mark/home navigation/theme adaptation also remains incomplete.
