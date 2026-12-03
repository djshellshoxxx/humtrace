// Cached display products must retain source timing/channel identity and stay
// within a fixed budget without changing exported analysis measurements.
#include "humtrace/analysis.hpp"
#include "humtrace/display.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <numbers>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
void require(bool condition, const char* message) {
    if (!condition) { std::cerr << "FAIL: " << message << '\n'; std::exit(1); }
}
template <typename F> void rejects(F action, const char* message) {
    try { action(); } catch (const std::exception&) { return; }
    require(false, message);
}

void waveform_preserves_raw_extrema_and_partial_buckets() {
    humtrace::WaveformBuilder builder(10, 4);
    for (const double sample : {-0.5, 0.75, 2.0, -0.25, -2.0, 0.0, 0.1, 0.2, 0.3, -0.9})
        builder.add(sample);
    rejects([&] { builder.add(0); }, "waveform refuses extra samples");
    const auto envelope = builder.take();
    require(envelope.sample_count == 10 && envelope.samples_per_bucket == 3, "source sample count retained");
    require(envelope.minimum == std::vector<double>({-0.5, -2.0, 0.1, -0.9}), "raw minima include final partial bucket");
    require(envelope.maximum == std::vector<double>({2.0, 0.0, 0.3, -0.9}), "over-range audio is not silently clipped");
    rejects([] { humtrace::WaveformBuilder(0, 1); }, "empty waveform rejected");
    rejects([] { humtrace::WaveformBuilder(10, 65537); }, "waveform allocation limit enforced");
    humtrace::WaveformBuilder incomplete(2, 2);
    incomplete.add(0.0);
    rejects([&] { (void)incomplete.take(); }, "missing samples cannot be displayed as silence");
    rejects([&] { incomplete.add(std::numeric_limits<double>::quiet_NaN()); }, "non-finite waveform rejected");
    // An overflowing ceil-division used to allocate zero buckets for this input.
    humtrace::WaveformBuilder huge(std::numeric_limits<std::uint64_t>::max(), 4);
    huge.add(0.5);
}

std::vector<double> tone(double amplitude) {
    std::vector<double> samples(1024);
    for (std::size_t i = 0; i < samples.size(); ++i)
        samples[i] = amplitude * std::sin(2.0 * std::numbers::pi * 1000.0 * static_cast<double>(i) / 8192.0);
    return samples;
}

void spectrogram_preserves_frequency_and_max_hold() {
    humtrace::SpectrogramBuilder builder(10, 4, 64, 8192.0, 1024);
    for (const double amplitude : {0.2, 0.5, 0.3, 0.1, 0.25, 0.2, 0.1, 0.1, 0.1, 0.4})
        builder.add_frame(humtrace::analyze_spectrum(tone(amplitude), 8192.0));
    rejects([&] { builder.add_frame(humtrace::analyze_spectrum(tone(0.5), 8192.0)); },
            "spectrogram cannot grow beyond declared frame count");
    const auto image = builder.take();
    require(image.frame_count == 10 && image.frames_per_column == 3 && image.columns() == 4,
            "spectrogram column grouping retains exact frame count");
    require(image.row_edges_hz.size() == 65 && image.row_edges_hz.back() == 4096.0, "Nyquist remains included");
    std::size_t strongest = 0;
    for (std::size_t row = 1; row < image.rows; ++row)
        if (image.at(0, row) > image.at(0, strongest)) strongest = row;
    require(image.row_edges_hz[strongest] <= 1008.0 && image.row_edges_hz[strongest + 1] >= 992.0,
            "1000 Hz tone appears in the matching frequency row");
    require(std::abs(image.at(0, strongest) - 20.0 * std::log10(0.5)) < 0.01,
            "first column keeps maximum peak-amplitude dBFS");
    require(std::abs(image.at(1, strongest) - 20.0 * std::log10(0.25)) < 0.01,
            "max-hold resets between columns");
    require(std::abs(image.at(3, strongest) - 20.0 * std::log10(0.4)) < 0.01,
            "last partial column retains final frame");
    rejects([] { humtrace::SpectrogramBuilder(1, 1, 1, 8192, 1024, std::nan("")); }, "NaN frequency rejected");
    rejects([] { humtrace::SpectrogramBuilder(1, 1, 2049, 8192, 1024); }, "spectrogram row bound enforced");
    humtrace::SpectrogramBuilder incomplete(2, 1, 16, 8192, 1024);
    rejects([&] { incomplete.add_frame({}); }, "wrong FFT size rejected");
    incomplete.add_frame(humtrace::analyze_spectrum(tone(0.2), 8192));
    rejects([&] { (void)incomplete.take(); }, "missing frames cannot be presented as complete");
    rejects([] { humtrace::validate_display_settings(1000000, 200000, 64, {}); },
            "display budget is aggregate across all channels");
    rejects([] { humtrace::validate_display_settings(1000000, 8192, 1, {65536, 8192, 2048}); },
            "oversized display request rejected before allocation");
}

void le(std::string& bytes, std::uint32_t value, unsigned count) {
    for (unsigned i = 0; i < count; ++i) bytes.push_back(static_cast<char>((value >> (8 * i)) & 255U));
}

void source_samples_feed_displays_once_and_keep_json_identical() {
    constexpr unsigned rate = 1024, frames = 371;
    std::vector<std::int16_t> interleaved;
    std::string audio;
    for (unsigned i = 0; i < frames; ++i) {
        for (const double frequency : {64.0, 160.0}) {
            const auto sample = static_cast<std::int16_t>(std::lround(6000.0 * std::sin(
                2.0 * std::numbers::pi * frequency * i / rate)));
            interleaved.push_back(sample);
        }
    }
    // These extrema occur after the final complete FFT window and must remain visible.
    interleaved[interleaved.size() - 2] = 24576;
    interleaved.back() = -16384;
    for (const auto sample : interleaved) le(audio, static_cast<std::uint16_t>(sample), 2);
    std::string bytes("RIFF"); le(bytes, 36 + static_cast<std::uint32_t>(audio.size()), 4);
    bytes += "WAVEfmt "; le(bytes, 16, 4); le(bytes, 1, 2); le(bytes, 2, 2);
    le(bytes, rate, 4); le(bytes, rate * 4, 4); le(bytes, 4, 2); le(bytes, 16, 2);
    bytes += "data"; le(bytes, static_cast<std::uint32_t>(audio.size()), 4); bytes += audio;
    const auto directory = std::filesystem::temp_directory_path() /
        ("humtrace_display_" + std::to_string(std::random_device{}()));
    require(std::filesystem::create_directory(directory), "isolated fixture directory");
    const auto path = directory / "stereo.wav";
    { std::ofstream file(path, std::ios::binary); file.write(bytes.data(), static_cast<std::streamsize>(bytes.size())); }
    humtrace::AnalysisOptions options;
    options.frame_size_samples = 128;
    const auto plain = humtrace::analyze_wav_file(path.string(), options);
    require(plain.display.empty(), "CLI default does not allocate displays");
    options.build_display = true;
    options.display = {frames, 2, 32};
    const auto displayed = humtrace::analyze_wav_file(path.string(), options);
    require(displayed.display.size() == 2, "each source channel has its own display products");
    require(humtrace::serialize_report_json(plain) == humtrace::serialize_report_json(displayed),
            "cached views do not change PSD, tracks, or serialized schema 1.3 measurements");
    for (std::size_t channel = 0; channel < 2; ++channel) {
        const auto& display = displayed.display[channel];
        require(display.channel_number == channel + 1, "display channel identity preserved");
        require(display.waveform.sample_count == frames && display.waveform.minimum.size() == frames,
                "full source length, including unanalyzed tail, remains in waveform");
        for (std::size_t i = 0; i < frames; ++i) {
            const double expected = interleaved[i * 2 + channel] / 32768.0;
            require(display.waveform.minimum[i] == expected && display.waveform.maximum[i] == expected,
                    "each decoded source sample appears once in its original channel");
        }
        require(display.spectrogram.frame_count == displayed.channel_results[channel].frames.size(),
                "spectrogram contains only actual complete FFT windows");
        require(display.spectrogram.columns() <= 2, "requested column bound respected");
        require(displayed.channel_results[channel].psd->samples_processed == frames, "Welch still consumes every sample");
    }
    options.display.spectrogram_rows = 0;
    rejects([&] { (void)humtrace::analyze_wav_file(path.string(), options); }, "invalid display request rejected by analysis");
    std::filesystem::remove_all(directory);
}
} // namespace

int main() {
    waveform_preserves_raw_extrema_and_partial_buckets();
    spectrogram_preserves_frequency_and_max_hold();
    source_samples_feed_displays_once_and_keep_json_identical();
    std::cout << "Display tests passed.\n";
}
