# Security review (AI-assisted; not an independent audit)

Scope: code added/changed on this branch (analysis engine, SHA-256, CLI, GUI, CI) plus the existing WAV parser exercised by fuzzing. Method: manual diff review, ASan/UBSan test + 600-case mutation fuzz (`tests/fuzz_wav.cpp`), negative CLI tests. Not covered: TSan, formal fuzzing (libFuzzer/AFL), Qt internals, Windows.

| ID | Sev | Finding | Fix / status | Verification |
|---|---|---|---|---|
| S1 | Low | `write_file_safely` wrote to predictable `<out>.tmp`; a pre-planted symlink would be followed. | Fixed: symlink at temp path is refused. | `tests/test_core.cpp` regression |
| S2 | Med | Report could overwrite the input recording via `--json same.wav`. | Fixed: `fs::equivalent` check before any write. | `test_core`, `test_cli.py` |
| S3 | Med | Unbounded memory for very long files/huge frame requests. | Fixed: frame size 4..65536 power of two, 16M-sample window cap, `max_result_frames` cap (200k). | `test_core` (cap, bad sizes); 10-min file ~11 MB RSS |
| S4 | Low | Header lies about data length / truncated files. | Parser rejects or warns; no crash under ASan/UBSan. | `test_core`, `fuzz_wav` (209 accepted / 391 rejected, 0 faults) |
| S5 | Low | Signal handler: only a lock-free atomic store. | Reviewed, OK. | code review |
| S6 | Low (open) | GUI spectrum re-reads the file after analysis; if it changed meanwhile, the plot reflects different bytes than the report hash. | Open, accepted for beta; re-hash on selection would fix. | none |
| S7 | Info (open) | JSON includes the absolute input path (may leak directory/user names). | Open; documented behavior of schema 1.x. | none |
| S8 | Low (open) | CI actions pinned by tag, not commit SHA; Windows job uses third-party `msys2/setup-msys2@v2` (pre-existing). | Open; permissions limited to `contents: read` except the publish job. | workflow review |
| S9 | Info | Qt is LGPL/GPL; not bundled in release archives. | Flagged to owner in THIRD-PARTY-NOTICES. | n/a |
| S10 | Info | SHA-256 is an original implementation. | Checked against 4 published vectors incl. 1M×'a'. | `test_core` |

No secrets were found in code, fixtures or workflows. No shell or SQL strings are built from input.

## 2026-12-02 follow-up

Independent agent source review covered the export, CLI and CMake changes; this is
still AI-assisted review, not an external security audit. Baseline-failing
regressions reproduced hard-linked temporary-file corruption, unsigned CLI
wrapping/fractional truncation, and locale-dependent invalid JSON.

- **S1/S2:** exclusive native temporary-file creation closes the check/open race
  for pre-existing temporary links. Staged backup publication avoids truncating
  existing backup hard links; output/backup aliases of the source are rejected.
  Existing temporary files are preserved on claim failure; owned temporary files
  are cleaned on later failure. This does not lock an adversarially writable
  parent directory or provide transactional multi-file/crash durability.
- **S3:** aggregate PSD segment size is checked across channels before allocation.
  Non-finite settings and malformed integer options are rejected explicitly.
- **Sanitizer coverage:** the old CMake directory options did not instrument the
  already-created core target. Target compile/link options now cover the parser,
  DSP and analysis code as well as executable consumers. Local leak checking is
  blocked by ptrace; native CI remains responsible for LeakSanitizer.
- **Report formatting:** a classic-locale stream keeps numeric JSON independent
  of the process locale; a deterministic custom-locale regression covers it.
- **Input changes:** hashing, analysis and verification share an opened stream.
  Digest and native identity/size/write-time comparisons invalidate tested content
  edits and path replacement, including restored timestamps. Deliberate transient
  swap-and-restore races still require an immutable acquisition snapshot to exclude.
- **GUI lifecycle:** failed/cancelled opens preserve the loaded report's source
  guard; completion joins the worker before enabling a new open. Cached waveform
  and spectrogram views use the analyzed data. The existing selected-frame spectrum
  still reopens a potentially changed recording after analysis (remaining S6).
- **Parser bounds:** reject duplicate `fmt ` chunks and more than 1,000,000 total
  RIFF chunks. Tests cover exact-limit multi-chunk decoding, unknown chunks and
  the existing strict padding/truncated-header policy.

The remaining selected-spectrum issue S6 and release/corpus/license gates remain
open until their own implementation and acceptance evidence is recorded.
