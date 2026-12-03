# Notes
- Core is UI-free (`include/humtrace`, `src/`); CLI and Qt GUI (`gui/`) only call `analysis.hpp`.
- Build: `make test` (CLI, no deps) or `cmake -G Ninja` (adds Qt GUI + ctest + JUnit).
- Pitfall: modal QMessageBox inside a worker-completion slot hangs headless tests; errors go to the summary label instead.
- Pitfall: keep the QThread pointer local in lambdas; a second `openFile` can replace `thread_` before the first thread's `finished` fires.
- Perf: replacing the recurrence twiddles with a strided table made analysis ~2x SLOWER (13 s -> 24 s on 10 min stereo 48 kHz); reverted. FFT is ~85% of time (gprof). Remaining option: real-FFT packing; not needed for beta.
- mingw with `-std=c++20` lacks `M_PI`; use `std::numbers::pi`.

## Engineering ledger — 2026-12-02

Baseline: `main` at `918ef2788b4d21f3671e396897afc456efc009e7`. Main CI
`46855263334` passed Linux/sanitizers but failed the Windows symlink fixture.
The existing PR #12 branch is the integration vehicle for export safety,
strict CLI settings, locale-independent JSON, input integrity, bounded audio
views, parser hardening and build/test corrections. Its checks and description
record the latest remote integration status; local acceptance is recorded below.

- Reproduced source corruption through a pre-existing hard-linked `.tmp` file.
  Exclusive temporary creation and staged backup replacement now protect input,
  unrelated linked files and previous reports. Only known Windows symlink
  capability/permission errors may skip the symlink fixture; other tests remain required.
- Reproduced fractional frame-size truncation and negative unsigned-count wrapping.
  Counts now require unsigned integer syntax and finite measurement options fail
  during parsing. API thresholds and aggregate per-channel PSD allocations are checked.
- Reproduced invalid JSON under a custom comma-decimal/digit-grouping locale;
  report serialization now uses the classic locale.
- Reproduced accepted input edits with restored timestamps. Hashing, analysis and
  final verification now share one stream, with native identity/size/time checks.
  Same-byte pathname replacement is also covered. These checks are not an immutable
  acquisition snapshot against deliberately timed swap-and-restore operations.
- Recovered waveform/spectrogram views from #11 without changing serialized
  schema 1.3. Tests cover all-sample waveform tails, bounded caches, exact
  spectrogram grouping, stereo switching, keyboard/click navigation and identical
  JSON with displays enabled/disabled. Fixed failed/cancelled-open source protection
  and joined completed GUI workers before publishing completion.
- Recovered duplicate-format rejection and a 1,000,000-total-chunk limit from #9.
  Both guards failed on baseline before repair. Exact-limit valid multi-data-chunk
  decoding, padding, trailing-header rules and the existing mutation corpus pass.
- Confirmed the former CMake sanitizer option omitted core objects. Compile and
  link sanitizer flags now apply to the core and its consumers. Qt Test is only
  required when building tests. Windows PR CI retains strict Make tests and adds
  native Qt GUI build/offscreen tests, recovered from PR #11's workflow.
- Local integrated Release CLI/Qt build and all **10 CTest tests passed**, including
  the 600-case WAV mutation harness and CLI regressions. Production GUI configure
  without Qt Test passed. Native Windows results belong to the exact candidate's
  PR checks; no native acceptance is inferred from local Linux execution.
  Local LeakSanitizer cannot run under the execution container's ptrace; this is
  not a successful leak check. Native CI keeps leak detection enabled.
- The integrated core's **9 ASan/UBSan CTest suites passed** locally with
  `ASAN_OPTIONS=detect_leaks=0`; compile commands confirm the core is instrumented.
  Three generated reports (PSD present/absent and filtered tracks) validated
  against the published JSON Schema. Linux tarball packaging and extracted CLI/GUI
  smoke passed. Independent agents reviewed core, display, parser and CI changes;
  Linux offscreen screenshots were inspected and clipping defects corrected.

### Consolidation boundaries and next execution

- PR #11 (`624a87a`) is partially recovered: waveform/spectrogram views and native
  GUI CI are in this candidate. Its comparison and incompatible track UI work
  remain unmerged; the branch must be preserved. Main's `PeakTrack`/Welch model
  remains canonical. The display, core safety and fresh WAV workers completed
  their assignments; no worker owns an unfinished edit at this checkpoint.
- Core spectrum reads now enforce the aggregate sample cap. Later edits to the
  source can still change the selected-frame spectrum; cached waveform/spectrogram
  data do not reopen the source. Keep this remaining integrity gap explicit.
- PR #9 (`dc59b58`) preserves PR #1/#6 and the codex completion, streaming, paged
  and tracking branches, but is **not integrated into main**. Its report also says
  schema 1.3 while using incompatible fields (`input.bytes` versus main's
  `input.size_bytes`, different tracking/PSD structures). A migration/compatibility
  design is required before recovering its disk-backed workflow or verifier.
- PR #11's older `ToneTrack.end_sample` includes window duration; main's
  `PeakTrack.end_sample` is the last observed window start. Preserve that distinction.
- The unmerged `claude/gifted-pasteur-alyrdg` branch (`642077a`) contains unique
  WAV/extensible/RF64/BW64 hardening. PR #7/#8 also retain unique work. Preserve them.
- PR #3/#5 were superseded by merged #13/#14, but keep their branches until an
  explicit equivalence check. Older wiki PR #2/#4 need a documentation reconciliation.

Next worker: fetch current refs; reuse PR #12 if open, or start from its merged
main without duplicating this work;
run Release GUI/core CTest, full-core ASan/UBSan, strict Make tests and package
smoke, then merge only after independent review and native CI pass. Continue
with selected-frame source consistency, canonical-model track/PSD GUI inspection
and report-streaming/schema migration design. Never replace
main wholesale with #9/#11 or label their incompatible report formats equivalent.
Keep product licensing, representative held-out recordings and native human
accessibility/clean-machine acceptance as explicit release gates.
The native CDL mark/home navigation/theme mapping, advanced plot interactions,
GUI comparison, full report metadata/redaction and Windows deployment bundle
are also unfinished. Do not start deferred ENF/source attribution or plugins.
