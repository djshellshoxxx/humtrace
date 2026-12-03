// Purpose: bounded-size display products (waveform envelope, spectrogram) built
// during the single streaming analysis pass. Display only; not part of the JSON
// report and not used for any measurement.
#pragma once

#include "humtrace/spectrum.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace humtrace {

struct DisplaySettings {
    std::size_t waveform_buckets{4096};
    std::size_t spectrogram_columns{1024};
    std::size_t spectrogram_rows{256};
};

// Bounds all channels' retained display arrays and builder scratch together.
// The selected-channel Qt image is a separate bounded rendering cache.
inline constexpr std::size_t max_display_bytes = 64 * 1024 * 1024;
void validate_display_settings(std::uint64_t samples, std::size_t frames,
                               std::size_t channels, const DisplaySettings& settings);

struct WaveformEnvelope {
    std::uint64_t sample_count{};
    std::uint64_t samples_per_bucket{};
    // Raw normalized sample extrema, including out-of-range floating-point audio.
    std::vector<double> minimum;
    std::vector<double> maximum;
};

// Log-frequency spectrogram. Each column max-holds `frames_per_column` frames;
// each row max-holds the FFT bins in [row_edges_hz[r], row_edges_hz[r+1]).
struct Spectrogram {
    std::size_t frames_per_column{};
    std::size_t frame_count{};
    std::size_t rows{};
    std::vector<double> row_edges_hz;   // rows + 1 ascending edges
    std::vector<float> levels_dbfs;     // column-major: column * rows + row
    [[nodiscard]] std::size_t columns() const { return rows == 0 ? 0 : levels_dbfs.size() / rows; }
    [[nodiscard]] float at(std::size_t column, std::size_t row) const { return levels_dbfs[column * rows + row]; }
};

struct ChannelDisplay {
    std::uint16_t channel_number{};
    WaveformEnvelope waveform;
    Spectrogram spectrogram;
};

class WaveformBuilder {
public:
    // Positive sample count and 1..65536 buckets. Rejects incomplete/extra input.
    WaveformBuilder(std::uint64_t total_samples, std::size_t max_buckets);
    void add(double sample);
    [[nodiscard]] WaveformEnvelope take();
private:
    WaveformEnvelope out_;
    std::uint64_t index_{0};
    std::uint64_t total_;
};

class SpectrogramBuilder {
public:
    // Positive sizes/rate, power-of-two frame, bounded allocation. Rejects
    // non-finite settings, incomplete/extra frames, and mismatched FFT sizes.
    SpectrogramBuilder(std::size_t total_frames, std::size_t max_columns, std::size_t rows,
                       double sample_rate_hz, std::size_t frame_size,
                       double min_frequency_hz = 10.0);
    void add_frame(const std::vector<SpectrumBin>& spectrum);  // size frame_size/2+1
    [[nodiscard]] Spectrogram take();
private:
    Spectrogram out_;
    std::vector<std::size_t> row_first_bin_, row_last_bin_;  // inclusive bin ranges
    std::size_t frame_in_column_{0};
    std::size_t total_frames_;
    std::size_t bins_;
};

} // namespace humtrace
