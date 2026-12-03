#include "humtrace/display.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace humtrace {
namespace {
template <typename T> T ceil_div(T count, T divisor) {
    return count / divisor + static_cast<T>(count % divisor != 0);
}

void validate_sizes(const DisplaySettings& settings) {
    if (settings.waveform_buckets == 0 || settings.waveform_buckets > 65536 ||
        settings.spectrogram_columns == 0 || settings.spectrogram_columns > 8192 ||
        settings.spectrogram_rows == 0 || settings.spectrogram_rows > 2048)
        throw std::invalid_argument("display sizes are out of range");
}
} // namespace

void validate_display_settings(std::uint64_t samples, std::size_t frames,
                               std::size_t channels, const DisplaySettings& settings) {
    validate_sizes(settings);
    if (samples == 0 || frames == 0 || channels == 0)
        throw std::invalid_argument("display needs samples, frames and channels");
    const auto per_bucket = ceil_div(samples, static_cast<std::uint64_t>(settings.waveform_buckets));
    const auto buckets = static_cast<std::size_t>(ceil_div(samples, per_bucket));
    const auto per_column = ceil_div(frames, settings.spectrogram_columns);
    const auto columns = ceil_div(frames, per_column);
    // Dimension limits above keep these products in range, including on 32-bit hosts.
    const auto bytes = 2 * buckets * sizeof(double) + columns * settings.spectrogram_rows * sizeof(float)
        + (settings.spectrogram_rows + 1) * sizeof(double)
        + 2 * settings.spectrogram_rows * sizeof(std::size_t)
        + sizeof(ChannelDisplay) + sizeof(WaveformBuilder) + sizeof(SpectrogramBuilder);
    if (bytes > max_display_bytes / channels)
        throw std::invalid_argument("display data exceeds the 64 MiB budget; reduce display sizes");
}

WaveformBuilder::WaveformBuilder(std::uint64_t total_samples, std::size_t max_buckets)
    : total_(total_samples) {
    if (total_samples == 0 || max_buckets == 0 || max_buckets > 65536)
        throw std::invalid_argument("waveform needs samples and 1 to 65536 buckets");
    out_.sample_count = total_samples;
    out_.samples_per_bucket = ceil_div(total_samples, static_cast<std::uint64_t>(max_buckets));
    const auto buckets = static_cast<std::size_t>(ceil_div(total_samples, out_.samples_per_bucket));
    out_.minimum.assign(buckets, std::numeric_limits<double>::infinity());
    out_.maximum.assign(buckets, -std::numeric_limits<double>::infinity());
}

void WaveformBuilder::add(double sample) {
    if (index_ >= total_)
        throw std::invalid_argument("waveform received more samples than declared");
    if (!std::isfinite(sample))
        throw std::invalid_argument("waveform samples must be finite");
    const auto bucket = static_cast<std::size_t>(index_ / out_.samples_per_bucket);
    out_.minimum[bucket] = std::min(out_.minimum[bucket], sample);
    out_.maximum[bucket] = std::max(out_.maximum[bucket], sample);
    ++index_;
}

WaveformEnvelope WaveformBuilder::take() {
    if (index_ != total_ || out_.minimum.empty())
        throw std::invalid_argument("waveform is incomplete or already taken");
    return std::move(out_);
}

SpectrogramBuilder::SpectrogramBuilder(std::size_t total_frames, std::size_t max_columns,
                                       std::size_t rows, double sample_rate_hz,
                                       std::size_t frame_size, double min_frequency_hz)
    : total_frames_(total_frames), bins_(frame_size / 2 + 1) {
    if (frame_size < 4 || frame_size > 65536 || (frame_size & (frame_size - 1)) != 0 ||
        !std::isfinite(sample_rate_hz) || sample_rate_hz <= 0.0 ||
        !std::isfinite(min_frequency_hz) || min_frequency_hz <= 0.0)
        throw std::invalid_argument("invalid spectrogram settings");
    validate_display_settings(1, total_frames, 1, {1, max_columns, rows});
    out_.frames_per_column = ceil_div(total_frames, max_columns);
    out_.rows = rows;
    const double bin_hz = sample_rate_hz / static_cast<double>(frame_size);
    const double nyquist = sample_rate_hz / 2.0;
    if (bin_hz <= 0.0)
        throw std::invalid_argument("spectrogram bin spacing is too small");
    const double lo = std::clamp(std::max(min_frequency_hz, bin_hz), bin_hz, nyquist / 2.0);
    out_.row_edges_hz.resize(rows + 1);
    for (std::size_t r = 0; r <= rows; ++r)
        out_.row_edges_hz[r] = lo * std::pow(nyquist / lo, static_cast<double>(r) / static_cast<double>(rows));
    out_.row_edges_hz.back() = nyquist;
    row_first_bin_.resize(rows);
    row_last_bin_.resize(rows);
    for (std::size_t r = 0; r < rows; ++r) {
        auto first = static_cast<std::size_t>(std::ceil(out_.row_edges_hz[r] / bin_hz));
        auto last_d = std::ceil(out_.row_edges_hz[r + 1] / bin_hz) - 1.0;
        auto last = last_d < 0.0 ? 0 : static_cast<std::size_t>(last_d);
        if (r + 1 == rows)
            last = bins_ - 1;  // include Nyquist
        if (last < first) {    // row narrower than a bin: use the bin nearest its centre
            const double centre = std::sqrt(out_.row_edges_hz[r] * out_.row_edges_hz[r + 1]);
            first = last = static_cast<std::size_t>(std::llround(centre / bin_hz));
        }
        row_first_bin_[r] = std::min(first, bins_ - 1);
        row_last_bin_[r] = std::min(last, bins_ - 1);
    }
    const auto columns = ceil_div(total_frames, out_.frames_per_column);
    out_.levels_dbfs.reserve(columns * rows);
}

void SpectrogramBuilder::add_frame(const std::vector<SpectrumBin>& spectrum) {
    if (spectrum.size() != bins_)
        throw std::invalid_argument("spectrum size does not match the spectrogram frame size");
    if (out_.frame_count == total_frames_)
        throw std::invalid_argument("spectrogram received more frames than declared");
    if (frame_in_column_ == 0)
        out_.levels_dbfs.insert(out_.levels_dbfs.end(), out_.rows, -std::numeric_limits<float>::infinity());
    float* column = out_.levels_dbfs.data() + (out_.levels_dbfs.size() - out_.rows);
    for (std::size_t r = 0; r < out_.rows; ++r) {
        double best = -std::numeric_limits<double>::infinity();
        for (std::size_t b = row_first_bin_[r]; b <= row_last_bin_[r]; ++b)
            best = std::max(best, spectrum[b].level_dbfs);
        column[r] = std::max(column[r], static_cast<float>(best));
    }
    frame_in_column_ = (frame_in_column_ + 1) % out_.frames_per_column;
    ++out_.frame_count;
}

Spectrogram SpectrogramBuilder::take() {
    if (out_.frame_count != total_frames_ || out_.levels_dbfs.empty())
        throw std::invalid_argument("spectrogram is incomplete or already taken");
    return std::move(out_);
}

} // namespace humtrace
