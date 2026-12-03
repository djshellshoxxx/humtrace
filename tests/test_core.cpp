#include "humtrace/analysis.hpp"
#include "humtrace/compare.hpp"
#include "humtrace/sha256.hpp"

#include <atomic>
#include <chrono>
#include <cmath>
#include <numbers>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <string>
#include <vector>

namespace fs = std::filesystem;
namespace {
void require(bool condition, const char* message) {
    if (!condition) { std::cerr << "FAIL: " << message << '\n'; std::exit(1); }
}

std::string sha(const std::string& text) {
    humtrace::Sha256 h;
    h.update(reinterpret_cast<const unsigned char*>(text.data()), text.size());
    return h.hex_digest();
}

void put16(std::string& s, std::uint16_t v) { s.push_back(char(v & 255)); s.push_back(char(v >> 8)); }
void put32(std::string& s, std::uint32_t v) { put16(s, v & 0xffff); put16(s, std::uint16_t(v >> 16)); }

// 16-bit mono sine WAV. `declared_extra` lies about the data length (truncation test).
std::string make_wav(double hz, unsigned rate, unsigned frames, std::uint32_t declared_extra = 0,
                     std::uint16_t channels = 1) {
    std::string data;
    for (unsigned i = 0; i < frames; ++i) {
        const auto sample = std::uint16_t(std::int16_t(std::lround(0.5 * 32767 *
            std::sin(2 * std::numbers::pi * hz * i / rate))));
        for (std::uint16_t c = 0; c < channels; ++c)
            put16(data, sample);
    }
    std::string w = "RIFF";
    put32(w, 36 + std::uint32_t(data.size()) + declared_extra);
    w += "WAVEfmt ";
    put32(w, 16); put16(w, 1); put16(w, channels); put32(w, rate);
    put32(w, rate * channels * 2U); put16(w, static_cast<std::uint16_t>(channels * 2U)); put16(w, 16);
    w += "data";
    put32(w, std::uint32_t(data.size()) + declared_extra);
    return w + data;
}

fs::path write_tmp(const fs::path& dir, const std::string& name, const std::string& bytes) {
    const auto p = dir / name;
    std::ofstream(p, std::ios::binary) << bytes;
    return p;
}

std::string read_file(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

fs::path create_test_directory() {
    const auto prefix = "humtrace-core-" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "-";
    for (unsigned attempt = 0; attempt < 100; ++attempt) {
        const auto path = fs::temp_directory_path() / (prefix + std::to_string(attempt));
        std::error_code ec;
        if (fs::create_directory(path, ec))
            return path;
        if (ec && ec != std::errc::file_exists)
            throw fs::filesystem_error("could not create test directory", path, ec);
    }
    throw std::runtime_error("could not claim a unique test directory");
}

bool create_test_symlink(const fs::path& target, const fs::path& link) {
    std::error_code ec;
    fs::create_symlink(target, link, ec);
#ifdef _WIN32
    if (ec == std::errc::function_not_supported || ec == std::errc::operation_not_supported ||
        ec == std::errc::permission_denied || ec == std::errc::operation_not_permitted) {
        std::cout << "SKIP: symlink fixture unavailable on Windows: " << ec.message() << '\n';
        return false;
    }
#endif
    if (ec)
        throw fs::filesystem_error("could not create symlink fixture", target, link, ec);
    return true;
}

void sha256_known_vectors() {
    require(sha("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", "sha256 empty");
    require(sha("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "sha256 abc");
    require(sha(std::string(1000000, 'a')) ==
            "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0", "sha256 million a");
    require(sha("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
            "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1", "sha256 two-block");
}

void analyzes_synthetic_tone_and_hashes_input(const fs::path& dir) {
    const auto bytes = make_wav(60.0, 4096, 4096 * 2);
    const auto path = write_tmp(dir, "tone.wav", bytes);
    int calls = 0;
    humtrace::AnalysisOptions o;
    o.progress = [&](double f) { require(f >= 0 && f <= 1, "progress in range"); ++calls; };
    const auto r = humtrace::analyze_wav_file(path.string(), o);
    require(r.input_sha256 == sha(bytes), "report hash matches input bytes");
    require(r.input_size_bytes == bytes.size(), "report size matches");
    require(calls == 3, "progress reported per window");
    require(std::abs(r.channel_results[0].frames[0].strongest_peak.frequency_hz - 60.0) < 0.2, "60 Hz measured");
    const auto s = humtrace::summarize(r, 1);
    require(s.channels.size() == 1 && s.channels[0].frames == 3, "summary frame count");
    require(humtrace::format_comparison({s}).find("sha256 ") != std::string::npos, "comparison lists hash");
    require(humtrace::format_comparison({s}) == humtrace::format_comparison({humtrace::summarize(r, 1)}), "deterministic");
}

void cancellation_stops_analysis(const fs::path& dir) {
    const auto path = write_tmp(dir, "c.wav", make_wav(60, 4096, 4096 * 4));
    std::atomic<bool> cancel{true};
    humtrace::AnalysisOptions o;
    o.cancel = &cancel;
    bool threw = false;
    try { (void)humtrace::analyze_wav_file(path.string(), o); } catch (const humtrace::AnalysisCancelled&) { threw = true; }
    require(threw, "cancel flag aborts analysis");
}

void rejects_input_modified_during_analysis(const fs::path& dir) {
    const auto path = write_tmp(dir, "changing.wav", make_wav(60, 4096, 4096 * 4));
    const auto original_time = fs::last_write_time(path);
    bool modified = false;
    humtrace::AnalysisOptions options;
    options.progress = [&](double) {
        if (modified)
            return;
        std::fstream input(path, std::ios::in | std::ios::out | std::ios::binary);
        input.seekp(44);
        input.put('\x7f');
        input.close();
        require(!input.fail(), "test mutation is written successfully");
        // Neither size nor timestamp alone can detect this mutation.
        fs::last_write_time(path, original_time);
        modified = true;
    };
    bool rejected = false;
    try { (void)humtrace::analyze_wav_file(path.string(), options); }
    catch (const std::runtime_error& error) {
        rejected = std::string(error.what()).find("changed during analysis") != std::string::npos;
    }
    require(modified && rejected, "input byte changes invalidate the report even with restored metadata");
}

void rejects_input_replaced_during_analysis(const fs::path& dir) {
    const auto bytes = make_wav(60, 4096, 4096 * 4);
    const auto path = write_tmp(dir, "replaced.wav", bytes);
    const auto moved = dir / "original-recording.wav";
    const auto original_time = fs::last_write_time(path);
    bool replaced = false;
    bool rename_unavailable = false;
    humtrace::AnalysisOptions options;
    options.progress = [&](double) {
        if (replaced || rename_unavailable)
            return;
        std::error_code ec;
        fs::rename(path, moved, ec);
#ifdef _WIN32
        if (ec == std::errc::permission_denied || ec == std::errc::operation_not_permitted) {
            std::cout << "SKIP: replacing an open input is unavailable on Windows: " << ec.message() << '\n';
            rename_unavailable = true;
            return;
        }
#endif
        if (ec)
            throw fs::filesystem_error("could not replace input fixture", path, moved, ec);
        write_tmp(dir, "replaced.wav", bytes);
        fs::last_write_time(path, original_time);
        replaced = true;
    };
    bool rejected = false;
    try { (void)humtrace::analyze_wav_file(path.string(), options); }
    catch (const std::runtime_error& error) {
        rejected = std::string(error.what()).find("changed during analysis") != std::string::npos;
    }
    require(rename_unavailable || (replaced && rejected),
            "pathname replacement invalidates the report even with identical bytes and timestamp");
}

void bounds_multichannel_frame_spectrum_memory(const fs::path& dir) {
    constexpr std::uint16_t channels = 257;
    constexpr std::size_t frames = 65536;
    constexpr auto data_bytes = static_cast<std::uint32_t>(frames * channels * 2);
    const auto path = dir / "wide-frame.wav";
    const auto header = make_wav(0, 4096, 0, data_bytes, channels);
    // A sparse all-zero fixture has a valid frame range without keeping its
    // multichannel sample data in the test process.
    std::ofstream output(path, std::ios::binary);
    output.write(header.data(), static_cast<std::streamsize>(header.size()));
    output.seekp(static_cast<std::streamoff>(header.size()) + data_bytes - 1);
    output.put('\0');
    output.close();
    require(!output.fail(), "sparse multichannel fixture is written successfully");
    bool rejected = false;
    try { (void)humtrace::load_frame_spectrum(path.string(), 1, 0, frames); }
    catch (const std::runtime_error& error) {
        rejected = std::string(error.what()).find("too many channels") != std::string::npos;
    }
    require(rejected, "display spectrum enforces the aggregate sample allocation limit");
}

void rejects_bad_input(const fs::path& dir) {
    auto fails = [&](const std::string& file, humtrace::AnalysisOptions o = {}) {
        try { (void)humtrace::analyze_wav_file(file, o); } catch (const std::runtime_error&) { return true; }
        return false;
    };
    require(fails((dir / "missing.wav").string()), "missing file");
    require(fails(write_tmp(dir, "empty.wav", "").string()), "empty file");
    require(fails(write_tmp(dir, "short.wav", make_wav(60, 4096, 2)).string()), "too short");
    const auto ok = write_tmp(dir, "ok.wav", make_wav(60, 4096, 8192)).string();
    humtrace::AnalysisOptions o;
    o.frame_size_samples = 1000;
    require(fails(ok, o), "non power-of-two frame size");
    o.frame_size_samples = 1 << 20;
    require(fails(ok, o), "oversized frame size");
    o = {}; o.support_threshold_dbfs = 5.0;
    require(fails(ok, o), "positive threshold");
    for (const double invalid : {std::numeric_limits<double>::infinity(),
                                 -std::numeric_limits<double>::infinity(),
                                 std::numeric_limits<double>::quiet_NaN()}) {
        o = {}; o.support_threshold_dbfs = invalid;
        require(fails(ok, o), "non-finite threshold");
        o = {}; o.minimum_prominence_db = invalid;
        require(fails(ok, o), "non-finite prominence");
    }
    o = {}; o.max_result_frames = 1;
    require(fails(ok, o), "result cap enforced");
    const auto many_channels = write_tmp(dir, "many-channels.wav", make_wav(60, 4096, 4, 0, 17)).string();
    o = {}; o.frame_size_samples = 4; o.psd_segment_size = 1 << 20;
    require(fails(many_channels, o), "aggregate PSD allocation is bounded across channels");
    // Regression: header claims more data than the file holds must not crash or hang.
    const auto lie = write_tmp(dir, "lie.wav", make_wav(60, 4096, 8192, 1u << 30)).string();
    try { const auto r = humtrace::analyze_wav_file(lie); (void)r; } catch (const std::runtime_error&) {}
    std::string trunc = make_wav(60, 4096, 8192);
    trunc.resize(trunc.size() - 3000);
    try { (void)humtrace::analyze_wav_file(write_tmp(dir, "trunc.wav", trunc).string()); } catch (const std::runtime_error&) {}
}

void safe_write_protects_input_and_backs_up(const fs::path& dir) {
    const auto in = write_tmp(dir, "in.wav", "RIFFdata");
    bool threw = false;
    try { humtrace::write_file_safely(in.string(), "x", in.string()); } catch (const std::runtime_error&) { threw = true; }
    require(threw, "refuses to overwrite input");
    require(fs::file_size(in) == 8, "input untouched");
    const auto out = dir / "r.json";
    humtrace::write_file_safely(out.string(), "one", in.string());
    humtrace::write_file_safely(out.string(), "two", in.string());
    std::string a, b;
    std::ifstream(out) >> a; std::ifstream(out.string() + ".bak") >> b;
    require(a == "two" && b == "one", "previous report backed up");
    require(!fs::exists(out.string() + ".tmp"), "no temp file left");
    // Regression: a pre-planted symlink at <out>.tmp must not be written through.
    // Only recognized Windows capability failures may skip the symlink fixture.
    const auto victim = write_tmp(dir, "victim.txt", "keep");
    const auto out2 = dir / "r2.json";
    if (create_test_symlink(victim, out2.string() + ".tmp")) {
        threw = false;
        try { humtrace::write_file_safely(out2.string(), "evil", in.string()); } catch (const std::runtime_error&) { threw = true; }
        require(threw && read_file(victim) == "keep", "symlinked temp path refused");
    }
}

void safe_write_preserves_existing_temp_and_backup_aliases(const fs::path& dir) {
    const auto input = write_tmp(dir, "safe-input.wav", "original recording");
    const auto output = write_tmp(dir, "safe-report.json", "old report");
    const fs::path temporary = output.string() + ".tmp";
    fs::create_hard_link(input, temporary);
    bool threw = false;
    try { humtrace::write_file_safely(output.string(), "new report", input.string()); }
    catch (const std::runtime_error&) { threw = true; }
    require(threw, "pre-existing hard-linked temp file is refused");
    require(read_file(input) == "original recording" && read_file(output) == "old report",
            "hard-linked temp file cannot alter the recording or report");
    fs::remove(temporary);

    const fs::path backup = output.string() + ".bak";
    fs::create_hard_link(input, backup);
    threw = false;
    try { humtrace::write_file_safely(output.string(), "new report", input.string()); }
    catch (const std::runtime_error&) { threw = true; }
    require(threw && read_file(input) == "original recording" && read_file(output) == "old report",
            "backup hard link to input is refused without changing either file");
    require(!fs::exists(temporary), "rejected backup leaves no temporary output");
    fs::remove(backup);

    const fs::path backup_temporary = backup.string() + ".tmp";
    fs::create_hard_link(input, backup_temporary);
    threw = false;
    try { humtrace::write_file_safely(output.string(), "new report", input.string()); }
    catch (const std::runtime_error&) { threw = true; }
    require(threw && read_file(input) == "original recording" && read_file(output) == "old report",
            "pre-existing backup temp file is refused without changing the source or report");
    require(!fs::exists(temporary), "backup staging failure removes the owned output temp file");
    fs::remove(backup_temporary);

    write_tmp(dir, "safe-report.json.bak", "recording at backup path");
    threw = false;
    try { humtrace::write_file_safely(output.string(), "new report", backup.string()); }
    catch (const std::runtime_error&) { threw = true; }
    require(threw && read_file(backup) == "recording at backup path" && read_file(output) == "old report",
            "backup path cannot overwrite the input recording directly");
    fs::remove(backup);

    const auto victim = write_tmp(dir, "unrelated.txt", "keep unrelated data");
    fs::create_hard_link(victim, backup);
    humtrace::write_file_safely(output.string(), "new report", input.string());
    require(read_file(victim) == "keep unrelated data" && read_file(backup) == "old report" &&
                read_file(output) == "new report", "backup replacement does not truncate other hard links");
    fs::remove(backup);
    if (create_test_symlink(victim, backup)) {
        // Safe replacement of the link or rejection are both acceptable; writing through it is not.
        try { humtrace::write_file_safely(output.string(), "latest report", input.string()); }
        catch (const std::runtime_error&) {}
        require(read_file(victim) == "keep unrelated data", "backup symlink cannot overwrite an unrelated file");
    }
}

void engine_reports_persistent_tone_track(const fs::path& dir) {
    // 6 s of 60 Hz at 4096 Hz -> 4096-sample frames, hop 2048, 5 frames.
    const auto in = write_tmp(dir, "track.wav", make_wav(60.0, 4096, 4096 * 6));
    humtrace::AnalysisOptions options;
    const auto report = humtrace::analyze_wav_file(in.string(), options);
    require(report.channel_results.size() == 1 && report.channel_results[0].tracks.size() == 1,
            "persistent tone yields one track");
    const auto& track = report.channel_results[0].tracks[0];
    require(std::abs(track.mean_frequency_hz - 60.0) < 0.2 && track.missing_frames == 0 &&
            track.observations.size() == report.channel_results[0].frames.size(), "track covers all frames");
    options.tracks.min_observed_frames = 1000;
    require(humtrace::analyze_wav_file(in.string(), options).channel_results[0].tracks.empty(),
            "min observed frames filters tracks");
    options.tracks.min_observed_frames = 3;
    // Welch PSD consumes every sample, including the trailing partial hop.
    const auto& psd = report.channel_results[0].psd;
    require(psd && psd->samples_processed == 4096u * 6 && psd->segments_averaged == 11, "PSD covers the whole file");
    require(psd->mains_60.harmonics[0].prominent && std::abs(psd->mains_60.harmonics[0].measured_bin_hz - 60.0) < 1.0,
            "PSD sees the 60 Hz tone");
    options.psd_segment_size = 65536;  // longer than the 6 s file: no complete segment
    require(!humtrace::analyze_wav_file(in.string(), options).channel_results[0].psd, "PSD absent without a complete segment");
    options.psd_segment_size = 1000;
    bool bad_psd = false;
    try { (void)humtrace::analyze_wav_file(in.string(), options); } catch (const std::runtime_error&) { bad_psd = true; }
    require(bad_psd, "non-power-of-two PSD segment rejected");
    options.psd_segment_size = 0;
    options.peak_picking.max_peaks = 0;
    bool threw = false;
    try { (void)humtrace::analyze_wav_file(in.string(), options); } catch (const std::runtime_error&) { threw = true; }
    require(threw, "invalid peak settings rejected");
}
} // namespace

int main() {
    const auto dir = create_test_directory();
    sha256_known_vectors();
    analyzes_synthetic_tone_and_hashes_input(dir);
    engine_reports_persistent_tone_track(dir);
    cancellation_stops_analysis(dir);
    rejects_input_modified_during_analysis(dir);
    rejects_input_replaced_during_analysis(dir);
    bounds_multichannel_frame_spectrum_memory(dir);
    rejects_bad_input(dir);
    safe_write_protects_input_and_backs_up(dir);
    safe_write_preserves_existing_temp_and_backup_aliases(dir);
    fs::remove_all(dir);
    std::cout << "All core tests passed.\n";
}
